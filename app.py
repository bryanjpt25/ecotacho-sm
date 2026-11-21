"""EcoTacho SM — backend: ingesta MQTT -> MongoDB, correlación visión + peso y API.

Contratos: docs/contratos.md. Implementa la ingesta, la correlación y los endpoints
REST (salud, estado, depositos, resumen) y el WebSocket /ws/tacho.
"""
import asyncio
import json
import os
import time
import uuid
from contextlib import asynccontextmanager
from datetime import datetime, timezone

import paho.mqtt.client as mqtt
from fastapi import FastAPI, WebSocket
from fastapi.middleware.cors import CORSMiddleware
from fastapi.responses import JSONResponse
from motor.motor_asyncio import AsyncIOMotorClient
from pymongo import ReturnDocument
from pymongo.errors import ConnectionFailure, DuplicateKeyError, PyMongoError

from logica import (
    Correlador,
    Pendiente,
    actualizar_alerta,
    armar_resumen,
    limites_periodo,
    parsear_fecha_iso,
    parsear_topico,
    resolver_estado,
    validar_peso,
    validar_telemetria,
    validar_vision,
)

MONGO_URI = os.getenv("MONGO_URI", "mongodb://localhost:27017")
MQTT_BROKER = os.getenv("MQTT_BROKER", "localhost")
MQTT_PORT = int(os.getenv("MQTT_PORT", "1883"))
MQTT_USER = os.getenv("MQTT_USER", "")
MQTT_PASSWORD = os.getenv("MQTT_PASSWORD", "")


def nuevo_client_id():
    """Un client_id fijo haría que dos instancias del backend se expulsen del broker en bucle."""
    return os.getenv("MQTT_CLIENT_ID") or f"ecotacho-backend-{uuid.uuid4().hex[:6]}"


MQTT_CLIENT_ID = nuevo_client_id()
API_VERSION = "1.7.0"  # misma versión que docs/contratos.md
DEFAULT_TACHO_ID = os.getenv("DEFAULT_TACHO_ID", "tacho-unmsm-01")
CORS_ORIGINS = [o.strip() for o in os.getenv("CORS_ORIGINS", "http://localhost:3000").split(",") if o.strip()]

TICK = "__tick__"

mongo_client = AsyncIOMotorClient(MONGO_URI, serverSelectionTimeoutMS=2000, tz_aware=True)
db = mongo_client["ecotacho_db"]
correlador = Correlador()
alertas = {}  # tacho_id -> alerta_llenado vigente (con histéresis)


class Conexiones:
    """Clientes WebSocket conectados, agrupados por tacho. Cada uno tiene su propia cola de salida."""

    def __init__(self):
        self._por_tacho = {}

    def agregar(self, tacho_id, cola):
        self._por_tacho.setdefault(tacho_id, set()).add(cola)

    def quitar(self, tacho_id, cola):
        clientes = self._por_tacho.get(tacho_id)
        if clientes is None:
            return
        clientes.discard(cola)
        if not clientes:
            del self._por_tacho[tacho_id]

    def difundir(self, tacho_id, tipo, data):
        for cola in list(self._por_tacho.get(tacho_id, ())):
            try:
                cola.put_nowait({"tipo": tipo, "data": data})
            except asyncio.QueueFull:
                print("[WS] cliente lento: mensaje descartado")


conexiones = Conexiones()

loop = None
cola = None
indices_listos = None
indices_con_error = []  # índices que no se pudieron crear (se muestra en /api/v1/salud)

# --- MQTT (corre en el hilo de paho; solo encola mensajes hacia asyncio) ---------------
mqtt_client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id=MQTT_CLIENT_ID)
if MQTT_USER:  # el broker del Compose exige usuario y contraseña (allow_anonymous false)
    mqtt_client.username_pw_set(MQTT_USER, MQTT_PASSWORD)


def on_connect(client, userdata, flags, reason_code, properties):
    if reason_code.is_failure:
        print(f"[MQTT] Conexión rechazada: {reason_code} (revisa MQTT_USER y MQTT_PASSWORD)")
        return
    print(f"[MQTT] Conectado al broker como {MQTT_CLIENT_ID}")
    client.subscribe("ecotacho/#")  # se re-suscribe en cada reconexión


