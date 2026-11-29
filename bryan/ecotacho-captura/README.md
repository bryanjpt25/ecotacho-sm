# EcoTacho SM · captura de fotos para el dataset (ESP32-CAM)

Sketch **solo de captura**: sirve una página web con vista en vivo, para tomar fotos etiquetadas y descargarlas al computador. Todavía no clasifica nada. Las fotos se suben a Edge Impulse para entrenar el modelo.

## 1. Preparar

1. Copia `include/secrets.example.h` como `include/secrets.h` y escribe tu red Wi-Fi (**2,4 GHz**). `secrets.h` está ignorado por git.
2. Conecta la ESP32-CAM por la base MB con un cable USB **de datos** (los cables solo de carga no funcionan).
3. Abre esta carpeta en VS Code con PlatformIO y ejecuta **Upload** (`pio run -t upload`). El entorno ya trae PSRAM activada.
4. Abre el monitor serial a 115200. Debe aparecer `[Listo] Abre http://192.168.x.x/ ...`.

**Si la subida falla** con `Failed to connect`: mantén presionado el botón **BOOT/IO0** de la base (si tu base lo tiene) mientras empieza la subida, y pulsa **RST** una vez. Si el monitor muestra `Brownout detector`, cambia de cable USB o de puerto: la cámara consume picos de corriente.

## 2. Abrir la página de captura

Desde un celular o computador en **la misma red**: `http://<ip que salió en el monitor>/` (o `http://ecotacho-cam.local/` si tu sistema soporta mDNS).

- Debe verse la imagen en vivo. Si no aparece, comprueba que el navegador pueda abrir `http://<ip>:81/stream`.
- **Enfoque:** el lente viene enfocado de fábrica al infinito. Gira el anillo del lente **muy despacio** hasta que un objeto a la distancia real dentro del tacho (unos 15–25 cm) se vea nítido. Cuando quede bien, fíjalo con una gota de pegamento.
- Si la imagen sale invertida por cómo montaste la cámara, usa *Espejo horizontal* o *Voltear vertical*.
- El botón **LED** enciende el LED blanco integrado (GPIO 4) para probar la iluminación. En el montaje final se usa el LED externo con MOSFET (`docs/02-hardware-pinout.md`); entonces cambia `PIN_LED` a 13 en `src/main.cpp`.

## 3. Ventana de presentación (diseño elegido)

La persona **pone el objeto frente a la cámara durante 1–2 s**, lee la clase en el LCD y luego lo suelta en el tacho. No hay zona de escaneo mecánica ni caída automática. La cámara siempre ve lo mismo: un fondo uniforme, vacío o con **un solo objeto**. Eso mantiene la clase `vacio` y permite que el backend empareje la clase con el peso que llega unos segundos después.

**Construcción (cartón, 30 minutos)**
- Caja o cajita de unos 25×25 cm de base y 25 cm de alto, **abierta por delante** (por ahí entra la mano con el objeto) y cerrada por arriba y los lados.
- ESP32-CAM fija en el techo, mirando recto hacia abajo, a **20–25 cm del fondo**. Mide la distancia y anótala: el chasis final debe repetirla.
- Fondo: cartulina **gris medio mate**, de un solo color y sin brillo. Evita blanco (reflejos y papel blanco sin contraste) y negro (plásticos oscuros que desaparecen).
- LED al lado de la cámara con un trozo de papel blanco o cinta encima para **difundir** la luz. Sin eso aparece un reflejo duro sobre los envases brillantes.
- Dibuja en el fondo un recuadro de unos **15×15 cm centrado** bajo la cámara: ahí se pone el objeto. Al entrenar, la imagen se recorta al centro.
- Comprueba en la vista en vivo que una botella de 500 ml acostada se vea **entera** dentro del recuadro. Si no cabe, sube la cámara unos centímetros.
- La cajita no debe apoyarse sobre la celda de carga del tacho, o su peso entra en la medición.

## 3 bis. Cómo capturar el dataset

**Haz las fotos con la cámara fija en esta cabina (o en el chasis final si ya está), con el LED encendido.** El modelo debe ver el mismo fondo, distancia y luz que el día de la demo.

| Clase | Qué fotografiar | Meta mínima |
|---|---|---|
| `vacio` | Fondo vacío; **mano vacía entrando y saliendo**; mano con la palma abierta; sombra de la mano. Es clave: si la mano sola se clasifica como residuo, habrá falsos eventos | 150 |
| `plastico` | Botellas, envases, tapas, bolsas (limpios y usados, de colores distintos) | 120 |
| `papel_carton` | Hojas, cartón, cajas, servilletas, bolas de papel | 120 |
| `otros` | Metal, vidrio, tecnopor, envoltorios mixtos, residuos que no son de las otras clases | 120 |
| `organico` | Solo si alcanza el tiempo (Nivel 3 del plan) | 120 |

Consejos para que el modelo funcione:
- **Un objeto por foto**, dentro del recuadro. Que el objeto aparezca **sostenido por una mano** en parte de las fotos (así será el uso real), y suelto sobre el fondo en las demás.
- **Varía todo:** posición dentro del recuadro, giro, objetos distintos, limpios y sucios, arrugados y enteros. Cien fotos del mismo objeto casi no enseñan nada.
- Usa la **Ráfaga** (por ejemplo 10 fotos cada 1,5 s) y cambia o gira el objeto entre cada foto.
- Haz sesiones a **distintas horas** (mañana y noche) para que el modelo tolere cambios de luz que entra por la abertura.
- No mezcles clases en la misma foto.
- Fotografía **objetos reales de lo que se tira en el campus**.
- Guarda unas 20–30 fotos por clase **aparte** (no las subas a entrenamiento): sirven para medir la precisión real al final.

Cada foto se descarga como `clase.0001.jpg`. Si el navegador pregunta por permitir descargas múltiples, acepta. Si abre un diálogo de "dónde guardar" en cada foto, desactiva esa opción en los ajustes del navegador.

## 4. Subir a Edge Impulse

1. Crea un proyecto en Edge Impulse (plan gratuito) y entra a **Data acquisition → Upload data**.
2. Selecciona todas las fotos. En *Label* elige **Infer from filename** (usa lo que va antes del primer punto: `plastico`, `vacio`...).
3. En *Upload into category* elige **Automatically split between training and testing** (80/20).
4. Más adelante, en el diseño del *impulse*, usa imágenes de 96×96 y una red de transferencia pequeña. El tamaño y los detalles los vemos cuando tengas las fotos.

## 5. Notas y límites

- Este proyecto **no se compiló contra el SDK real**: se revisó la sintaxis con versiones simuladas de las librerías y se probó la página web con una cámara simulada. Si la compilación falla, copia el error tal cual y lo corrijo.
- Resolución: QVGA 320×240 por defecto (rápido por Wi-Fi). VGA 640×480 está disponible, pero las fotos pesan más.
- La vista en vivo (puerto 81) y la captura (puerto 80) usan servidores separados para que no se bloqueen entre sí.
- Los contadores de fotos se guardan en el navegador. Si cambias de navegador o de equipo, vuelven a 1: no pasa nada, Edge Impulse no depende del número.
- Las fotos **no deben subirse a GitHub** (`data/raw/*` ya está ignorado). Guárdalas en una carpeta aparte.
