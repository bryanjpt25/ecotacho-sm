# EcoTacho SM — Backend (guía de operación)

Responsable: **Maricielo** (Telecom 2). Implementación base: Bryan (rama `feat/bryan-foundation-backend`).
Contratos (fuente de verdad): [`docs/contratos.md`](contratos.md). Versión de API: `1.7.0`.

> **Decisión de ubicación:** el backend queda en la **raíz** del repo (`app.py` + `logica.py`), porque
> `Dockerfile`, `docker-compose.yml` y las pruebas (`tests/`) ya dependen de esa ruta. La carpeta
> `maricielo/` se usa para notas y scripts de prueba propios. *(Confirmar con el equipo; si se mueve, hay que
> actualizar el `Dockerfile`, el Compose y los imports de `tests/`.)*

---

## 1. Qué hace

```
ESP32 sensores ─┐                        ┌─> telemetry_logs
                ├─ MQTT ─> Mosquitto ─> backend ─┼─> classification_events
ESP32-CAM visión┘     (usuario+clave)   (FastAPI)├─> deposits
                                                 └─> node_status
                                            │
                                            ├─ REST  /api/v1/...  ─┐
                                            └─ WS    /ws/tacho    ─┴─> dashboard (Next.js, :3000)
```

1. Se suscribe a `ecotacho/+/vision/evento`, `peso/evento`, `telemetria` y `estado/+`.
2. Valida cada JSON; si está malformado o fuera de rango lo **descarta y lo registra en el log** sin caerse.
3. Agrega `received_at` (UTC) en el backend; nunca usa la hora del nodo.
4. Correlaciona visión + peso con una ventana de **8 s** (cola FIFO) y deduplica por `event_id`.
5. Calcula la alerta de llenado (se activa en **85 %**, se limpia en **70 %**) y la guarda.
6. Expone REST y empuja eventos por WebSocket al dashboard.

## 2. Cómo levantarlo

### Con Docker (recomendado para la demo)
```bash
cp .env.example .env          # y escribe una MQTT_PASSWORD propia (no se sube al repo)
docker compose up -d --build  # mosquitto + mongodb + backend + dashboard
docker compose --profile sim up simulador   # opcional: datos simulados (tacho-sim-01)
```
- Backend: <http://localhost:8000/api/v1/salud> · Documentación automática: <http://localhost:8000/docs>
- Dashboard: <http://localhost:3000> (simulador: `/?tacho=tacho-sim-01`)

### Sin Docker (para desarrollar)
```bash
pip install -r requirements.txt
# Mosquitto y MongoDB deben estar corriendo en localhost
uvicorn app:app --reload --env-file .env
```

## 3. Variables de entorno

| Variable | Por defecto | Uso |
|---|---|---|
| `MQTT_USER` / `MQTT_PASSWORD` | — (obligatorias en Compose) | Credenciales del broker; las mismas van en `secrets.h` de los nodos |
| `MQTT_BROKER` / `MQTT_PORT` | `localhost` / `1883` | Dirección del broker (`mosquitto` dentro de Docker) |
| `MONGO_URI` | `mongodb://localhost:27017` | Base `ecotacho_db` |
| `CORS_ORIGINS` | `http://localhost:3000` | Orígenes del dashboard separados por comas (agregar la IP de la laptop si se abre desde otro equipo) |
| `DEFAULT_TACHO_ID` | `tacho-unmsm-01` | Tacho por defecto en REST y WS |
| `MQTT_CLIENT_ID` | aleatorio | Solo si se necesita fijarlo; dos clientes con el mismo id se expulsan entre sí |

## 4. API REST

Errores con formato `{"error": {"codigo": "...", "mensaje": "..."}}`. Si MongoDB no responde: `503 mongo_no_disponible`.

| Método y ruta | Parámetros | Respuesta |
|---|---|---|
| `GET /api/v1/salud` | — | `{status: ok\|degradado, mongo, mqtt, indices}` |
| `GET /api/v1/tachos/{tacho_id}/estado` | — | `volumen_pct`, `peso_total_kg`, `alerta_llenado`, `nodos.{sensores,vision}.{estado,last_seen}`, `actualizado_en`. `404 tacho_no_encontrado` si no hay datos |
| `GET /api/v1/depositos` | `desde`, `hasta` (ISO-8601), `limite` (1–500, def. 50), `tacho_id` | `{total, items:[{clase, delta_kg, peso_total_kg, fuente, event_id_vision, event_id_peso, received_at}]}` más recientes primero |
| `GET /api/v1/resumen` | `periodo` (`dia` = desde las 00:00 de Lima, `semana` = últimos 7 días; def. `semana`), `tacho_id` | kg y número de depósitos por clase en el periodo |