def on_disconnect(client, userdata, disconnect_flags, reason_code, properties):
    print(f"[MQTT] Desconectado: {reason_code}")


def _encolar(item):
    try:
        cola.put_nowait(item)
    except asyncio.QueueFull:
        print("[Cola] llena: mensaje descartado")


def on_message(client, userdata, msg):
    if loop is not None and cola is not None:
        loop.call_soon_threadsafe(_encolar, (msg.topic, bytes(msg.payload), bool(msg.retain)))


mqtt_client.on_connect = on_connect
mqtt_client.on_disconnect = on_disconnect
mqtt_client.on_message = on_message


# --- Persistencia ---------------------------------------------------------------------
_STR = {"$type": "string"}
INDICES = [
    # (colección, claves, opciones)
    ("telemetry_logs", [("tacho_id", 1), ("received_at", 1)], {}),
    ("telemetry_logs", "event_id", {"unique": True, "partialFilterExpression": {"event_id": _STR}}),
    ("classification_events", [("tacho_id", 1), ("received_at", 1)], {}),
    ("classification_events", "event_id", {"unique": True}),
    ("deposits", [("tacho_id", 1), ("received_at", 1)], {}),
    ("deposits", "event_id_peso", {"unique": True}),
    ("deposits", "event_id_vision", {"unique": True, "partialFilterExpression": {"event_id_vision": _STR}}),
    ("node_status", [("tacho_id", 1), ("nodo", 1)], {"unique": True}),
]


async def preparar_indices():
    """Crea los índices. Reintenta solo si MongoDB no responde; cualquier otro error se muestra completo."""
    while True:
        fallidos = []
        try:
            for coleccion, claves, opciones in INDICES:
                try:
                    await db[coleccion].create_index(claves, **opciones)
                except ConnectionFailure:
                    raise
                except PyMongoError as e:  # p. ej. datos duplicados que impiden un índice único
                    fallidos.append(f"{coleccion}:{claves}")
                    print(f"[Mongo] ERROR creando el índice {coleccion} {claves}: {e}")
        except ConnectionFailure as e:
            print(f"[Mongo] Esperando a MongoDB: {e}")
            await asyncio.sleep(3)
            continue
        except Exception as e:
            print(f"[Mongo] Error inesperado preparando índices: {e!r}")
            await asyncio.sleep(10)
            continue
        indices_con_error[:] = fallidos
        indices_listos.set()
        if fallidos:
            print(f"[Mongo] Índices listos CON ERRORES ({len(fallidos)}): la ingesta sigue, sin esas garantías")
        else:
            print("[Mongo] Índices listos")
        return


async def limpiar_pendientes_huerfanos():
    """La cola de correlación vive en memoria: tras un reinicio, toda visión 'pendiente' quedó huérfana."""
    r = await db.classification_events.update_many(
        {"estado_correlacion": "pendiente"}, {"$set": {"estado_correlacion": "sin_peso"}}
    )
    if r.modified_count:
        print(f"[Correlación] {r.modified_count} visión(es) pendiente(s) de antes del reinicio marcadas sin_peso")


async def expirar_vencidos():
    for p in correlador.vencidos(time.monotonic()):
        await db.classification_events.update_one(
            {"event_id": p.event_id}, {"$set": {"estado_correlacion": "sin_peso"}}
        )
        print(f"[Correlación] {p.event_id} ({p.clase}) sin peso en la ventana")


async def procesar_vision(tacho_id, d, recibido):
    error = validar_vision(d)
    if error:
        print(f"[Ingesta] vision descartado: {error}")
        return
    clase = d["clase"]
    doc = {
        "tacho_id": tacho_id,
        "event_id": d["event_id"],
        "clase": clase,
        "confianza": d.get("confianza"),
        "fuente": d["fuente"],
        "uptime_ms": d["uptime_ms"],
        "received_at": recibido,
        "estado_correlacion": None if clase == "vacio" else "pendiente",
    }
    try:
        await db.classification_events.insert_one(doc)
    except DuplicateKeyError:
        print(f"[Ingesta] {d['event_id']} duplicado: ignorado")
        return
    print(f"[Ingesta] vision {d['event_id']} -> {clase}")
    if clase != "vacio":
        correlador.agregar(Pendiente(tacho_id, d["event_id"], clase, d["fuente"], time.monotonic()))


