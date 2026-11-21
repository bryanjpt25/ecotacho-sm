# Dashboard EcoTacho SM

Next.js 14 (App Router, JavaScript) sin librerías de gráficos: indicador, barras y tendencia son SVG propios.

## Qué muestra
- Nivel de llenado (indicador con umbrales de 70 % y 85 %) y banner «TACHO LLENO» cuando la alerta está activa.
- Peso total, kg por tipo de residuo (Hoy / 7 días), kg por día, tendencia del llenado, últimos depósitos con su origen (IA / Manual).
- Estado de los nodos (sensores y visión) y estado de la conexión en vivo.
- Hora de Lima en todo el tablero.

## Cómo se conecta
Carga inicial por REST (`/api/v1/...`) y eventos por WebSocket (`/ws/tacho`) con reconexión automática (1, 2, 4, 8 y
10 s). Si se cae la conexión o el backend, conserva los últimos datos y muestra un aviso amarillo; un error en un panel
no tumba el resto (error boundaries). Ver `docs/contratos.md`.

## Parámetros de la URL
| Parámetro | Ejemplo | Efecto |
|---|---|---|
| `modo=sim` | `/?modo=sim` | Datos de ejemplo generados en el navegador, sin backend, con el banner permanente **SIMULACIÓN** |
| `tacho` | `/?tacho=tacho-sim-01` | Muestra otro tacho; si empieza con `tacho-sim`, aparece el banner **DATOS SIMULADOS** |
| `api` | `/?api=http://192.168.1.10:8000` | Backend en otra dirección (por defecto: mismo host, puerto 8000) |
| `tema` | `/?tema=oscuro` | Fuerza el tema claro u oscuro (si no, se recuerda el último elegido) |

## Desarrollo
```
cd dashboard
npm install
npm test          # pruebas de la lógica (node --test, sin dependencias)
npm run dev       # http://localhost:3000
```
Con Docker: `docker compose up -d --build` (servicio `dashboard`, puerto 3000). Tras el primer `npm install` se genera
`package-lock.json`: súbelo al repositorio.

## Estructura
- `lib/`: lógica pura y probada (formato, reductor de estado, avisos, geometría de gráficos, simulación, API).
- `hooks/useTacho.js`: REST + WebSocket + reconexión + modo simulación.
- `components/`: paneles; `app/`: página, estilos y `error.js`.
