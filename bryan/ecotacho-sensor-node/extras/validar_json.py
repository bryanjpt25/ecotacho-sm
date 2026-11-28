#!/usr/bin/env python3
"""Valida los mensajes que genera el firmware con los validadores REALES del backend (logica.py).

Uso (desde la carpeta del nodo):
    g++ -std=gnu++11 -I include extras/test_sensores.cpp -o /tmp/test_sensores
    /tmp/test_sensores --json | python extras/validar_json.py
"""
import json
import os
import sys

RAIZ = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..")
sys.path.insert(0, RAIZ)
import logica  # noqa: E402

VALIDADORES = {"peso": logica.validar_peso, "telemetria": logica.validar_telemetria, "vision": logica.validar_vision}


def main():
    ok = fallos = 0
    for linea in sys.stdin:
        linea = linea.strip()
        if not linea:
            continue
        tipo, _, texto = linea.partition(" ")
        try:
            datos = json.loads(texto)  # JSON estricto
            error = VALIDADORES[tipo](datos)
        except (ValueError, KeyError) as e:
            error = f"no es JSON válido o tipo desconocido: {e}"
        if error:
            fallos += 1
            print(f"RECHAZADO ({tipo}): {error}\n   {texto}")
        else:
            ok += 1
            print(f"aceptado  ({tipo}): {texto}")
    print(f"\n{ok} aceptados, {fallos} rechazados")
    return 1 if fallos or ok == 0 else 0


if __name__ == "__main__":
    sys.exit(main())
