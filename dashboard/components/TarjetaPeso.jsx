import { formatearKg, haceTexto, segundosDesde } from "../lib/formato.mjs";

export default function TarjetaPeso({ estado, ahoraMs }) {
  const referencia = estado.llegada_telemetria_ms ?? estado.actualizado_en;
  const segundos = referencia === null ? null : segundosDesde(referencia, ahoraMs);
  const peso = estado.peso_total_kg;
  return (
    <div className="peso">
      <p className="peso-valor">
        {formatearKg(peso)}
        {peso !== null && <span className="unidad"> kg</span>}
      </p>
      <p className="nota">Peso total en el tacho · última lectura {haceTexto(segundos)}</p>
    </div>
  );
}
