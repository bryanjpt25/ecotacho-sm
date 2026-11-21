import { formatearKg } from "../lib/formato.mjs";
import { escalarBarras } from "../lib/graficos.mjs";

const ANCHO = 600;
const ALTO = 210;

export default function HistorialDiario({ dias }) {
  const total = dias.reduce((suma, d) => suma + d.kg, 0);
  if (total === 0) return <p className="nota">Sin depósitos en los últimos 7 días.</p>;
  const barras = escalarBarras(
    dias.map((d) => d.kg),
    { ancho: ANCHO, alto: ALTO, margen: 24, margenSup: 30, margenInf: 34 }
  );
  return (
    <svg viewBox={`0 0 ${ANCHO} ${ALTO}`} className="grafico" role="img" aria-label="Kilogramos depositados por día">
      {barras.map((b, i) => (
        <g key={dias[i].dia}>
          <rect
            x={b.x}
            y={b.y}
            width={b.w}
            height={b.h}
            rx="4"
            className={dias[i].esHoy ? "barra-dia hoy" : "barra-dia"}
          />
          <text x={b.x + b.w / 2} y={b.y - 6} textAnchor="middle" className="grafico-texto fuerte">
            {formatearKg(dias[i].kg)}
          </text>
          <text x={b.x + b.w / 2} y={ALTO - 10} textAnchor="middle" className="grafico-texto">
            {dias[i].etiqueta}
          </text>
        </g>
      ))}
    </svg>
  );
}