async def procesar_peso(tacho_id, d, recibido):
    error = validar_peso(d)
    if error:
        print(f"[Ingesta] peso descartado: {error}")
        return
    await expirar_vencidos()
    delta = float(d["delta_kg"])
    if delta < 0:  # retiro o vaciado: no crea depósito
        if await db.telemetry_logs.find_one({"event_id": d["event_id"]}, {"_id": 1}):
            print(f"[Ingesta] {d['event_id']} duplicado: ignorado")
            return
        try:
            await db.telemetry_logs.insert_one(
                {
                    "tacho_id": tacho_id,
                    "volumen_pct": None,
                    "peso_total_kg": d["peso_total_kg"],
                    "uptime_ms": d["uptime_ms"],
                    "evento": "retiro",
                    "delta_kg": delta,
                    "event_id": d["event_id"],
                    "received_at": recibido,
                }
            )
        except DuplicateKeyError:
            print(f"[Ingesta] {d['event_id']} duplicado en índices: ignorado")
            return
        print(f"[Ingesta] retiro {d['event_id']} ({delta} kg)")
        return
    if delta == 0:
        print(f"[Ingesta] {d['event_id']} con delta_kg = 0: ignorado")
        return
    if await db.deposits.find_one({"event_id_peso": d["event_id"]}, {"_id": 1}):
        print(f"[Ingesta] {d['event_id']} duplicado: ignorado")
        return
    pend = correlador.siguiente(tacho_id)
    deposito = {
        "tacho_id": tacho_id,
        "event_id_vision": pend.event_id if pend else None,
        "event_id_peso": d["event_id"],
        "clase": pend.clase if pend else "sin_clasificar",
        "delta_kg": delta,
        "peso_total_kg": d["peso_total_kg"],
        "fuente": pend.fuente if pend else None,
        "received_at": recibido,
    }
    try:
        await db.deposits.insert_one(deposito)
    except DuplicateKeyError:
        print(f"[Ingesta] {d['event_id']} duplicado en índices: ignorado")
        return
    if pend:
        correlador.quitar_primero(tacho_id)
        await db.classification_events.update_one(
            {"event_id": pend.event_id}, {"$set": {"estado_correlacion": "correlacionado"}}
        )
    print(f"[Correlación] depósito {deposito['clase']} {delta} kg")
    conexiones.difundir(
        tacho_id,
        "deposito",
        {
            "clase": deposito["clase"],
            "delta_kg": delta,
            "peso_total_kg": d["peso_total_kg"],
            "fuente": deposito["fuente"],
            "received_at": iso(recibido),
        },
    )


async def cargar_alerta(tacho_id):
    """Recupera la alerta vigente desde la última telemetría guardada (tras un reinicio)."""
    ultima = await db.telemetry_logs.find_one(
        {"tacho_id": tacho_id, "volumen_pct": {"$ne": None}}, sort=[("received_at", -1)]
    )
    if ultima is None:
        return False
    if "alerta_llenado" in ultima:
        return bool(ultima["alerta_llenado"])
    return actualizar_alerta(False, ultima["volumen_pct"])  # registros antiguos sin el campo


