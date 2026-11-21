import { etiquetaClase, formatearKg, horaLima } from "../lib/formato.mjs";

const ORIGEN = { ia: "IA", manual: "Manual" };

export default function UltimosDepositos({ depositos }) {
  const filas = depositos.slice(0, 8);
  if (filas.length === 0) return <p className="nota">Aún no hay depósitos registrados.</p>;
  return (
    <div className="tabla-envoltorio">
      <table className="tabla">
        <thead>
          <tr>
            <th>Hora (Lima)</th>
            <th>Tipo</th>
            <th className="num">Peso</th>
            <th>Origen</th>
          </tr>
        </thead>
        <tbody>
          {filas.map((d, i) => (
            <tr key={`${d.received_at}-${i}`}>
              <td>{horaLima(d.received_at)}</td>
              <td>
                <span className={`insignia c-${d.clase}`}>{etiquetaClase(d.clase)}</span>
              </td>
              <td className="num">{formatearKg(d.delta_kg)} kg</td>
              <td>{ORIGEN[d.fuente] || "—"}</td>
            </tr>
          ))}
        </tbody>
      </table>
    </div>
  );
}
