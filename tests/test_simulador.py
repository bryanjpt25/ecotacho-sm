import json
import os
import sys
import unittest

RAIZ = os.path.join(os.path.dirname(__file__), "..")
sys.path.insert(0, RAIZ)
sys.path.insert(0, os.path.join(RAIZ, "tools", "simulador"))

from generador import Simulador  # noqa: E402
from logica import Correlador, Pendiente, parsear_topico, validar_peso, validar_telemetria, validar_vision  # noqa: E402
from simulador import ejecutar, leer_argumentos  # noqa: E402

VALIDADORES = {"vision": validar_vision, "peso": validar_peso, "telemetria": validar_telemetria}


def validar_mensaje(testcase, m, uptime_ms=1234):
    """Un mensaje del simulador debe cumplir exactamente lo que el backend exige."""
    ruta = parsear_topico(m.topico)
    testcase.assertIsNotNone(ruta, f"tópico inválido: {m.topico}")
    _, tipo, nodo = ruta
    payload = m.serializar(uptime_ms)
    if tipo == "estado":
        testcase.assertIn(payload, ("online", "offline"))
        testcase.assertEqual(m.nodo, nodo)
        testcase.assertTrue(m.retain)
        return tipo, payload
    datos = json.loads(payload)
    testcase.assertIsNone(VALIDADORES[tipo](datos), f"{m.topico}: {payload}")
    testcase.assertEqual(datos["uptime_ms"], 1234)
    return tipo, datos


class TestGenerador(unittest.TestCase):
    def test_todos_los_mensajes_cumplen_el_contrato(self):
        for manual in (False, True):
            sim = Simulador(semilla=11, manual=manual)
            mensajes = sim.estado("online") + [sim.telemetria()]
            for _ in range(300):
                mensajes += sim.deposito()
                mensajes.append(sim.telemetria())
                if sim.necesita_vaciado():
                    mensajes.append(sim.vaciado())
            for m in mensajes:
                validar_mensaje(self, m)

    def test_ids_unicos_con_prefijo(self):
        sim = Simulador(semilla=3)
        ids_v, ids_p = [], []
        for _ in range(200):
            for m in sim.deposito():
                d = m.datos
                if m.topico.endswith("vision/evento"):
                    ids_v.append(d["event_id"])
                elif m.topico.endswith("peso/evento"):
                    ids_p.append(d["event_id"])
        self.assertEqual(len(ids_v), len(set(ids_v)))
        self.assertEqual(len(ids_p), len(set(ids_p)))
        self.assertTrue(all(i.startswith("v-") for i in ids_v))
        self.assertTrue(all(i.startswith("p-") for i in ids_p))

    def test_reproducible_con_semilla(self):
        def secuencia(s):
            sim = Simulador(semilla=s)
            return [(m.topico, m.serializar(0), m.espera_s) for _ in range(40) for m in sim.deposito()]

        self.assertEqual(secuencia(5), secuencia(5))
        self.assertNotEqual(secuencia(5), secuencia(6))

    def test_secuencia_de_un_deposito_normal(self):
        sim = Simulador(semilla=1, p_vision_sin_peso=0.0)
        vistos = 0
        for _ in range(100):
            sec = sim.deposito()
            tipos = [m.topico.split("/")[-2] for m in sec]
            if tipos == ["peso"]:
                continue  # sin_clasificar
            vistos += 1
            self.assertEqual(tipos, ["vision", "peso", "vision"])
            self.assertEqual(sec[2].datos["clase"], "vacio")
            self.assertLess(sec[1].espera_s, 8.0)  # dentro de la ventana de correlación
            self.assertGreaterEqual(sec[1].espera_s, 2.0)  # el peso lleva >= 2 s estable
            self.assertNotEqual(sec[0].datos["clase"], "vacio")
            self.assertGreater(sec[1].datos["delta_kg"], 0)
        self.assertGreater(vistos, 80)

    def test_casos_borde_aparecen(self):
        sim = Simulador(semilla=2, p_vision_sin_peso=0.3)
        solo_peso = sin_peso = no_seguro = 0
        for _ in range(400):
            sec = sim.deposito()
            tipos = [m.topico.split("/")[-2] for m in sec]
            if tipos == ["peso"]:
                solo_peso += 1
            elif tipos == ["vision", "vision"]:
                sin_peso += 1
            if any(m.datos.get("clase") == "no_seguro" for m in sec):
                no_seguro += 1
                self.assertLess(sec[0].datos["confianza"], 0.70)
        self.assertGreater(solo_peso, 0)
        self.assertGreater(sin_peso, 0)
        self.assertGreater(no_seguro, 0)

    def test_modo_manual_no_trae_confianza(self):
        sim = Simulador(semilla=4, manual=True)
        for _ in range(30):
            for m in sim.deposito():
                if m.topico.endswith("vision/evento"):
                    self.assertEqual(m.datos["fuente"], "manual")
                    self.assertIsNone(m.datos["confianza"])

    def test_vaciado(self):
        sim = Simulador(semilla=1, volumen_inicial=94)
        while not sim.necesita_vaciado():
            sim.deposito()
        peso_antes = sim.peso
        m = sim.vaciado()
        self.assertLess(m.datos["delta_kg"], 0)
        self.assertAlmostEqual(m.datos["delta_kg"], -round(peso_antes, 2), places=2)
        self.assertEqual(m.datos["peso_total_kg"], 0)
        self.assertLess(sim.volumen, 10)
        self.assertEqual(sim.peso, 0.0)
        validar_mensaje(self, m)

    def test_estado_online_offline(self):
        sim = Simulador()
        for valor in ("online", "offline"):
            msgs = sim.estado(valor)
            self.assertEqual({m.nodo for m in msgs}, {"sensores", "vision"})
            self.assertTrue(all(m.serializar(0) == valor and m.retain for m in msgs))
        self.assertEqual(sim.topico("estado", "vision"), "ecotacho/tacho-sim-01/estado/vision")


