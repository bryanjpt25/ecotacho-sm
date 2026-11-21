// Aviso permanente cuando los datos NO provienen del tacho real (las bases exigen declararlo).
export default function BannerSimulacion({ config }) {
  let texto = null;
  if (config.modo === "sim") {
    texto = "SIMULACIÓN · datos de ejemplo generados en este navegador; no provienen del tacho.";
  } else if (config.tachoId.startsWith("tacho-sim")) {
    texto = "DATOS SIMULADOS · el simulador de nodos está publicando en este tacho; no son lecturas reales.";
  }
  if (texto === null) return null;
  return (
    <div className="banner-simulacion" role="status">
      {texto}
    </div>
  );
}
