# Armado del prototipo EcoTacho SM

Guía paso a paso del chasis: qué tacho usar, dónde va cada componente, cómo se arma y cómo se comprueba. Todas las medidas son en **cm** y son un punto de partida: **ajústalas a lo que realmente consigas** (sobre todo el tacho), pero respeta las reglas marcadas con ⚠️.

Planos: `img/01-vista-frontal.png`, `img/02-planta.png`, `img/03-detalle-pesaje.png`.

![Vista frontal](img/01-vista-frontal.png)
![Planta](img/02-planta.png)

## 1. Idea general

Una **base fija** de 60×35 cm con tres cosas encima, sin tocarse entre sí:

| Zona | Qué es | Qué hace |
|------|--------|----------|
| Izquierda | **Torre** con la **caja de presentación** (cámara, LED, LCD) y la electrónica detrás | Ve el objeto y muestra la clase |
| Derecha | **Plataforma pesada** (sobre la celda de carga) con el **tacho** encima | Pesa lo que cae |
| Sobre el tacho | **Brazo** con el HC-SR04 mirando hacia abajo | Mide el nivel de llenado |

Flujo de uso: la persona acerca el objeto a la ventana de presentación → la cámara lo clasifica y el LCD lo muestra → la persona lo suelta en el tacho → la celda detecta el aumento de peso.

⚠️ **Regla de oro del pesaje:** solo la plataforma, el tacho y su contenido pueden estar sobre la celda. Cables, brazo, torre y caja de presentación **no** pueden tocar nada que se pese. Si algo roza, el peso deriva.

## 2. Tipo de tacho recomendado

| Característica | Recomendado | Por qué |
|----------------|-------------|---------|
| Material | Plástico rígido (polipropileno) | Liviano: no consume el rango de la celda de 10 kg |
| Capacidad | **10–15 L**, tipo papelera de oficina | Se ve como tacho real y es estable |
| Forma | Base cuadrada o redonda de **≈ 20–24 cm**, altura **≈ 28–32 cm**, boca abierta | Entra en la plataforma de 25×25 y deja el HC-SR04 a ≈ 39 cm del fondo |
| Tapa | **Sin tapa** (o tapa retirada) | El sensor y los objetos entran por arriba |
| Peso vacío | **< 1 kg** | Deja ≥ 9 kg útiles para residuos |
| Evitar | Tachos con pedal, bolsas con aro metálico, paredes muy inclinadas, base con patas | Pedal y patas generan apoyos fuera del centro |

Si tu tacho es de otra altura, cambia la altura del brazo para que el sensor quede **≈ 8–10 cm por encima del borde + la altura del tacho** y vuelve a calibrar con `v` (vacío) y `l` (lleno). El firmware no necesita recompilarse.

**Bolsa:** usa una bolsa pequeña, sin sobresalir por los costados (si cuelga y toca la base fija, pesa mal).

## 3. Materiales y herramientas

Consigue **antes** de empezar. Marca lo que ya tienes.

**Estructura**
- [ ] MDF o triplay 12 mm: base 60×35, plataforma 25×25, panel de torre 25×65, estante 25×25
- [ ] Listón de madera o MDF ≈ 2×2 cm: brazo en L (≈ 20 + 13 cm) y refuerzos
- [ ] Foamboard o cartón pluma 5 mm (o cartón grueso): paredes de la caja de presentación
- [ ] Cartulina **gris mate** (una sola tonalidad, sin brillo) para el piso de la ventana
- [ ] Cinta de enmascarar, cinta doble faz, silicona fría o pegamento
- [ ] Escuadras pequeñas o tarugos para unir torre y base

**Pesaje** ⚠️
- [ ] **2 espaciadores** (arandelas gruesas, tubo de PVC/aluminio, o tacos de madera) de **≈ 8 mm** de alto, uno por extremo de la celda
- [ ] **4 tornillos** del tamaño de la celda (rosca habitual M4 o M5: **mídelo**, ver §9) con tuercas y arandelas
- [ ] Opcional: 2 topes de goma (gomitas de silicona, patas de goma) de 2–3 mm menos que la separación

