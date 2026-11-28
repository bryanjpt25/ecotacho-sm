# Nodo de sensores (ESP32 · HX711 + HC-SR04)

Mide el **peso** (celda de carga + HX711) y el **nivel de llenado** (ultrasonido HC-SR04) y lo publica por MQTT según [`docs/contratos.md`](../../docs/contratos.md):

| Tópico | Cuándo |
|---|---|
| `ecotacho/{id}/peso/evento` | El peso lleva ≥ 2 s estable y cambió más que el umbral (positivo = depósito, negativo = retiro) |
| `ecotacho/{id}/telemetria` | Cada 5 s: `volumen_pct` y `peso_total_kg` |
| `ecotacho/{id}/estado/sensores` | `online` al conectar; `offline` (LWT, retenido) si el nodo cae |

> **El nodo no publica nada hasta calibrarlo** (balanza y nivel). Es intencional: sin calibrar no hay un peso ni un volumen que valga la pena enviar, y no se inventan datos. El monitor serial avisa qué falta.

## Conexiones (guía técnica, sección 4)

| ESP32 | Componente | Nota |
|---|---|---|
| GPIO 32 / GPIO 33 | HX711 DT / SCK | HX711 alimentado a **3.3 V** (así su salida es de 3.3 V) |
| GPIO 25 | HC-SR04 TRIG | |
| GPIO 26 | HC-SR04 ECHO | **Siempre por divisor**: 1 kΩ en serie + 2 kΩ a GND. El HC-SR04 saca 5 V y sin divisor se quema el pin |
| GPIO 27 | LED de estado | Fijo = conectado a MQTT; parpadeo = sin conexión |
| GPIO 18 / 19 / 21 | Pulsadores Plan B (opcionales) | Cada uno a GND: plástico / papel-cartón / otros. Ver [`docs/plan-b-botones.md`](../../docs/plan-b-botones.md) |
| 5 V / GND | HC-SR04 | GND común con el ESP32 y el HX711 |

Recomendaciones: HX711 lejos de la antena Wi-Fi, cables cortos, capacitor de desacople (10–100 µF), y la celda apoyada solo en su estructura (el roce con paredes falsea el peso). No uses los GPIO 6–11 ni los pines de arranque (0, 2, 12, 15) para señales críticas.

## Compilar y cargar

1. Copia `include/secrets.example.h` como `include/secrets.h` y completa Wi-Fi, IP de la laptop con el broker, y el usuario y contraseña MQTT de tu `.env`. `secrets.h` está en `.gitignore`.
2. Con PlatformIO: `pio run -t upload` y `pio device monitor` (115200).

## Primer arranque: qué debes ver en el monitor serial

1. El banner «Nodo de sensores (HX711 + HC-SR04)».
2. `[Balanza] Tara hecha: N cuentas` **solo si el HX711 está conectado y responde**. Sin el módulo (o con DT, SCK o la alimentación mal), verás `El HX711 no responde` y, después, `no entrega lecturas válidas`: el nodo descarta las lecturas imposibles (0, −1, saturación) en vez de usarlas como peso.
3. `[WiFi] Conectando...` y `[MQTT] Conectado como tacho01-sensores`. Algún `Falló la conexión (rc=-2)` al inicio es normal mientras la red termina de conectarse; si no se detiene, revisa la IP del broker, el firewall (puerto 1883) y que la red no aísle a los clientes.
4. `Sin telemetría: falta calibrar ...` hasta completar la calibración.

## Plan B: clasificación manual (opcional)

Con tres pulsadores (o los comandos `1`, `2`, `3` por el monitor serial) el nodo publica `vision/evento` con `fuente: "manual"` y `confianza: null`, para que el panel «kg por tipo» tenga datos mientras la cámara no clasifique. **Activo por defecto; sin pulsadores no hace nada.** Se desactiva con `ECO_PLAN_B_BOTONES 0`. Guía y pruebas: [`docs/plan-b-botones.md`](../../docs/plan-b-botones.md).

## Detección de ruido del HX711

Un HX711 sin conectar (DT flotante), con un cable suelto o con la celda sin conectar entrega valores que **no** son 0, -1 ni saturación pero saltan por miles o millones de cuentas. El nodo compara el pico a pico de las últimas ~20 lecturas (≈ 2 s) con `LIMITE_PICO_CUENTAS` (**5000, valor provisional, no medido con la celda real**):