async def procesar(topic, raw, retenido=False):
    ruta = parsear_topico(topic)
    if ruta is None:
        print(f"[Ingesta] tópico ignorado: {topic}")
        return
    tacho_id, tipo, nodo = ruta
    recibido = datetime.now(timezone.utc)

    if retenido and tipo != "estado":  # la repetición de un evento retenido no es un dato nuevo
        print(f"[Ingesta] mensaje retenido ignorado en {topic}")
        return

    if tipo == "estado":  # texto plano, no JSON
        estado = raw.decode("utf-8", errors="replace").strip()
        if estado not in ("online", "offline"):
            print(f"[Ingesta] estado inválido en {topic}: {estado!r}")
            return
        cambios = {"$set": {"estado": estado}}
        if retenido:  # repetición del broker: no se sabe cuándo se vio al nodo
            cambios["$setOnInsert"] = {"last_seen": None}
        else:
            cambios["$set"]["last_seen"] = recibido
        previo = await db.node_status.find_one_and_update(
            {"tacho_id": tacho_id, "nodo": nodo},
            cambios,
            upsert=True,
            return_document=ReturnDocument.BEFORE,
        )
        last_seen, difundir = resolver_estado(previo, estado, retenido, recibido)
        print(f"[Estado] {nodo}: {estado}" + (" (retenido)" if retenido else ""))
        if difundir:
            conexiones.difundir(
                tacho_id, "estado_nodo", {"nodo": nodo, "estado": estado, "last_seen": iso(last_seen)}
            )
        return

    try:
        datos = json.loads(raw.decode("utf-8"))
    except ValueError:
        print(f"[Ingesta] JSON malformado en {topic}: descartado")
        return
    if not isinstance(datos, dict):
        print(f"[Ingesta] {topic}: se esperaba un objeto JSON")
        return

    if tipo == "vision":
        await procesar_vision(tacho_id, datos, recibido)
    elif tipo == "peso":
        await procesar_peso(tacho_id, datos, recibido)
    elif tipo == "telemetria":
        error = validar_telemetria(datos)
        if error:
            print(f"[Ingesta] telemetria descartada: {error}")
            return
        previa = alertas.get(tacho_id)
        if previa is None:  # primer mensaje desde el arranque: se recupera lo guardado
            previa = await cargar_alerta(tacho_id)
        alerta = actualizar_alerta(previa, datos["volumen_pct"])
        await db.telemetry_logs.insert_one(
            {
                "tacho_id": tacho_id,
                "volumen_pct": datos["volumen_pct"],
                "peso_total_kg": datos["peso_total_kg"],
                "alerta_llenado": alerta,
                "uptime_ms": datos["uptime_ms"],
                "received_at": recibido,
            }
        )
        alertas[tacho_id] = alerta
        conexiones.difundir(
            tacho_id,
            "telemetria",
            {
                "volumen_pct": datos["volumen_pct"],
                "peso_total_kg": datos["peso_total_kg"],
                "alerta_llenado": alerta,
                "received_at": iso(recibido),
            },
        )
        if alerta != previa:  # la alerta se activó o se limpió
            print(f"[Alerta] llenado {'ACTIVA' if alerta else 'limpia'} ({datos['volumen_pct']} %)")
            conexiones.difundir(
                tacho_id,
                "alerta_llenado",
                {"activa": alerta, "volumen_pct": datos["volumen_pct"], "received_at": iso(recibido)},
            )


async def trabajador():
    """Único consumidor de la cola: procesa los mensajes uno por uno (sin condiciones de carrera)."""
    await indices_listos.wait()
    try:
        await limpiar_pendientes_huerfanos()
    except PyMongoError as e:
        print(f"[Correlación] No se pudo limpiar pendientes huérfanos: {e}")
    while True:
        topic, raw, retenido = await cola.get()
        try:
            if topic == TICK:
                await expirar_vencidos()
            else:
                await procesar(topic, raw, retenido)
        except Exception as e:
            print(f"[Ingesta] Error procesando {topic}: {e}")


async def ticker():
    while True:
        await asyncio.sleep(1)
        _encolar((TICK, b"", False))


# --- Aplicación -----------------------------------------------------------------------
@asynccontextmanager
async def lifespan(app):
    global loop, cola, indices_listos
    loop = asyncio.get_running_loop()
    cola = asyncio.Queue(maxsize=1000)
    indices_listos = asyncio.Event()
    tareas = [
        asyncio.create_task(preparar_indices()),
        asyncio.create_task(trabajador()),
        asyncio.create_task(ticker()),
    ]
    try:
        mqtt_client.connect_async(MQTT_BROKER, MQTT_PORT, 60)
        mqtt_client.loop_start()  # reintenta la conexión inicial por su cuenta
    except Exception as e:
        print(f"[Startup] No se pudo iniciar el cliente MQTT: {e}")
    yield
    mqtt_client.disconnect()
    mqtt_client.loop_stop()
    for t in tareas:
        t.cancel()
    mongo_client.close()