**Electrónica** (ya la tienes en gran parte)
- [ ] ESP32 de sensores + HX711 + celda de 10 kg + HC-SR04 + 3 pulsadores (Plan B)
- [ ] ESP32-CAM-MB + LED blanco + MOSFET + LCD 16×2 I2C
- [ ] Caja de proyecto o tapper para la electrónica (≈ 14×10 cm)
- [ ] Bridas, regleta de borne para GND, cables Dupont, fuente 5 V

**Herramientas:** cúter, regla/escuadra, lápiz, taladro o clavo caliente para foamboard, destornilladores, multímetro.

## 4. Posición de cada componente

Coordenadas sobre la base: **x** de izquierda a derecha, **y** desde el frente hacia atrás (ver planta). Origen: esquina frontal izquierda.

| # | Componente | Posición (x, y) | Altura sobre el piso | Orientación / notas |
|---|-----------|----------------|----------------------|--------------------|
| 1 | Base fija 60×35 | — | 0–1,2 | Pega 4 patas de goma debajo |
| 2 | Panel de la torre 25×65 | x 3–28, y 30–31,2 (trasero) | 1,2–66 | Vertical, atornillado con escuadras |
| 3 | Estante de la caja | x 3–28, y 5–30 | ≈ 35 | Forrado con cartulina gris mate |
| 4 | Caja de presentación | x 3–28, y 5–30 | 36–57 | Abierta al frente (≈ 25×15) |
| 5 | **ESP32-CAM** | Centro del techo de la caja (x ≈ 15, y ≈ 18) | ≈ 57 (techo) | Lente hacia abajo, a **20–25 cm** del piso gris |
| 6 | **LED blanco** | Techo, junto a la cámara | ≈ 57 | Hacia abajo; sin brillo directo en la lente (separado 2–3 cm) |
| 7 | **LCD 16×2** | Tira frontal sobre la abertura (≈ 6 cm) | 51–57 | Visible desde el frente |
| 8 | Recuadro gris 15×15 | Piso de la caja, centrado bajo la cámara | 35 | Marca dónde colocar el objeto |
| 9 | Caja de electrónica | Detrás del panel de la torre (x 8–22, y 31–35) | ≈ 59–64 | Cables entran por un agujero en el panel |
| 10 | **Plataforma pesada** 25×25 | x 33–58, y 5–30 | 4,1–5,3 | **Solo** apoyada en la celda |
| 11 | **Celda de carga** | Bajo la plataforma, centrada | 2–3,3 | Extremo fijo a la base, libre a la plataforma |
| 12 | **HX711** | En la base, cerca del extremo fijo de la celda | ≈ 2 | Cables de la celda cortos |
| 13 | **Tacho** | Centrado sobre la plataforma | 5,3–35 | Sin tocar nada más |
| 14 | **HC-SR04** | Extremo del brazo, y ≈ 17–19 | **≈ 45** | **Mirando recto hacia abajo**, ≈ 8–10 cm delante de la pared trasera del tacho |
| 15 | Pulsadores Plan B | Al frente de la base, entre la torre y la plataforma (≈ x 29–32), o en el borde frontal | ≈ 1–3 | Opcional; ver `docs/plan-b-botones.md` |

⚠️ **Holguras:** ≥ 5 cm entre la caja de presentación y la plataforma (si cae algo, no toca lo pesado); ≥ 5 mm de aire bajo el extremo libre de la celda.

## 5. Armado paso a paso

Tiempo estimado total: **≈ 6–8 h** (sin contar el secado de pegamento).

### Fase 1 — Base y torre (≈ 1 h)
1. Corta la base 60×35, el panel 25×65 y el estante 25×25. Lija los bordes.
2. Marca sobre la base: la huella de la torre (x 3–28, y 30–31,2) y la de la plataforma (x 33–58, y 5–30).
3. Atornilla el panel de la torre a la base con escuadras. Comprueba que esté **vertical** con una escuadra.
4. Fija el estante a **35 cm de altura** (atornillado a escuadras laterales o a listones). Forra su cara superior con cartulina **gris mate**; que no haya arrugas ni brillo.

