import { horaLima } from "../lib/formato.mjs";

const TEXTO_CONEXION = {
  conectado: "En vivo",
  conectando: "Conectando…",
  reconectando: "Reconectando…",
  simulacion: "Simulación",
};

export default function Cabecera({ config, estado, ahoraMs, tema, onTema }) {
  return (
    <header className="cabecera">
      <div>
        <h1>EcoTacho SM</h1>
        <p className="subtitulo">Monitoreo en tiempo real · {config.tachoId}</p>
      </div>
      <div className="cabecera-derecha">
        <span className={`pastilla conexion-${estado.conexion}`}>
          <i className="punto-conexion" aria-hidden="true" />
          {TEXTO_CONEXION[estado.conexion] || "—"}
        </span>
        <span className="reloj" title="Hora de Lima">
          Lima {horaLima(ahoraMs)}
        </span>
        <button type="button" className="boton" onClick={onTema} aria-label="Cambiar entre tema claro y oscuro">
          Tema: {tema === "claro" ? "claro" : "oscuro"}
        </button>
      </div>
    </header>
  );
}
