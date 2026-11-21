import { UMBRAL_ALERTA_ALTA, UMBRAL_ALERTA_BAJA, formatearPct, nivelVolumen } from "../lib/formato.mjs";
import { puntoArco } from "../lib/graficos.mjs";

const ETIQUETA_NIVEL = {
  ok: "Normal",
  atencion: "Atención",
  alerta: "Lleno: recoger",
  sin_dato: "Sin datos",
};

export default function GaugeVolumen({ pct, alerta }) {
  const nivel = nivelVolumen(pct, alerta);
  const valor = pct === null ? 0 : pct;
  const marcas = [UMBRAL_ALERTA_BAJA, UMBRAL_ALERTA_ALTA].map((p) => ({
    p,
    desde: puntoArco(p, 66),
    hasta: puntoArco(p, 94),
  }));
  return (
    <div className="gauge">
      <svg viewBox="0 0 200 118" role="img" aria-label={`Nivel de llenado ${formatearPct(pct)}`}>
        <path d="M 20 100 A 80 80 0 0 1 180 100" pathLength="100" className="gauge-pista" />
        <path
          d="M 20 100 A 80 80 0 0 1 180 100"
          pathLength="100"
          className={`gauge-valor gauge-${nivel}`}
          strokeDasharray={`${valor} 100`}
        />
        {marcas.map((m) => (
          <line key={m.p} x1={m.desde.x} y1={m.desde.y} x2={m.hasta.x} y2={m.hasta.y} className="gauge-marca" />
        ))}
        <text x="100" y="94" textAnchor="middle" className={`gauge-texto gauge-t-${nivel}`}>
          {formatearPct(pct)}
        </text>
      </svg>
      <p className={`gauge-etiqueta nivel-${nivel}`}>{ETIQUETA_NIVEL[nivel]}</p>
      <p className="nota">
        Atención desde {UMBRAL_ALERTA_BAJA} % · Alerta desde {UMBRAL_ALERTA_ALTA} %
      </p>
    </div>
  );
}
