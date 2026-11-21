#!/usr/bin/env python3
"""Simulador de los nodos de EcoTacho SM: publica por MQTT según docs/contratos.md.

Sirve para desarrollar y probar el backend y el dashboard sin hardware. Todo lo que publica es SIMULADO:
no lo presentes como medición real.

Ejemplos:
    python tools/simular_nodos.py                       # 5 depósitos, telemetría cada 5 s
    python tools/simular_nodos.py --depositos 10 --vol-por-deposito 12   # llega a la alerta de llenado (85 %)
    python tools/simular_nodos.py --manual --sin-vision --retiro         # Plan B, peso sin visión y un retiro

Las credenciales salen de --user/--password o de MQTT_USER/MQTT_PASSWORD (las mismas del .env).
"""
import argparse
import json
import os
import random
import secrets
import threading
import time

import paho.mqtt.client as mqtt

CLASES = ["plastico", "papel_carton", "otros"]


class EventIds:
    """event_id = prefijo + nonce hexadecimal de arranque + contador de 6 dígitos (contrato §2.1)."""

    def __init__(self, prefijo):
        self.prefijo, self.nonce, self.n = prefijo, secrets.token_hex(2), 0

    def siguiente(self):
        self.n += 1
        return f"{self.prefijo}-{self.nonce}-{self.n:06d}"


def conectar(args, nodo):
    topico_estado = f"ecotacho/{args.tacho}/estado/{nodo}"
    c = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id=f"sim-{nodo}-{secrets.token_hex(2)}")
    if args.user:
        c.username_pw_set(args.user, args.password)
    c.will_set(topico_estado, "offline", qos=0, retain=True)  # LWT: lo publica el broker si el nodo cae
    listo = threading.Event()

    def on_connect(client, userdata, flags, reason_code, properties):
        if reason_code.is_failure:
            print(f"[{nodo}] conexión rechazada: {reason_code} (revisa usuario y contraseña)")
            return
        client.publish(topico_estado, "online", qos=0, retain=True)
        listo.set()

    c.on_connect = on_connect
    c.connect(args.host, args.port, 60)
    c.loop_start()
    if not listo.wait(10):
        raise SystemExit(f"No se pudo conectar al broker {args.host}:{args.port} como {nodo}")
    return c, topico_estado


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--host", default=os.getenv("MQTT_BROKER", "localhost"))
    ap.add_argument("--port", type=int, default=int(os.getenv("MQTT_PORT", "1883")))
    ap.add_argument("--user", default=os.getenv("MQTT_USER", ""))
    ap.add_argument("--password", default=os.getenv("MQTT_PASSWORD", ""))
    ap.add_argument("--tacho", default="tacho-unmsm-01")
    ap.add_argument("--depositos", type=int, default=5)
    ap.add_argument("--telemetria", type=float, default=5.0, help="segundos entre telemetrías")
    ap.add_argument("--retraso-peso", type=float, default=2.0, help="segundos entre la visión y el peso (< 8 s)")
    ap.add_argument("--pausa", type=float, default=4.0, help="segundos entre depósitos")
    ap.add_argument("--vol-inicial", type=float, default=30.0)
    ap.add_argument("--vol-por-deposito", type=float, default=6.0)
    ap.add_argument("--manual", action="store_true", help="Plan B: clase elegida con botones (fuente manual)")
    ap.add_argument("--sin-vision", action="store_true", help="cada 3.er depósito llega solo el peso")
    ap.add_argument("--retiro", action="store_true", help="al final publica un retiro (peso negativo)")
    args = ap.parse_args()

    sensores, topico_sensores = conectar(args, "sensores")
    vision, topico_vision = conectar(args, "vision")
    ids_v, ids_p = EventIds("v"), EventIds("p")
    estado = {"vol": args.vol_inicial, "peso": 0.0, "sig_tele": 0.0}

    def pub(cliente, topico, datos):
        cliente.publish(topico, json.dumps(datos), qos=0)
        print(f"-> {topico} {json.dumps(datos)}")

    def telemetria():
        pub(sensores, f"ecotacho/{args.tacho}/telemetria",
            {"volumen_pct": round(min(estado["vol"], 100.0), 1), "peso_total_kg": round(estado["peso"], 3),
             "uptime_ms": int(time.monotonic() * 1000)})

    def esperar(segundos):
        fin = time.monotonic() + segundos
        while time.monotonic() < fin:
            if time.monotonic() >= estado["sig_tele"]:
                telemetria()
                estado["sig_tele"] = time.monotonic() + args.telemetria
            time.sleep(0.1)

    try:
        for i in range(1, args.depositos + 1):
            sin_vision = args.sin_vision and i % 3 == 0
            if not sin_vision:
                datos = {"event_id": ids_v.siguiente(), "clase": random.choice(CLASES),
                         "confianza": None if args.manual else round(random.uniform(0.72, 0.97), 2),
                         "fuente": "manual" if args.manual else "ia", "uptime_ms": int(time.monotonic() * 1000)}
                pub(vision, f"ecotacho/{args.tacho}/vision/evento", datos)
                esperar(args.retraso_peso)
            delta = round(random.uniform(0.05, 0.6), 2)
            estado["peso"] += delta
            estado["vol"] += args.vol_por_deposito
            pub(sensores, f"ecotacho/{args.tacho}/peso/evento",
                {"event_id": ids_p.siguiente(), "delta_kg": delta, "peso_total_kg": round(estado["peso"], 3),
                 "uptime_ms": int(time.monotonic() * 1000)})
            esperar(args.pausa)
        if args.retiro:
            delta = -round(estado["peso"], 3)
            estado["peso"], estado["vol"] = 0.0, 5.0
            pub(sensores, f"ecotacho/{args.tacho}/peso/evento",
                {"event_id": ids_p.siguiente(), "delta_kg": delta, "peso_total_kg": 0.0,
                 "uptime_ms": int(time.monotonic() * 1000)})
            esperar(args.telemetria)
    except KeyboardInterrupt:
        print("\nInterrumpido.")
    finally:
        # Los nodos simulados "se apagan": sin esto quedaría un "online" retenido que engaña al dashboard.
        sensores.publish(topico_sensores, "offline", qos=0, retain=True).wait_for_publish(2)
        vision.publish(topico_vision, "offline", qos=0, retain=True).wait_for_publish(2)
        for c in (sensores, vision):
            c.disconnect()
            c.loop_stop()


if __name__ == "__main__":
    main()
