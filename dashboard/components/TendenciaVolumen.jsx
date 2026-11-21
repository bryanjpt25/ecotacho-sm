import { UMBRAL_ALERTA_ALTA, UMBRAL_ALERTA_BAJA } from "../lib/formato.mjs";
import { puntosPolilinea, yDeValor } from "../lib/graficos.mjs";

const ANCHO = 600;
const ALTO = 170;
const MARGEN = 28;

export default function TendenciaVolumen({ serie }) {
  if (serie.length < 2) {
    return <p className="nota">Esperando telemetría para dibujar la tendencia…</p>;
  }
  const ultimo = serie[serie.length - 1];
  const yAlta = yDeValor(UMBRAL_ALERTA_ALTA, ALTO, MARGEN);
  const yBaja = yDeValor(UMBRAL_ALERTA_BAJA, ALTO, MARGEN);
  return (
    <svg viewBox={`0 0 ${ANCHO} ${ALTO}`} className="grafico" role="img" aria-label="Tendencia del nivel de llenado">
      <line x1={MARGEN} y1={yAlta} x2={ANCHO - MARGEN} y2={yAlta} className="linea-umbral alta" />
      <line x1={MARGEN} y1={yBaja} x2={ANCHO - MARGEN} y2={yBaja} className="linea-umbral baja" />
      <text x={ANCHO - MARGEN} y={yAlta - 4} textAnchor="end" className="grafico-texto">
        {UMBRAL_ALERTA_ALTA} %
      </text>
      <text x={ANCHO - MARGEN} y={yBaja - 4} textAnchor="end" className="grafico-texto">
        {UMBRAL_ALERTA_BAJA} %
      </text>
      <polyline points={puntosPolilinea(serie, ANCHO, ALTO, MARGEN)} className="linea-serie" fill="none" />
      <circle cx={ANCHO - MARGEN} cy={yDeValor(ultimo.v, ALTO, MARGEN)} r="5" className="punto-serie" />
    </svg>
  );
}
