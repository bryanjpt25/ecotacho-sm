import { formatearPct } from "../lib/formato.mjs";

export default function BannerLlenado({ estado }) {
  if (!estado.alerta_llenado) return null;
  return (
    <div className="banner-llenado" role="alert">
      <strong>TACHO LLENO</strong> · programar el recojo ({formatearPct(estado.volumen_pct)} de llenado)
    </div>
  );
}
