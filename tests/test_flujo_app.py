"""Pruebas del flujo completo de app.py (ingesta, correlación, API) con MongoDB en memoria.

Requieren:  pip install -r requirements-dev.txt
Ejecutar:   python -m unittest discover tests      (o: pytest)
"""
import asyncio
import json
import os
import sys
import unittest
from datetime import datetime, timezone
from unittest import mock

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))

try:
    from mongomock_motor import AsyncMongoMockClient
    from pymongo.errors import OperationFailure, ServerSelectionTimeoutError

    import app as A
    from logica import Correlador
    HAY_DEPENDENCIAS = True
except ImportError:  # pragma: no cover
    HAY_DEPENDENCIAS = False

T = "ecotacho/t1"


def vision(event_id, clase="plastico", fuente="ia"):
    return json.dumps({"event_id": event_id, "clase": clase, "confianza": 0.9 if fuente == "ia" else None,
                       "fuente": fuente, "uptime_ms": 1}).encode()


def peso(event_id, delta, total=1.0):
    return json.dumps({"event_id": event_id, "delta_kg": delta, "peso_total_kg": total, "uptime_ms": 2}).encode()


def tele(vol):
    return json.dumps({"volumen_pct": vol, "peso_total_kg": 1.0, "uptime_ms": 3}).encode()




class DbConFallos:
    """Envuelve la base para que create_index falle como se indique (el patch directo no llega a la app)."""

    def __init__(self, real, falla):
        self._real, self._falla, self.llamadas = real, falla, 0

    def __getitem__(self, nombre):
        db = self

        class Coleccion:
            async def create_index(self, *a, **k):
                db.llamadas += 1
                error = db._falla(nombre, db.llamadas)
                if error:
                    raise error
                return await db._real[nombre].create_index(*a, **k)

        return Coleccion()