- `p` muestra `responde y estable`, `INESTABLE` (con el pico a pico medido) o `SIN lecturas válidas`.
- `t` (tara) y `c` (escala) **se niegan** a guardar nada si el ruido supera el límite, y lo dicen.
- Si la balanza se vuelve inestable en funcionamiento, avisa por serial cada 10 s.
- Una balanza sana con la celda en reposo debe dar un pico a pico de decenas a pocos cientos de cuentas. Si `p` marca `INESTABLE` con todo bien conectado, mira el pico a pico impreso: si es, por ejemplo, 8000 de forma constante, sube `LIMITE_PICO_CUENTAS` en `include/sensores.h`.

*No se bloquea el detector de peso con este criterio:* un objeto pesado que cae sobre la balanza también produce un pico transitorio y no debe retrasar el evento.

## Calibración (una vez; se guarda en la memoria flash y sobrevive a los reinicios)

Abre el monitor serial y escribe una letra + Enter. `h` muestra la ayuda y `p` el estado.

1. **Tara.** Tacho vacío y nada sobre la celda: `t`.
2. **Escala.** Pon un peso conocido sobre la balanza (cuanto más cercano al uso real, mejor) y escribe `c 0.500` (los kg del patrón). Retíralo en los 30 s siguientes: durante ese tiempo el nodo no publica eventos de peso.
3. **Ruido y umbral.** Balanza vacía y quieta: `r` mide 10 s y sugiere un umbral. Compruébalo con un objeto liviano real que quieras detectar y fíjalo con `u 0.030` (el valor que decidas). *El 0.030 kg por defecto es un valor provisional, no una medición.*
4. **Nivel.** Con el sensor instalado en la tapa y el tacho vacío: `v`. Luego deja el obstáculo a la altura de «lleno» (o llena el tacho hasta ese nivel) y escribe `l`. Debe haber al menos 5 cm de diferencia y `d_lleno` no puede ser menor a 2 cm.
5. Comprueba con `p`: ambos deben decir «calibrado» y empezará la telemetría.
6. Anota en `docs/` el factor de escala, `d_vacio`, `d_lleno` y el umbral finales.

`x` borra la calibración guardada.

## Cómo decide

| Parámetro | Valor | Origen |
|---|---|---|
| Estabilidad del peso | ≥ 2 s | Contrato §2.2 |
| Umbral de depósito | **medido en calibración** (provisional 0.030 kg) | Guía técnica: «a medir, no a suponer» |
| Banda de estabilidad | umbral / 2 | Mía: una muestra fuera de la banda reinicia la espera (así no se publica en el golpe ni en el rebote) |
| Peso | ~10 muestras/s, media móvil de 5 | Guía técnica |
| Volumen | 2 muestras/s, mediana de 5 + media móvil de 3 | Guía técnica |
| Telemetría | cada 5 s; el peso enviado es el último valor estable | Contrato §2.3 |

`volumen_pct = (d_vacio − d) / (d_vacio − d_lleno) × 100`, limitado a 0–100. Si el HC-SR04 deja de dar lecturas válidas (10 seguidas, 5 s), no se publica telemetría y el dashboard avisará de datos obsoletos.

## Limitaciones conocidas

- **Arranca con el tacho vacío.** La tara se hace en cada arranque. Si el nodo se reinicia con residuos dentro, los cuenta como cero.
- **Deriva de la celda.** Una deriva lenta (por temperatura, por ejemplo) acaba cruzando el umbral y se publica como un depósito falso. Hay una prueba que lo documenta (`extras/test_sensores.cpp`). Se mitiga con la tara al arrancar.
- **QoS 0.** Sin Wi-Fi o sin conexión al broker, el evento se descarta (se avisa por serial); no se reenvía. El peso total sigue bien porque se calcula en el nodo.
- **Sin compensación de temperatura** en el HC-SR04: error del orden de ±2 % entre 10 y 30 °C. Bolsas blandas o inclinadas pueden dar ecos erráticos (la mediana ayuda).

## Pruebas sin la placa

```bash
cd bryan/ecotacho-sensor-node
g++ -std=gnu++11 -Wall -Wextra -I include extras/test_sensores.cpp -o /tmp/test_sensores && /tmp/test_sensores
/tmp/test_sensores --json | python extras/validar_json.py      # valida los mensajes con el validador REAL del backend
```

## Estado de verificación

- **Verificado en PC:** la lógica (`include/sensores.h`, 176 comprobaciones, incluyendo impacto con rebotes, retiro, vuelta del contador de `millis()`, deriva, lecturas reales de un HX711 sin conectar y el antirrebote de los pulsadores), que los mensajes los acepta el validador del backend (`logica.py`), y la sintaxis y los formatos de `printf` de `src/main.cpp` contra versiones simuladas de las librerías.
- **No verificado:** la compilación con PlatformIO para el ESP32, el uso real de las librerías `HX711`, `Preferences` y `PubSubClient`, y cualquier medición física. El umbral, el factor de escala y las distancias solo se conocen midiendo con el hardware.
