"""Simulador de nodos EcoTacho SM: publica por MQTT eventos conformes a docs/contratos.md.

Los mensajes salen con tacho_id "tacho-sim-01" por defecto, así que NUNCA se mezclan con los del tacho real
y el dashboard muestra el aviso "DATOS SIMULADOS". Sirve para probar el backend y el dashboard sin hardware.

  docker compose --profile sim up simulador
  python tools/simulador/simulador.py --broker localhost --velocidad 4
"""
import argparse
import heapq
import itertools
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from generador import Simulador  # noqa: E402


def leer_argumentos(argv=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--broker", default="localhost", help="host del broker MQTT (en Docker: mosquitto)")
    p.add_argument("--puerto", type=int, default=1883)
    p.add_argument("--user", default=os.getenv("MQTT_USER", ""), help="usuario MQTT (por defecto MQTT_USER del entorno)")
    p.add_argument("--password", default=os.getenv("MQTT_PASSWORD", ""), help="contraseña MQTT (por defecto MQTT_PASSWORD)")
    p.add_argument("--tacho", default="tacho-sim-01", help="tacho_id; debe empezar con 'tacho-sim' para que se marque como simulado")
    p.add_argument("--intervalo-telemetria", type=float, default=5.0, help="segundos entre telemetrías")
    p.add_argument("--deposito-cada", type=float, default=12.0, help="segundos medios entre depósitos")
    p.add_argument("--velocidad", type=float, default=1.0, help="factor de aceleración del tiempo (4 = cuatro veces más rápido)")
    p.add_argument("--max-depositos", type=int, default=0, help="se detiene tras N depósitos (0 = sin límite)")
    p.add_argument("--manual", action="store_true", help="emula el Plan B: fuente 'manual' y sin confianza")
    p.add_argument("--semilla", type=int, default=None, help="semilla para reproducir la misma secuencia")
    return p.parse_args(argv)


def crear_cliente_paho(args, nodo):
    """Un cliente por nodo, como en el tacho real: cada uno con su propio LWT."""
    import paho.mqtt.client as mqtt

    cliente = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id=f"sim-{args.tacho}-{nodo}")
    if args.user:  # el broker del Compose exige usuario y contraseña (allow_anonymous false)
        cliente.username_pw_set(args.user, args.password)
    cliente.will_set(f"ecotacho/{args.tacho}/estado/{nodo}", "offline", qos=1, retain=True)
    cliente.connect(args.broker, args.puerto, 60)
    cliente.loop_start()
    return cliente


def ejecutar(args, fabrica_cliente, reloj=time.monotonic, dormir=time.sleep, parar=lambda: False, salida=print):
    """Bucle principal. `fabrica_cliente(nodo)` devuelve un objeto con publish(topico, payload, qos, retain)."""
    v = max(0.1, args.velocidad)
    gen = Simulador(args.tacho, args.semilla, args.manual)
    clientes = {nodo: fabrica_cliente(nodo) for nodo in ("sensores", "vision")}
    inicio = reloj()
    agenda = []
    orden = itertools.count()

    def publicar(m):
        uptime_ms = (reloj() - inicio) * 1000 * v
        clientes[m.nodo].publish(m.topico, m.serializar(uptime_ms), qos=m.qos, retain=m.retain)

    def programar(mensajes, desde):
        acumulado = 0.0
        for m in mensajes:
            acumulado += m.espera_s / v
            heapq.heappush(agenda, (desde + acumulado, next(orden), m))

    try:
        for m in gen.estado("online"):
            publicar(m)
        salida(f"[sim] {args.tacho}: nodos en línea; telemetría cada {args.intervalo_telemetria} s, "
               f"depósito cada ~{args.deposito_cada} s (velocidad x{v:g})")
        ahora = reloj()
        proxima_telemetria = ahora
        proximo_deposito = ahora + 3.0 / v
        hechos = 0
        while not parar():
            ahora = reloj()
            if ahora >= proxima_telemetria:
                programar([gen.telemetria()], ahora)
                proxima_telemetria = ahora + args.intervalo_telemetria / v
            if ahora >= proximo_deposito and not (args.max_depositos and hechos >= args.max_depositos):
                secuencia = gen.deposito()
                hechos += 1
                if gen.necesita_vaciado():
                    # el vaciado ocurre después de que termine la secuencia del depósito
                    duracion = sum(m.espera_s for m in secuencia) / v
                    programar([gen.vaciado()], ahora + duracion + 4.0 / v)
                programar(secuencia, ahora)
                proximo_deposito = ahora + gen.rng.uniform(0.6, 1.4) * args.deposito_cada / v
            while agenda and agenda[0][0] <= ahora:
                _, _, m = heapq.heappop(agenda)
                publicar(m)
            if args.max_depositos and hechos >= args.max_depositos and not agenda:
                break
            dormir(0.05)
    except KeyboardInterrupt:
        pass
    finally:
        # Una desconexión limpia no dispara el LWT: se publica el estado fuera de línea a mano.
        for m in gen.estado("offline"):
            try:
                publicar(m)
            except Exception:  # noqa: BLE001 - al cerrar no importa si el broker ya no responde
                pass
        for c in clientes.values():
            for cierre in ("loop_stop", "disconnect"):
                try:
                    getattr(c, cierre)()
                except Exception:  # noqa: BLE001
                    pass
        salida("[sim] detenido: nodos fuera de línea")


if __name__ == "__main__":
    argumentos = leer_argumentos()
    ejecutar(argumentos, lambda nodo: crear_cliente_paho(argumentos, nodo))
