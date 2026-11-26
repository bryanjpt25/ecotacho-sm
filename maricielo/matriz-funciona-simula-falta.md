# EcoTacho SM — Matriz «funciona / se simula / falta»

Responsable: **Milagros**. Versión: **v0 (25-nov-2026)**, borrador para el Gate 1 (vie 27). Versión final: 1-dic.

Regla: una fila pasa a **Funciona** solo si hay una prueba con evidencia (ver `docs/pruebas.md`).
«Implementado» quiere decir que el código existe y sus pruebas automáticas pasan, pero todavía no se probó con el hardware real.

Estado del repo al 25-nov: casi todo está en la rama `feat/bryan-foundation-backend`, **todavía sin fusionar a `main`**.
Pruebas automáticas: backend 51/51 ✔, dashboard 42/42 ✔.

| Módulo | Estado hoy | Qué lo demuestra / qué falta | Resp. |
|---|---|---|---|
| Broker Mosquitto con usuario/contraseña y LWT | 🟡 Implementado | `docker-compose.yml` y `docker/mosquitto/`. Falta T6 (corte de Wi-Fi real) | S |
| Backend: ingesta MQTT → MongoDB | 🟡 Implementado | `app.py` y `logica.py`, pruebas del flujo completo. Falta probarlo con los nodos reales (integración 1) | M |
| Correlación visión + peso (8 s), deduplicación | 🟡 Implementado | `tests/test_logica.py`. Falta T4 con 30 depósitos reales | M |
| REST `/api/v1/...` y WebSocket `/ws/tacho` | 🟡 Implementado | `docs/backend.md`. Falta medir T5 (< 2 s) | M |
| Dashboard en tiempo real | 🟡 Implementado | `dashboard/` (gauge, peso, kg por tipo, kg por día, tendencia, últimos depósitos, nodos). Probado con el simulador | Mi |
| Dashboard tolera caída del backend | 🟡 Implementado | Aviso amarillo, reconexión, últimos datos guardados. Falta T8 | Mi + M |
| Distinción IA / manual / simulado | 🟡 Implementado | Columna «Origen», banner «DATOS SIMULADOS» (`tacho-sim-*`) y modo `?modo=sim` con banner «SIMULACIÓN» | Mi |
| Simulador de nodos | ✅ Funciona (es una simulación declarada) | `tools/simulador/` publica según el contrato | S/B |
| Nodo de sensores (HX711 + HC-SR04) | 🟡 Firmware listo | `bryan/ecotacho-sensor-node/`. No publica hasta que se calibra. Falta calibrar en el chasis y hacer T1 y T2 | A |
| Clasificación TinyML en la ESP32-CAM | 🔵 **Se simula** | El firmware usa un **motor de inferencia simulado** (`siguienteCuadroSimulado()`). Falta el modelo de Edge Impulse y T3 | B |
| Pantalla LCD 16x2 en el nodo de visión | 🔴 Falta | Aún no hay código del LCD en `ecotacho-ai-node` | B |
| Plan B manual (botones) | 🔴 Falta | El JSON ya admite `fuente: "manual"`, pero falta el cableado y el código de los botones | B |
| Multitacho / red de tachos | 🔵 Se simula | Solo un tacho real; otros tachos solo con el simulador | — |
| Línea base e impacto (viajes, kg) | 🔴 Falta | Depende de la autorización del campus; no se publican cifras sin medirlas | Mi + A |
| Chasis final | 🔴 Falta | Previsto para el sáb 28 | A + B |

Leyenda: ✅ funciona con evidencia · 🟡 implementado, falta validar con hardware real · 🔵 se simula (y se dice en la demo) · 🔴 falta.

## Cómo decirlo en el pitch (borrador)
- **Funciona:** el flujo de datos completo (nodo → MQTT → backend → MongoDB → dashboard en vivo), con alertas de llenado y resiliencia a caídas. *(Decirlo solo si el Gate 1 sale bien.)*
- **Se simula:** *(si el modelo no llega a la meta)* la clasificación por IA, que entonces se reemplaza por el Plan B manual o el motor simulado, avisándolo. También los tachos adicionales, que vienen del simulador.
- **Falta:** el despliegue en campo y la medición de impacto, las comunicaciones de largo alcance y la carcasa definitiva.

## Pendientes para pasar a ✅ antes del 1-dic
1. Fusionar `feat/bryan-foundation-backend` a `main` mediante un PR revisado.
2. Integración 1 con los sensores reales (hoy, mié 25) y la visión (jue 26).
3. Hacer T1–T9 y llenar `docs/pruebas.md` con evidencias.
4. Actualizar esta matriz y la sección «Qué funciona, qué se simula y qué falta» de la ficha.
