import { CLASES, etiquetaClase, formatearKg } from "../lib/formato.mjs";

export default function KgPorClase({ resumen }) {
  if (!resumen) {
    return (
      <p className="nota" aria-busy="true">
        Cargando resumen…
      </p>
    );
  }
  const porClase = resumen.por_clase || {};
  const maximo = Math.max(0, ...CLASES.map((c) => porClase[c] || 0));
  return (
    <div>
      <p className="resumen-total">
        <strong>{formatearKg(resumen.total_kg)} kg</strong> en {resumen.depositos}{" "}
        {resumen.depositos === 1 ? "depósito" : "depósitos"}
      </p>
      <ul className="barras">
        {CLASES.map((c) => {
          const kg = porClase[c] || 0;
          const ancho = maximo > 0 ? (kg / maximo) * 100 : 0;
          const parte = resumen.total_kg > 0 ? Math.round((kg / resumen.total_kg) * 100) : 0;
          return (
            <li key={c} className="barra-fila">
              <span className="barra-etiqueta">
                <i className={`punto c-${c}`} aria-hidden="true" />
                {etiquetaClase(c)}
              </span>
              <span className="barra-pista">
                <span className={`barra-relleno c-${c}`} style={{ width: `${ancho}%` }} />
              </span>
              <span className="barra-valor">
                {formatearKg(kg)} kg <small>({parte} %)</small>
              </span>
            </li>
          );
        })}
      </ul>
      {resumen.depositos === 0 && <p className="nota">Sin depósitos en el período.</p>}
    </div>
  );
}