app = FastAPI(title="EcoTacho SM Backend", version=API_VERSION, lifespan=lifespan)
app.add_middleware(
    CORSMiddleware,
    allow_origins=CORS_ORIGINS,
    allow_methods=["GET"],
    allow_headers=["*"],
)


@app.get("/api/v1/salud")
async def salud():
    try:
        await db.command("ping")
        mongo = "ok"
    except Exception:
        mongo = "error"
    mqtt_estado = "ok" if mqtt_client.is_connected() else "error"
    indices = "error" if indices_con_error else "ok"
    return {
        "status": "ok" if mongo == "ok" and mqtt_estado == "ok" and indices == "ok" else "degradado",
        "mongo": mongo,
        "mqtt": mqtt_estado,
        "indices": indices,
    }


# --- Errores y utilidades de la API ----------------------------------------------------
class ErrorApi(Exception):
    def __init__(self, status, codigo, mensaje):
        self.status = status
        self.codigo = codigo
        self.mensaje = mensaje


@app.exception_handler(ErrorApi)
async def manejar_error_api(request, exc):
    return JSONResponse(
        status_code=exc.status,
        content={"error": {"codigo": exc.codigo, "mensaje": exc.mensaje}},
    )


@app.exception_handler(PyMongoError)
async def manejar_error_mongo(request, exc):
    return JSONResponse(
        status_code=503,
        content={"error": {"codigo": "mongo_no_disponible", "mensaje": "MongoDB no está disponible"}},
    )


