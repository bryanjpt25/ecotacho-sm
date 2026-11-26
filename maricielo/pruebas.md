# EcoTacho SM — Registro de pruebas (T1–T9)

Criterios de la guía técnica (sección 11). Cada prueba se registra con **fecha, responsables, setup,
resultado medido y evidencia** (foto, captura o archivo en `docs/evidencias/`). Si algo se hizo con el
simulador o con el Plan B manual, se escribe explícitamente.

| ID | Prueba | Criterio | Resp. | Fecha | Resultado | ¿Cumple? | Evidencia |
|---|---|---|---|---|---|---|---|
| T1 | Balanza con pesos conocidos | Error ≤ 5 % | A | | | | |
| T2 | Volumen | Vacío ≈ 0–5 %, lleno ≥ 85 % | A | | | | |
| T3 | Clasificación en chasis final | ≥ 20 objetos/clase; precisión ≥ 80 %; matriz guardada | B | | | | `docs/ia/` |
| T4 | Correlación | ≥ 90 % de 30 depósitos con clase y peso | M + B | | | | |
| T5 | Latencia depósito → dashboard | < 2 s en red local | M + Mi | | | | |
| T6 | Corte de Wi-Fi 60 s | Reconexión sola; LWT marca offline | S | | | | |
| T7 | Reinicio de cada nodo | Vuelve a operar sin intervención | S + A + B | | | | |
| T8 | Backend caído | Dashboard conserva último estado y avisa | M + Mi | | | | |
| T9 | Prueba continua 30–60 min | Sin cuelgues | S + M + A | | | | |

---

## T4 — Correlación (Gate 1, vie 27) · Maricielo

**Setup:** stack con `docker compose up -d`; nodos reales (o Plan B manual, declararlo); un objeto a la vez.

**Procedimiento**
1. Anotar la hora de inicio (UTC) y el `tacho_id`.
2. Hacer **30 depósitos** reales, anotando en una hoja la clase real de cada objeto.
3. Consultar los resultados:
   ```bash
   curl "localhost:8000/api/v1/depositos?tacho_id=tacho-unmsm-01&desde=<INICIO_UTC>&limite=100"
   docker exec -it ecotacho_mongodb mongosh ecotacho_db --eval '
     db.deposits.aggregate([{$match:{tacho_id:"tacho-unmsm-01", received_at:{$gte:ISODate("<INICIO_UTC>")}}},
                            {$group:{_id:"$clase", n:{$sum:1}}}])'
   docker exec -it ecotacho_mongodb mongosh ecotacho_db --eval '
     db.classification_events.countDocuments({tacho_id:"tacho-unmsm-01", estado_correlacion:"sin_peso",
                                              received_at:{$gte:ISODate("<INICIO_UTC>")}})'
   ```
4. Calcular: `correlacionados = depósitos con clase ≠ sin_clasificar`; `% = correlacionados / 30`.
5. Verificar duplicados: el número de depósitos debe ser 30 (ni más ni menos).

| Métrica | Valor |
|---|---|
| Depósitos realizados | 30 |
| Depósitos en `deposits` | |
| Con clase (≠ `sin_clasificar`) | |
| `sin_clasificar` | |
| Visiones `sin_peso` | |
| Duplicados | |
| **% correlación** | |
| Clase de `deposits` = clase real anotada | |

**Conclusión / acciones:**

---

## T5 — Latencia depósito → dashboard · Maricielo + Milagros

Grabar con el celular la pantalla y el tacho a la vez (o usar el cronómetro) en 10 depósitos; medir desde que
el peso se estabiliza hasta que aparece la fila en «Últimos depósitos».

| # | Latencia (s) | | # | Latencia (s) |
|---|---|---|---|---|
| 1 | | | 6 | |
| 2 | | | 7 | |
| 3 | | | 8 | |
| 4 | | | 9 | |
| 5 | | | 10 | |

Mediana: ___ s · Máximo: ___ s · ¿Cumple < 2 s?: ___

---

## T8 — Backend caído · Maricielo + Milagros

1. Dashboard abierto con datos en vivo.
2. `docker compose stop backend` y esperar 30 s.
   - [ ] Se conservan los últimos datos (no hay pantalla vacía).
   - [ ] Aparece el aviso amarillo de conexión.
3. `docker compose start backend`.
   - [ ] El dashboard se reconecta solo (1, 2, 4, 8, 10 s) y vuelve a recibir datos.
   - [ ] `GET /api/v1/salud` → `ok`.
   - [ ] El historial anterior sigue en MongoDB (`/api/v1/depositos`).

Captura antes/durante/después → `docs/evidencias/`.

---

## T6, T7, T9

*(Sadith, Álvaro y Bryan completan su procedimiento; plantilla igual: setup, pasos, resultado, evidencia.)*