class ClienteFalso:
    def __init__(self, nodo, registro, reloj):
        self.nodo, self.registro, self.reloj = nodo, registro, reloj

    def publish(self, topico, payload, qos=0, retain=False):
        self.registro.append((self.reloj(), self.nodo, topico, payload, qos, retain))

    def loop_stop(self):
        pass

    def disconnect(self):
        pass


class TestEjecucion(unittest.TestCase):
    def correr(self, extra=()):
        args = leer_argumentos(["--velocidad", "50", "--max-depositos", "8", "--semilla", "7", *extra])
        t = [0.0]
        registro = []

        def dormir(s):
            t[0] += s

        ejecutar(args, lambda nodo: ClienteFalso(nodo, registro, lambda: t[0]),
                 reloj=lambda: t[0], dormir=dormir, salida=lambda *_: None)
        return registro

    def test_ciclo_completo(self):
        registro = self.correr()
        self.assertGreater(len(registro), 20)
        # al inicio: ambos nodos en línea (retenido); al final: fuera de línea
        inicio, fin = registro[:2], registro[-2:]
        self.assertTrue(all(r[3] == "online" and r[5] for r in inicio))
        self.assertTrue(all(r[3] == "offline" and r[5] for r in fin))
        self.assertEqual({r[1] for r in inicio}, {"sensores", "vision"})
        # cada nodo publica solo en sus tópicos
        for _, nodo, topico, *_ in registro:
            tipo = parsear_topico(topico)[1]
            if tipo in ("telemetria", "peso"):
                self.assertEqual(nodo, "sensores")
            if tipo == "vision":
                self.assertEqual(nodo, "vision")
        # todos los payloads cumplen el contrato; los tiempos no retroceden
        tipos = []
        anterior = -1
        for t, _, topico, payload, qos, _ in registro:
            self.assertGreaterEqual(t, anterior)
            anterior = t
            ruta = parsear_topico(topico)
            if ruta[1] != "estado":
                self.assertIsNone(VALIDADORES[ruta[1]](json.loads(payload)), payload)
            tipos.append(ruta[1])
        self.assertIn("telemetria", tipos)
        self.assertGreaterEqual(tipos.count("vision"), 8)
        self.assertGreaterEqual(tipos.count("peso"), 5)

    def test_el_backend_correlacionaria_los_depositos(self):
        """Reproduce la regla del backend (cola FIFO, ventana de 8 s) sobre lo publicado."""
        registro = self.correr()
        corr = Correlador(8.0)
        correlacionados = sin_peso = sin_clasificar = 0
        for t, _, topico, payload, _, _ in registro:
            ruta = parsear_topico(topico)
            if ruta[1] not in ("vision", "peso"):
                continue
            d = json.loads(payload)
            # el reloj falso va acelerado: se convierte a tiempo "real" del dispositivo (x50)
            ahora = t * 50
            sin_peso += len(corr.vencidos(ahora))
            if ruta[1] == "vision" and d["clase"] != "vacio":
                corr.agregar(Pendiente(ruta[0], d["event_id"], d["clase"], d["fuente"], ahora))
            elif ruta[1] == "peso" and d["delta_kg"] > 0:
                if corr.siguiente(ruta[0]):
                    corr.quitar_primero(ruta[0])
                    correlacionados += 1
                else:
                    sin_clasificar += 1
        self.assertGreaterEqual(correlacionados, 4)
        self.assertLessEqual(sin_peso, 3)

    def test_modo_manual_en_la_ejecucion(self):
        registro = self.correr(["--manual"])
        for _, _, topico, payload, _, _ in registro:
            if topico.endswith("vision/evento"):
                self.assertEqual(json.loads(payload)["fuente"], "manual")

    def test_tacho_personalizado(self):
        registro = self.correr(["--tacho", "tacho-sim-02"])
        self.assertTrue(all(r[2].startswith("ecotacho/tacho-sim-02/") for r in registro))


if __name__ == "__main__":
    unittest.main()