### Fase 2 — Caja de presentación (≈ 1,5 h)
5. Con foamboard, arma las paredes laterales y el techo (25×25), de modo que la altura interior sea **≈ 21–22 cm** sobre el estante. Frente abierto salvo una tira de 6 cm arriba para el LCD.
6. Pinta o forra el **interior** de gris mate o blanco mate. Nada brillante: los reflejos arruinan el dataset.
7. Marca en el piso gris un recuadro de **15×15 cm** centrado bajo la cámara.
8. Abre en el techo una ventana para la lente (≈ 1,5 cm) y otra para el LED; abre una ventana en la tira frontal para el LCD.
9. Pasa los cables por un agujero en el panel de la torre hacia la caja de electrónica detrás.

### Fase 3 — Montaje de la cámara y el LED (≈ 45 min)
10. Fija la ESP32-CAM al techo con la lente hacia abajo (cinta doble faz + una gota de silicona; **no tapes** la antena PCB).
11. **Enfoca** la lente girándola despacio hasta que un objeto a 20–25 cm se vea nítido en la vista previa (proyecto `ecotacho-captura`). Fija con una gota de pegamento.
12. Fija el LED junto a la cámara, a 2–3 cm, apuntando al recuadro, **sin que ilumine directamente la lente**.
13. Haz una captura de prueba con el LED encendido: el recuadro debe verse uniforme y sin zonas quemadas.

### Fase 4 — Módulo de pesaje ⚠️ (≈ 1,5 h) · ver `img/03-detalle-pesaje.png`
14. Identifica en la celda la **flecha grabada**: indica el sentido de la carga (hacia abajo).
15. Coloca el **espaciador de 8 mm** en la base, en el sitio del extremo **fijo** de la celda. Atornilla ese extremo a la base con **2 tornillos** (tornillos cortos: **no deben sobresalir** hasta tocar la celda por abajo).
16. Coloca el segundo espaciador **encima del extremo libre** de la celda. Atornilla la **plataforma** a ese extremo con **2 tornillos** desde la plataforma hacia la celda.
17. Comprueba con una hoja de papel: debe pasar **libremente** (≥ 5 mm de aire) bajo el extremo libre y bajo los costados de la plataforma. La plataforma no debe tocar la base ni la torre.
18. Sujeta los cables de la celda a la base con una **bridita** junto al extremo fijo, con un poco de holgura para que no tiren de la celda.
19. Opcional: 2 **topes de goma** bajo la plataforma, a 2–3 mm de aire, para evitar que un golpe fuerte flexione la celda de más.
20. Coloca el HX711 junto al extremo fijo (cables de celda cortos). Mantén los cables **lejos de la antena Wi-Fi** y de los cables de potencia.

### Fase 5 — Brazo y sensor de nivel (≈ 1 h)
21. Arma el **brazo en L** con listones: un tramo horizontal desde la torre (≈ 20 cm) y un tramo perpendicular (≈ 13 cm) que llega sobre el centro del tacho.
22. Fija el brazo a la torre a **≈ 45 cm** de altura. Debe ser **rígido** (sin balanceo).
23. Fija el HC-SR04 al extremo del brazo, **mirando recto hacia abajo**, a **≈ 8–10 cm delante de la pared trasera** del tacho (así el haz cae en el interior y no sobre el borde).
24. Comprueba que el haz (≈ 15°) no roce las paredes del tacho cuando está vacío.

### Fase 6 — Electrónica (≈ 1,5 h)
25. Coloca la caja de electrónica detrás de la torre. Dentro: ESP32 de sensores, ESP32-CAM-MB (si no va en el techo), regleta de GND y fuente.
26. Cablea siguiendo `docs/02-hardware-pinout.md`: GND común en un punto; condensadores cerca de la ESP32-CAM; divisor 1 kΩ + 2 kΩ en el ECHO del HC-SR04.
27. Los cables al brazo y al LCD recorren **la torre**, no la plataforma. Que no cuelguen sobre lo pesado.
28. Pega los pulsadores del Plan B, si los vas a usar.

