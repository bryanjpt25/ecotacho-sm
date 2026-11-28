# Plan B: clasificación manual con 3 pulsadores

**Para qué sirve.** Mientras la ESP32-CAM no clasifique, todos los depósitos salen como «Sin clasificar» y el panel «kg por tipo» no dice nada. Con tres pulsadores (o tres comandos por el monitor serial) una persona indica la clase y el depósito llega al dashboard con su tipo y el origen **Manual**.

**Qué no es.** No reemplaza a la visión por IA: es una *clasificación asistida*. En la demo se declara así (las bases piden decir qué funciona, qué se simula y qué falta).

## 1. Cómo funciona

- El nodo de sensores publica en `ecotacho/{id}/vision/evento` (el mismo tópico que usará la cámara) con `"fuente":"manual"` y `"confianza":null`, tal como define `docs/contratos.md` §2.1.
- El backend lo une con el siguiente evento de peso, igual que a un evento de la IA.
- **Orden importante:** el backend empareja una visión con un peso que llegue **después** y dentro de **8 s**. Pulsa **antes de soltar el objeto** (o a más tardar un par de segundos después). El evento de peso sale ~2 s después de que el objeto se asienta. Si pulsas mucho después, el depósito ya salió como «Sin clasificar».
- El peso mínimo que se detecta es el umbral de depósito (hoy 0,030 kg, provisional).

## 2. Cableado

| Pulsador | Pin del ESP32 | Clase |
|---|---|---|
| A | GPIO 18 | `plastico` |
| B | GPIO 19 | `papel_carton` |
| C | GPIO 21 | `otros` |

Cada pulsador une su pin a **GND**. No hace falta resistencia (se usa `INPUT_PULLUP`). Con pulsadores de 4 patas, conecta dos patas **diagonalmente opuestas** (las contiguas están unidas entre sí). No toca el HX711 (32, 33), el HC-SR04 (25, 26) ni el LED (27).

## 3. Primero commit, después copiar

Si hay cambios sin subir, guárdalos antes de copiar archivos nuevos encima:

```
git status
git add bryan/ecotacho-sensor-node
git commit -m "feat(sensores): deteccion de ruido del HX711"
```

`git status` debería listar solo `README.md`, `extras/test_sensores.cpp`, `include/sensores.h` y `src/main.cpp` del nodo de sensores. Si tu `main.cpp` ya contiene la palabra `PlanB`, **no lo sobrescribas**: otra versión del Plan B ya está instalada.

Después copia los archivos del zip respetando las rutas y compila (`pio run -t upload`).

## 4. Prueba A: sin pulsadores (solo el monitor serial)

1. Sube el firmware y abre el monitor. Al arrancar debe salir `[PlanB] Activo: pulsadores en GPIO 18 ...`. `h` debe listar `1 / 2 / 3`.
2. Escribe `1` y Enter. Debe salir: `[PlanB] Publicado ecotacho/tacho-unmsm-01/vision/evento -> {"event_id":"v-xxxx-000001","clase":"plastico","confianza":null,"fuente":"manual",...}`.
3. Prueba completa: escribe `1`, y **dentro de 8 s** pon un objeto de más de 30 g sobre la balanza. A los ~2–3 s sale el evento de peso. En el dashboard, «Últimos depósitos» debe mostrar **Plástico**, el peso y origen **Manual**, y «kg por tipo» debe sumar en Plástico.
4. Repite con `2` y `3` (Papel / cartón y Otros).

Si escribes `1` y no pones peso, la clase queda como «sin peso» tras 8 s. Es normal y no rompe nada.

## 5. Prueba B: con pulsadores

1. Pulsa A: debe salir la misma línea `[PlanB] Publicado ... plastico`. Un clic = un evento, aunque mantengas el botón.
2. Pulsa B y C: `papel_carton` y `otros`.
3. Pulsa dos a la vez: sale uno solo (el de menor número de pin).
4. Pulsa dos veces muy rápido: la segunda se ignora (bloqueo de 0,4 s).
5. Prueba completa con peso, como en la prueba A paso 3.

**Si no pasa nada al pulsar:** revisa que un lado del pulsador esté en GND y el otro en el pin correcto, que las patas no sean contiguas, y que el monitor muestre `[PlanB] Activo`. Con el multímetro, el pin debe leer 0 V al pulsar y 3,3 V al soltar.

## 6. Cómo desactivarlo

El Plan B viene **activo por defecto** y sin pulsadores conectados no hace nada. Para desactivarlo (por ejemplo cuando la ESP32-CAM ya clasifique y no quieras duplicados), usa una de estas:

- En `src/main.cpp`, cambia `#define ECO_PLAN_B_BOTONES 1` por `#define ECO_PLAN_B_BOTONES 0`.
- O en `platformio.ini` agrega `build_flags = -DECO_PLAN_B_BOTONES=0`.

Con el Plan B desactivado, `1`, `2` y `3` solo responden «Desactivado».

## 7. Limitaciones a declarar

- El tablero «Visión» seguirá en «Sin reporte»: ese estado lo reporta la ESP32-CAM, no el nodo de sensores.
- La clase depende de que la persona pulse bien y a tiempo.
- El evento se descarta si no hay conexión (QoS 0).

**Texto sugerido para la demo:** «La clasificación automática con la ESP32-CAM está en desarrollo; en esta demostración la clase la indica el usuario con un pulsador (clasificación asistida), y el resto de la cadena (peso, nivel, MQTT, backend y dashboard) funciona con datos reales».
