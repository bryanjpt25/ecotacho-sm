"""Generador de mensajes MQTT conformes a docs/contratos.md (sin red; se prueba con unittest).

Simula los dos nodos del tacho:
  * `sensores` (ESP32 con HX711 + HC-SR04): telemetría periódica y eventos de peso.
  * `vision`   (ESP32-CAM): eventos de clasificación.
Cada Mensaje lleva su espera (en segundos) respecto al anterior de la misma secuencia.
"""
import json
import random
from dataclasses import dataclass, field

# Clase de cada depósito simulado y su probabilidad.
#   no_seguro      -> la cámara duda (confianza < 0.70)
#   sin_clasificar -> llega solo el evento de peso (la cámara no vio nada)
CLASES = [
    ("plastico", 0.40),
    ("papel_carton", 0.30),
    ("otros", 0.22),
    ("no_seguro", 0.05),
    ("sin_clasificar", 0.03),
]
PCT_POR_KG = 14.0  # cuánto sube el volumen por kg depositado
VOLUMEN_VACIADO = 95.0
ESPERA_VISION_A_PESO_S = 2.5  # el peso se publica cuando lleva >= 2 s estable
ESPERA_PESO_A_VACIO_S = 1.5  # la cámara vuelve a ver "vacio" tras el depósito


@dataclass
class Mensaje:
    topico: str
    nodo: str  # "sensores" o "vision": decide con qué cliente MQTT se publica
    datos: dict = field(default_factory=dict)
    texto: str = None  # payload de texto plano (solo estado)
    espera_s: float = 0.0
    retain: bool = False
    qos: int = 0

    def serializar(self, uptime_ms):
        """Payload final; `uptime_ms` se fija al momento de publicar."""
        if self.texto is not None:
            return self.texto
        datos = dict(self.datos)
        if "uptime_ms" in datos:
            datos["uptime_ms"] = int(uptime_ms)
        return json.dumps(datos, separators=(",", ":"))


class Simulador:
    def __init__(self, tacho_id="tacho-sim-01", semilla=None, manual=False,
                 p_vision_sin_peso=0.06, volumen_inicial=None):
        self.tacho_id = tacho_id
        self.manual = manual  # Plan B: clase elegida con botones -> fuente "manual", sin confianza
        self.p_vision_sin_peso = p_vision_sin_peso
        self.rng = random.Random(semilla)
        self.nonce_v = f"{self.rng.getrandbits(16):04x}"
        self.nonce_p = f"{self.rng.getrandbits(16):04x}"
        self.contador_v = 0
        self.contador_p = 0
        self.volumen = float(volumen_inicial) if volumen_inicial is not None else self.rng.uniform(10, 45)
        self.peso = 0.0
        self.depositos = 0

    # --- identificadores y tópicos ---------------------------------------------------
    def _id_vision(self):
        self.contador_v += 1
        return f"v-{self.nonce_v}-{self.contador_v:06d}"

    def _id_peso(self):
        self.contador_p += 1
        return f"p-{self.nonce_p}-{self.contador_p:06d}"

    def topico(self, *partes):
        return "/".join(("ecotacho", self.tacho_id) + partes)

    # --- mensajes ---------------------------------------------------------------------
    def estado(self, valor):
        """Estado de ambos nodos ('online' / 'offline'), retenido."""
        return [
            Mensaje(self.topico("estado", nodo), nodo, texto=valor, retain=True, qos=1)
            for nodo in ("sensores", "vision")
        ]

    def telemetria(self):
        self.volumen = min(100.0, max(0.0, self.volumen + self.rng.uniform(-0.2, 0.2)))
        return Mensaje(
            self.topico("telemetria"), "sensores",
            {"volumen_pct": round(self.volumen, 1), "peso_total_kg": round(self.peso, 2), "uptime_ms": 0},
        )

    def _evento_vision(self, clase, espera_s=0.0):
        no_seguro = clase == "no_seguro"
        if self.manual:
            confianza, fuente = None, "manual"
        else:
            confianza = round(self.rng.uniform(0.40, 0.69) if no_seguro else self.rng.uniform(0.72, 0.99), 2)
            fuente = "ia"
        return Mensaje(
            self.topico("vision", "evento"), "vision",
            {"event_id": self._id_vision(), "clase": clase, "confianza": confianza, "fuente": fuente, "uptime_ms": 0},
            espera_s=espera_s,
        )

    def _evento_peso(self, delta, espera_s=0.0):
        return Mensaje(
            self.topico("peso", "evento"), "sensores",
            {"event_id": self._id_peso(), "delta_kg": round(delta, 2), "peso_total_kg": round(self.peso, 2), "uptime_ms": 0},
            espera_s=espera_s,
        )

    def deposito(self):
        """Secuencia de un depósito: visión -> (2.5 s) -> peso -> (1.5 s) -> visión 'vacio'."""
        r = self.rng.random()
        clase = "otros"
        for nombre, p in CLASES:
            if r < p:
                clase = nombre
                break
            r -= p
        delta = round(self.rng.uniform(0.05, 0.60), 2)
        self.depositos += 1

        if clase == "sin_clasificar":  # solo peso: el backend lo guarda como sin_clasificar
            self.peso += delta
            self.volumen = min(100.0, self.volumen + delta * PCT_POR_KG)
            return [self._evento_peso(delta)]

        mensajes = [self._evento_vision(clase)]
        if self.rng.random() < self.p_vision_sin_peso:
            # La cámara vio algo pero no cayó nada: no hay evento de peso (queda "sin_peso" en el backend).
            mensajes.append(self._evento_vision("vacio", espera_s=ESPERA_VISION_A_PESO_S + ESPERA_PESO_A_VACIO_S))
            return mensajes
        self.peso += delta
        self.volumen = min(100.0, self.volumen + delta * PCT_POR_KG)
        mensajes.append(self._evento_peso(delta, espera_s=ESPERA_VISION_A_PESO_S))
        mensajes.append(self._evento_vision("vacio", espera_s=ESPERA_PESO_A_VACIO_S))
        return mensajes

    def necesita_vaciado(self):
        return self.volumen >= VOLUMEN_VACIADO

    def vaciado(self):
        """El personal retira la bolsa: delta negativo y vuelta a un tacho casi vacío."""
        retirado = self.peso
        self.peso = 0.0
        self.volumen = self.rng.uniform(3, 8)
        return self._evento_peso(-retirado)