Ejemplos:
```bash
curl localhost:8000/api/v1/salud
curl localhost:8000/api/v1/tachos/tacho-sim-01/estado
curl "localhost:8000/api/v1/depositos?tacho_id=tacho-sim-01&limite=5"
curl "localhost:8000/api/v1/resumen?periodo=semana&tacho_id=tacho-sim-01"
```

## 5. WebSocket `/ws/tacho?tacho_id=...`

Mensajes `{"tipo": ..., "data": {...}}`. Al conectarse se envía un `estado_nodo` por nodo y la última `telemetria`.

| `tipo` | Cuándo |
|---|---|
| `telemetria` | Cada telemetría recibida (cada 5 s): `volumen_pct`, `peso_total_kg`, `alerta_llenado`, `received_at` |
| `deposito` | Depósito nuevo (correlacionado, `sin_clasificar` o `no_seguro`) |
| `estado_nodo` | Cambio de `online`/`offline` de un nodo (LWT) |
| `alerta_llenado` | Cuando la alerta se activa o se limpia |

Prueba rápida sin dashboard: abrir `tools/ws_test.html` en el navegador.

## 6. Colecciones e índices (MongoDB `ecotacho_db`)

| Colección | Contenido | Índices |
|---|---|---|
| `telemetry_logs` | Volumen, peso, alerta; también los retiros (`evento: "retiro"`) | `tacho_id+received_at`; `event_id` único (parcial) |
| `classification_events` | Cada visión con `estado_correlacion` (`pendiente`, `correlacionado`, `sin_peso`) | `tacho_id+received_at`; `event_id` único |
| `deposits` | Depósitos con clase y kg | `tacho_id+received_at`; `event_id_peso` único; `event_id_vision` único (parcial) |
| `node_status` | Estado y `last_seen` de cada nodo | `tacho_id+nodo` único |

Revisar a mano: `docker exec -it ecotacho_mongodb mongosh ecotacho_db --eval 'db.deposits.find().sort({received_at:-1}).limit(5)'`

## 7. Reglas de correlación (resumen)

| Caso | Resultado |
|---|---|
| Visión (≠ `vacio`) + peso positivo dentro de 8 s | `deposits` con la clase; visión `correlacionado` |
| Peso positivo sin visión pendiente | `deposits` con `clase: "sin_clasificar"` |
| Visión sin peso tras 8 s | visión `sin_peso` (no crea depósito) |
| Visión `no_seguro` + peso | depósito `no_seguro` |
| Peso negativo | No es depósito: `telemetry_logs` con `evento: "retiro"` |
| `event_id` repetido | Se ignora |
| Reinicio del backend | Las visiones `pendiente` pasan a `sin_peso` (la cola vive en memoria) |

Límite declarado: un objeto a la vez.

## 8. Pruebas automáticas

```bash
pip install -r requirements-dev.txt
python -m pytest -q               # 51 pruebas: lógica, flujo completo con Mongo simulado y simulador
(cd dashboard && npm test)        # 42 pruebas del dashboard
```
Estado al 25-nov-2026 (rama `feat/bryan-foundation-backend`): **todas pasan**.

## 9. Problemas frecuentes

| Síntoma | Causa probable / solución |
|---|---|
| `salud` dice `mqtt: error` | Usuario o clave distintos entre `.env` y el broker; `docker compose logs mosquitto` |
| `salud` dice `mongo: error` | MongoDB no arrancó: `docker compose ps`, `docker compose logs mongodb` |
| El dashboard no carga datos desde otra PC | Falta su origen en `CORS_ORIGINS` o usar `/?api=http://IP:8000` |
| Un nodo aparece y desaparece | Dos nodos con el mismo `client_id` |
| Todos los depósitos salen `sin_clasificar` | La visión llega > 8 s antes del peso, o no llega: revisar tópico y `tacho_id` |
| Mensajes ignorados | Se publicaron como *retained* (solo `estado/{nodo}` puede serlo) |

## 10. Pendientes de Maricielo (al 25-nov)

- [ ] Confirmar con el equipo la ubicación del backend (sección inicial) y anotarlo en el README.
- [ ] Revisar y aprobar el PR de `feat/bryan-foundation-backend` hacia `main`.
- [ ] Levantar el stack en **su** laptop y ejecutar `pytest` (segunda laptop de respaldo).
- [ ] Integración 1 (mié 25): sensores reales de Álvaro → MongoDB → dashboard.
- [ ] Jue 26: correlación con `vision/evento` real de Bryan.
- [ ] Vie 27: T4 con 30 depósitos → `docs/pruebas.md`.
- [ ] Dom 29: T5, T8 y T9 con Sadith y Álvaro → `docs/pruebas.md`.
- [ ] Lun 30: congelar API y actualizar este documento.