@unittest.skipUnless(HAY_DEPENDENCIAS, "faltan dependencias: pip install -r requirements-dev.txt")
class TestFlujo(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self):
        A.db = AsyncMongoMockClient()["test"]
        A.correlador = Correlador()
        A.conexiones = A.Conexiones()
        A.alertas.clear()
        A.indices_con_error.clear()
        A.indices_listos = asyncio.Event()
        await A.preparar_indices()
        self.ws = asyncio.Queue()
        A.conexiones.agregar("t1", self.ws)

    def eventos_ws(self):
        tipos = []
        while not self.ws.empty():
            tipos.append(self.ws.get_nowait()["tipo"])
        return tipos

    async def depositos(self):
        return [(d["clase"], d["delta_kg"]) async for d in A.db.deposits.find()]

    # --- correlación -----------------------------------------------------------------
    async def test_vision_mas_peso_crea_deposito_correlacionado(self):
        await A.procesar(f"{T}/vision/evento", vision("v-aaaa-000001"))
        await A.procesar(f"{T}/peso/evento", peso("p-bbbb-000001", 0.31))
        self.assertEqual(await self.depositos(), [("plastico", 0.31)])
        ev = await A.db.classification_events.find_one({"event_id": "v-aaaa-000001"})
        self.assertEqual(ev["estado_correlacion"], "correlacionado")
        self.assertEqual(self.eventos_ws(), ["deposito"])

    async def test_peso_sin_vision_es_sin_clasificar(self):
        await A.procesar(f"{T}/peso/evento", peso("p-bbbb-000001", 0.2))
        dep = await A.db.deposits.find_one()
        self.assertEqual(dep["clase"], "sin_clasificar")
        self.assertIsNone(dep["fuente"])
        self.assertIsNone(dep["event_id_vision"])

    async def test_dos_sin_clasificar_conviven(self):
        await A.procesar(f"{T}/peso/evento", peso("p-bbbb-000001", 0.2))
        await A.procesar(f"{T}/peso/evento", peso("p-bbbb-000002", 0.3))
        self.assertEqual(await A.db.deposits.count_documents({}), 2)

    async def test_vision_sin_peso_vence_a_sin_peso(self):
        A.correlador.ventana_s = 0.05
        await A.procesar(f"{T}/vision/evento", vision("v-aaaa-000001", "otros"))
        await asyncio.sleep(0.1)
        await A.expirar_vencidos()
        ev = await A.db.classification_events.find_one({"event_id": "v-aaaa-000001"})
        self.assertEqual(ev["estado_correlacion"], "sin_peso")

    async def test_vacio_no_se_correlaciona(self):
        await A.procesar(f"{T}/vision/evento", vision("v-aaaa-000001", "vacio"))
        ev = await A.db.classification_events.find_one()
        self.assertIsNone(ev["estado_correlacion"])
        self.assertEqual(A.correlador.total(), 0)

    # --- deduplicación -------------------------------------------------------------------
    async def test_peso_duplicado_se_ignora(self):
        for _ in range(2):
            await A.procesar(f"{T}/peso/evento", peso("p-bbbb-000001", 0.31))
        self.assertEqual(await A.db.deposits.count_documents({}), 1)

    async def test_retiro_no_crea_deposito_y_se_deduplica(self):
        for _ in range(2):  # mismo event_id dos veces (corrección de la v1.7)
            await A.procesar(f"{T}/peso/evento", peso("p-bbbb-000003", -0.5, 0.01))
        self.assertEqual(await A.db.deposits.count_documents({}), 0)
        self.assertEqual(await A.db.telemetry_logs.count_documents({"evento": "retiro"}), 1)

    async def test_vision_duplicada_se_ignora(self):
        for _ in range(2):
            await A.procesar(f"{T}/vision/evento", vision("v-aaaa-000001"))
        self.assertEqual(await A.db.classification_events.count_documents({}), 1)
        self.assertEqual(A.correlador.total(), 1)

    # --- alerta de llenado ---------------------------------------------------------------
    async def test_alerta_con_histeresis_y_evento_solo_al_cambiar(self):
        for vol in (50, 90, 80, 70):
            await A.procesar(f"{T}/telemetria", tele(vol))
        tipos = self.eventos_ws()
        self.assertEqual(tipos.count("telemetria"), 4)
        self.assertEqual(tipos.count("alerta_llenado"), 2)  # se activó (90) y se limpió (70)

    async def test_alerta_sobrevive_al_reinicio(self):
        await A.procesar(f"{T}/telemetria", tele(90))
        A.alertas.clear()  # simula el reinicio del backend
        await A.procesar(f"{T}/telemetria", tele(80))  # sigue en la zona de histéresis
        ultima = await A.db.telemetry_logs.find_one({"volumen_pct": 80})
        self.assertTrue(ultima["alerta_llenado"])

    # --- estado de nodos y retenidos -------------------------------------------------
    async def test_retenido_no_toca_last_seen(self):
        await A.procesar(f"{T}/estado/vision", b"online", retenido=True)
        nodo = await A.db.node_status.find_one({"nodo": "vision"})
        self.assertEqual(nodo["estado"], "online")
        self.assertIsNone(nodo["last_seen"])
        await A.procesar(f"{T}/estado/vision", b"online")  # en vivo
        nodo = await A.db.node_status.find_one({"nodo": "vision"})
        self.assertIsNotNone(nodo["last_seen"])

    async def test_retenido_en_otros_topicos_se_ignora(self):
        await A.procesar(f"{T}/telemetria", tele(10), retenido=True)
        self.assertEqual(await A.db.telemetry_logs.count_documents({}), 0)

    async def test_mensajes_invalidos_no_rompen(self):
        await A.procesar(f"{T}/vision/evento", b"{no es json")
        await A.procesar(f"{T}/vision/evento", b"[1, 2]")
        await A.procesar(f"{T}/peso/evento", peso("x-1", 0.3))  # event_id sin prefijo p-
        await A.procesar("otro/t1/peso/evento", peso("p-a-1", 0.3))
        self.assertEqual(await A.db.deposits.count_documents({}), 0)

    # --- arranque --------------------------------------------------------------------------
    async def test_pendientes_huerfanos_pasan_a_sin_peso(self):
        await A.procesar(f"{T}/vision/evento", vision("v-aaaa-000001"))
        A.correlador = Correlador()  # simula el reinicio: la cola en memoria se pierde
        await A.limpiar_pendientes_huerfanos()
        ev = await A.db.classification_events.find_one({"event_id": "v-aaaa-000001"})
        self.assertEqual(ev["estado_correlacion"], "sin_peso")

    # --- índices -----------------------------------------------------------------------------
    async def test_indices_reintenta_solo_si_mongo_no_responde(self):
        real = A.db
        A.db = DbConFallos(real, lambda coleccion, n: ServerSelectionTimeoutError("sin conexión") if n == 1 else None)
        A.indices_listos = asyncio.Event()
        with mock.patch.object(A.asyncio, "sleep", new=mock.AsyncMock()):
            await asyncio.wait_for(A.preparar_indices(), 5)
        self.assertTrue(A.indices_listos.is_set())
        self.assertEqual(A.indices_con_error, [])
        self.assertGreater(A.db.llamadas, len(A.INDICES))  # el primer intento se repitió completo

    async def test_error_de_indice_no_es_de_conexion_queda_registrado(self):
        real = A.db
        A.db = DbConFallos(real, lambda coleccion, n: OperationFailure("E11000 duplicate key") if coleccion == "deposits" else None)
        A.indices_listos = asyncio.Event()
        await asyncio.wait_for(A.preparar_indices(), 5)  # no se queda en bucle
        self.assertTrue(A.indices_listos.is_set())
        self.assertEqual(len(A.indices_con_error), 3)  # los 3 índices de deposits; los demás se crearon

    # --- API ----------------------------------------------------------------------------------
    async def test_depositos_y_resumen(self):
        await A.procesar(f"{T}/vision/evento", vision("v-aaaa-000001", "plastico"))
        await A.procesar(f"{T}/peso/evento", peso("p-bbbb-000001", 0.31))
        await asyncio.sleep(0.01)  # Mongo guarda milisegundos: evita un empate en received_at
        await A.procesar(f"{T}/peso/evento", peso("p-bbbb-000002", 0.2))
        r = await A.depositos(tacho_id="t1")
        self.assertEqual(r["total"], 2)
        self.assertEqual(r["items"][0]["clase"], "sin_clasificar")  # el más reciente primero
        res = await A.resumen(periodo="dia", tacho_id="t1")
        self.assertEqual(res["depositos"], 2)
        self.assertEqual(res["total_kg"], 0.51)
        with self.assertRaises(A.ErrorApi):
            await A.depositos(limite="0", tacho_id="t1")
        with self.assertRaises(A.ErrorApi):
            await A.resumen(periodo="mes", tacho_id="t1")

    async def test_estado_404_y_luego_con_datos(self):
        with self.assertRaises(A.ErrorApi) as ctx:
            await A.estado("t1")
        self.assertEqual(ctx.exception.status, 404)
        await A.procesar(f"{T}/telemetria", tele(45))
        r = await A.estado("t1")
        self.assertEqual(r["volumen_pct"], 45)
        self.assertEqual(r["nodos"]["vision"]["estado"], "desconocido")


@unittest.skipUnless(HAY_DEPENDENCIAS, "faltan dependencias: pip install -r requirements-dev.txt")
class TestConfiguracion(unittest.TestCase):
    def test_conexiones_quita_claves_vacias(self):
        c = A.Conexiones()
        q = asyncio.Queue()
        c.agregar("t1", q)
        c.quitar("t1", q)
        c.quitar("t1", q)  # no debe fallar
        c.quitar("otro", q)
        self.assertEqual(c._por_tacho, {})

    def test_client_id_unico_por_instancia(self):
        with mock.patch.dict(os.environ):
            os.environ.pop("MQTT_CLIENT_ID", None)
            ids = {A.nuevo_client_id() for _ in range(5)}
            self.assertEqual(len(ids), 5)
            self.assertTrue(all(i.startswith("ecotacho-backend-") for i in ids))
            os.environ["MQTT_CLIENT_ID"] = "fijo"
            self.assertEqual(A.nuevo_client_id(), "fijo")


if __name__ == "__main__":
    unittest.main()
