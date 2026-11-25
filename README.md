# ♻️ EcoTacho SM

Prototipo de **tacho inteligente** que clasificará el residuo localmente con TinyML, mide peso y nivel de llenado, y envía los eventos por MQTT a un dashboard con kg por tipo, estado de los nodos e historial.

Proyecto del **Hackathon Smart City San Marcos 2026** (Desafío Medio Ambiente, CITE – FIEE-UNMSM). Evento presencial: **2 de diciembre de 2026**.

> **Estado: prototipo en desarrollo.** El backend, el broker y el simulador de nodos funcionan; el nodo de visión usa hoy un motor de inferencia **simulado** (el modelo TinyML aún no está entrenado). Lo que funciona, lo que se simula y lo que falta se declara en la matriz de alcance de la guía técnica (sección 2). Todo dato generado por el simulador es **simulado** y no debe presentarse como medición real.

---

## 🏗️ Arquitectura

Todo el stack corre en local (Docker Compose en una laptop); la demo no depende de internet.

```text
[ESP32-CAM: visión + LCD] --MQTT (QoS 0)--+
                                          +--> [Mosquitto] --> [Backend FastAPI] --> [MongoDB]
[ESP32: HX711 + HC-SR04]  --MQTT (QoS 0)--+   (usuario y        (correlación            
                                               contraseña)       visión + peso)
                                                                       |
                                                             REST + WebSocket
                                                                       |
                                                       [Dashboard web (Next.js, :3000)]
```

- **Contratos** (tópicos, JSON, colecciones, REST y WebSocket): [`docs/contratos.md`](docs/contratos.md). Es la fuente de verdad: cualquier cambio se hace ahí y sube la versión.
- **Correlación:** cada `vision/evento` se une con el siguiente `peso/evento` dentro de una ventana de 8 s y genera un depósito (`deposits`) con clase y kg.
- **QoS 0:** PubSubClient solo publica en QoS 0; la pérdida se compensa con `event_id` único por evento y deduplicación en el backend.

---

## 🚀 Puesta en marcha

Requisitos: Docker con Compose.

```bash
# 1. Credenciales MQTT (el archivo .env no se sube al repo)
cp .env.example .env          # en PowerShell: Copy-Item .env.example .env
#    edita .env y escribe una MQTT_PASSWORD propia

# 2. Levanta Mosquitto + MongoDB + backend
docker compose up --build

# 3. Comprueba que todo responde
curl http://localhost:8000/api/v1/salud
#    {"status":"ok","mongo":"ok","mqtt":"ok","indices":"ok"}
```

- **Dashboard:** abre <http://localhost:3000>. Muestra el tacho real (`tacho-unmsm-01`); con `?tacho=tacho-sim-01` muestra el simulado, y `?modo=sim` genera datos de ejemplo en el navegador sin usar el backend. Detalles en [`dashboard/README.md`](dashboard/README.md).
- **Sin hardware:** `docker compose --profile sim up simulador` publica telemetría, visión y peso del tacho **simulado** `tacho-sim-01` (el dashboard lo marca con el aviso «DATOS SIMULADOS» y no se mezcla con el tacho real). Sin Docker: `python tools/simulador/simulador.py --broker localhost` (lee `MQTT_USER` y `MQTT_PASSWORD` del entorno, o usa `--user` y `--password`). Opciones: `--velocidad 4`, `--max-depositos 20`, `--manual` (Plan B), `--semilla 1`.
- **Ver eventos crudos:** `tools/ws_test.html` en el navegador (se conecta a `ws://localhost:8000/ws/tacho`).
- **Backend fuera de Docker:** `pip install -r requirements.txt` y `uvicorn app:app --env-file .env`. La app no lee `.env` por sí sola; sin `--env-file` usa los valores por defecto.
- **CORS:** por defecto el backend acepta el dashboard en `http://localhost:3000` y `http://127.0.0.1:3000`. Si lo abres desde otro equipo (por ejemplo `http://192.168.1.50:3000`), agrega ese origen a `CORS_ORIGINS` en `.env` (separados por comas).
- **Los nodos ESP32** necesitan la IP fija de la laptop (reserva una IP en el router) y el puerto 1883 abierto en su firewall.

### Pruebas

```bash
pip install -r requirements-dev.txt
python -m unittest discover tests        # o: pytest
(cd dashboard && npm install && npm test)    # pruebas del dashboard (Node 18.17 o superior)
```

Firmware (lógica de los nodos, sin necesidad de la placa):

```bash
cd bryan/ecotacho-ai-node
g++ -std=gnu++11 -Wall -Wextra -I include extras/test_evento.cpp -o /tmp/test_evento && /tmp/test_evento

cd ../ecotacho-sensor-node
g++ -std=gnu++11 -Wall -Wextra -I include extras/test_sensores.cpp -o /tmp/test_sensores && /tmp/test_sensores
/tmp/test_sensores --json | python extras/validar_json.py   # mensajes validados con el backend real
```

Para compilar un firmware con PlatformIO, copia el `include/secrets.example.h` de su carpeta como `include/secrets.h` y completa tus datos (`secrets.h` está en `.gitignore`). El nodo de sensores **no publica hasta calibrarlo**: sigue [`bryan/ecotacho-sensor-node/README.md`](bryan/ecotacho-sensor-node/README.md).

---

## 📁 Estructura del repositorio

```text
├── app.py                   Backend: ingesta MQTT, correlación, REST y WebSocket
├── logica.py                Lógica pura (validación, correlador, histéresis)
├── tests/                   Pruebas de la lógica y del flujo completo
├── docs/contratos.md        Contratos técnicos (v1.8)
├── docker-compose.yml       Mosquitto + MongoDB + backend
├── docker/mosquitto/        Configuración del broker (con autenticación)
├── dashboard/               Dashboard web (Next.js): tarjetas, gauge, gráficos e historial
├── tools/                   ws_test.html (cliente WebSocket) y simulador/ (nodos simulados)
├── bryan/ecotacho-ai-node/  Firmware del nodo de visión (ESP32-CAM, PlatformIO)
├── bryan/ecotacho-sensor-node/  Firmware del nodo de sensores (ESP32, HX711 + HC-SR04)
├── alvaro/ maricielo/ milagros/ sadith/    Carpetas reservadas (vacías)
├── data/                    Datos de ejemplo y exportes de pruebas
├── .env.example             Variables de entorno de ejemplo (sin secretos)
└── requirements.txt         Dependencias del backend (requirements-dev.txt: pruebas)
```

El backend vive en la raíz del repositorio.

---

## 🔒 Privacidad y límites

- La cámara apunta solo al interior del tacho; **no se guardan ni se transmiten imágenes**, solo la etiqueta de la clase.
- Límites declarados: un objeto a la vez; clasificación solo con la iluminación del chasis; el volumen es una estimación.
- El repositorio es público: nunca subir SSID, contraseñas ni claves (`.env` y `secrets.h` están en `.gitignore`).

---

## 🙏 Reconocimientos y herramientas de terceros

FastAPI, Uvicorn, Motor/PyMongo, MongoDB, Eclipse Mosquitto, paho-mqtt, PlatformIO, PubSubClient, ArduinoJson y Edge Impulse (TinyML).

## 🤖 Declaración de uso de IA

Se usó IA (Claude, Gemini) como apoyo en planificación, redacción y código; el equipo verificó los resultados. El modelo TinyML del nodo de visión (Edge Impulse) está en desarrollo: si se incorpora al producto, se declarará aquí.