def iso(dt):
    if dt is None:
        return None
    if dt.tzinfo is None:
        dt = dt.replace(tzinfo=timezone.utc)
    return dt.astimezone(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")


def leer_fecha(nombre, valor):
    if valor is None or valor == "":
        return None
    try:
        return parsear_fecha_iso(valor)
    except ValueError:
        raise ErrorApi(400, "parametro_invalido", f"{nombre} debe ser ISO-8601 (ej. 2026-11-18T21:45:00Z)")


# --- Endpoints REST -----------------------------------------------------------------------
async def leer_estado_actual(tacho_id):
    """Última telemetría y estado de los nodos de un tacho. Devuelve (hay_datos, telemetria, nodos)."""
    tele = await db.telemetry_logs.find_one(
        {"tacho_id": tacho_id, "volumen_pct": {"$ne": None}}, sort=[("received_at", -1)]
    )
    docs_nodos = await db.node_status.find({"tacho_id": tacho_id}).to_list(length=10)
    nodos = {n: {"estado": "desconocido", "last_seen": None} for n in ("sensores", "vision")}
    for d in docs_nodos:
        if d["nodo"] in nodos:
            nodos[d["nodo"]] = {"estado": d["estado"], "last_seen": iso(d.get("last_seen"))}
    return (tele is not None or bool(docs_nodos)), tele, nodos


def alerta_vigente(tacho_id, tele):
    """Alerta de llenado vigente: la de memoria o, si no hay (reinicio), la guardada en la última telemetría."""
    alerta = alertas.get(tacho_id)
    if alerta is not None:
        return alerta
    if tele is None:
        return False
    if "alerta_llenado" in tele:
        return bool(tele["alerta_llenado"])
    return actualizar_alerta(False, tele["volumen_pct"])  # registros antiguos sin el campo


@app.get("/api/v1/tachos/{tacho_id}/estado")
async def estado(tacho_id: str):
    hay_datos, tele, nodos = await leer_estado_actual(tacho_id)
    if not hay_datos:
        raise ErrorApi(404, "tacho_no_encontrado", f"No hay datos del tacho {tacho_id}")
    volumen = tele["volumen_pct"] if tele else None
    return {
        "tacho_id": tacho_id,
        "volumen_pct": volumen,
        "peso_total_kg": tele["peso_total_kg"] if tele else None,
        "alerta_llenado": alerta_vigente(tacho_id, tele),
        "nodos": nodos,
        "actualizado_en": iso(tele["received_at"]) if tele else None,
    }


@app.get("/api/v1/depositos")
async def depositos(
    desde: str | None = None,
    hasta: str | None = None,
    limite: str = "50",
    tacho_id: str = DEFAULT_TACHO_ID,
):
    d = leer_fecha("desde", desde)
    h = leer_fecha("hasta", hasta)
    if d and h and d > h:
        raise ErrorApi(400, "parametro_invalido", "desde no puede ser posterior a hasta")
    try:
        lim = int(limite)
    except ValueError:
        lim = 0
    if not 1 <= lim <= 500:
        raise ErrorApi(400, "parametro_invalido", "limite debe ser un entero entre 1 y 500")

    filtro = {"tacho_id": tacho_id}
    rango = {}
    if d:
        rango["$gte"] = d
    if h:
        rango["$lte"] = h
    if rango:
        filtro["received_at"] = rango

    total = await db.deposits.count_documents(filtro)
    proyeccion = {
        "_id": 0,
        "event_id_vision": 1,
        "event_id_peso": 1,
        "clase": 1,
        "delta_kg": 1,
        "peso_total_kg": 1,
        "fuente": 1,
        "received_at": 1,
    }
    items = []
    async for doc in db.deposits.find(filtro, proyeccion).sort("received_at", -1).limit(lim):
        doc["received_at"] = iso(doc["received_at"])
        items.append(doc)
    return {"total": total, "items": items}


@app.get("/api/v1/resumen")
async def resumen(periodo: str = "semana", tacho_id: str = DEFAULT_TACHO_ID):
    try:
        desde, hasta = limites_periodo(periodo, datetime.now(timezone.utc))
    except ValueError as e:
        raise ErrorApi(400, "parametro_invalido", str(e))
    grupos = await db.deposits.aggregate(
        [
            {"$match": {"tacho_id": tacho_id, "received_at": {"$gte": desde, "$lte": hasta}}},
            {"$group": {"_id": "$clase", "kg": {"$sum": "$delta_kg"}, "n": {"$sum": 1}}},
        ]
    ).to_list(length=None)
    return {"periodo": periodo, "desde": iso(desde), "hasta": iso(hasta), **armar_resumen(grupos)}


# --- WebSocket ------------------------------------------------------------------------------
async def mensajes_iniciales(tacho_id):
    """Al conectarse: un estado_nodo por nodo y la última telemetría (si existe)."""
    _, tele, nodos = await leer_estado_actual(tacho_id)
    mensajes = [
        {"tipo": "estado_nodo", "data": {"nodo": n, "estado": v["estado"], "last_seen": v["last_seen"]}}
        for n, v in nodos.items()
    ]
    if tele:
        mensajes.append(
            {
                "tipo": "telemetria",
                "data": {
                    "volumen_pct": tele["volumen_pct"],
                    "peso_total_kg": tele["peso_total_kg"],
                    "alerta_llenado": alerta_vigente(tacho_id, tele),
                    "received_at": iso(tele["received_at"]),
                },
            }
        )
    return mensajes


@app.websocket("/ws/tacho")
async def ws_tacho(ws: WebSocket, tacho_id: str = DEFAULT_TACHO_ID):
    await ws.accept()
    salida = asyncio.Queue(maxsize=100)
    conexiones.agregar(tacho_id, salida)  # primero se registra, para no perder eventos durante el arranque
    tareas = []
    try:
        for mensaje in await mensajes_iniciales(tacho_id):
            await ws.send_json(mensaje)

        async def escritor():
            while True:
                await ws.send_json(await salida.get())

        async def lector():  # se ignora lo que envíe el cliente; solo detecta la desconexión
            while True:
                if (await ws.receive())["type"] == "websocket.disconnect":
                    return

        tareas = [asyncio.create_task(escritor()), asyncio.create_task(lector())]
        hechas, _ = await asyncio.wait(tareas, return_when=asyncio.FIRST_COMPLETED)
        for t in hechas:
            t.exception()  # marca la excepción como atendida
    except PyMongoError:
        try:
            await ws.close(code=1011)
        except Exception:
            pass
    except Exception as e:
        print(f"[WS] conexión cerrada: {e}")
    finally:
        for t in tareas:
            t.cancel()
        conexiones.quitar(tacho_id, salida)