### Fase 7 — Tacho y calibración final (≈ 45 min)
29. Coloca el tacho vacío, **centrado** sobre la plataforma. Sin bolsa por ahora.
30. Conecta, enciende y ejecuta las pruebas de §6.
31. Calibra en este orden: `t` (tara) → `c <kg>` con la pesa conocida **en el centro del tacho** → `v` (nivel vacío) → `l` (nivel lleno) → `r` (mide ruido) → `u <kg>` (umbral de depósito).

## 6. Verificación (checklist)

| Prueba | Cómo | Debe dar |
|--------|------|----------|
| Nada roza | Empuja suavemente la plataforma con un dedo y suéltala | Rebota sin rozar; no toca la torre ni la base |
| Cero estable | Comando `p` con tacho vacío 1 min | Peso ≈ 0 ± 2 g; estado "estable" |
| Linealidad | 1 sol, 5 soles, pesa de 500 g, un tarro de leche | Cada medida coincide con la balanza (≈ ±1–2 %) |
| Posición | Misma pesa en el centro y en una esquina del tacho | Diferencia < 2 % (si no, revisa que nada roce) |
| Nivel vacío | `v` con tacho vacío | ≈ 39–40 cm; `volumen_pct` ≈ 0 |
| Nivel lleno | Llena de papel hasta 10 cm del sensor y `l` | `volumen_pct` ≈ 100 |
| Haz limpio | Mueve la mano al lado del tacho | No cambia el nivel (el haz no ve la mano) |
| Cámara | Objeto en el recuadro, captura con LED | Imagen nítida, sin brillos |
| Extremo a extremo | Deja caer 3 objetos | Eventos en el dashboard (origen Visión o Manual) |

## 7. Errores comunes

- **Tornillos largos** que tocan la celda por abajo o la plataforma por arriba → la celda no flexiona.
- **Plataforma que roza** el panel de la torre o el borde de la base → lecturas inestables.
- **Cables tirantes** hacia la celda o el HX711 → el peso deriva.
- **Brazo flexible** o sensor inclinado → el nivel oscila.
- **Piso brillante** o luz solar directa → la cámara falla; cubre con gris mate y usa el LED.
- **Bolsa colgando** sobre el borde que toca la base → peso falso.
- **Calibrar antes de montar todo** → hay que repetir: calibra siempre con el chasis final.

## 8. Cronograma sugerido

| Día | Tarea |
|-----|-------|
| Vie 27 / Sáb 28 | Comprar materiales (§3); fases 1–2 (base, torre, caja de presentación) |
| Sáb 28 / Dom 29 | Fases 3–5 (cámara, pesaje, brazo); captura del dataset **dentro** de la caja |
| Dom 29 | Fase 6–7 (electrónica, calibración), pruebas de §6 |
| Lun 30 | **Congelar código**; no mover la mecánica |
| Mar 1 dic | Ensayos; revisar tornillos y cables; llevar kit de repuestos |

## 9. Decisiones por confirmar

1. **Rosca de la celda** (M4 o M5): mira los agujeros (o mide con un tornillo de prueba) antes de comprar tornillos.
2. **Tacho real disponible** (alto, base, peso vacío): si cambia el alto, ajusta la altura del brazo y recalibra `v` y `l`.
3. **Materiales ya disponibles**: MDF, foamboard, listones. Si usas cartón, refuerza la base y la plataforma (la celda necesita una base rígida).
4. **Plan B de botones:** ¿se queda en el montaje final o se retira cuando el modelo funcione?
5. **Ubicación del evento:** ¿hay mesa y enchufe? ¿qué luz hay? (decide el uso de un fondo oscuro para la caja).

> Si algo de esta guía contradice lo que ya medimos (distancias, calibración), manda lo medido en el montaje final.
