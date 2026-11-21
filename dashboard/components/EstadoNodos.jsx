import { segundosDesde, textoEstadoReportado } from "../lib/formato.mjs";

const NODOS = [
  { id: "sensores", nombre: "Sensores", detalle: "Peso y volumen (ESP32)" },
  { id: "vision", nombre: "Visión", detalle: "Cámara y clasificación (ESP32-CAM)" },
];
const TEXTO = { online: "En línea", offline: "Fuera de línea", desconocido: "Sin reporte" };

export default function EstadoNodos({ nodos, ahoraMs }) {
  return (
    <ul className="nodos">
      {NODOS.map((n) => {
        const datos = nodos[n.id] || { estado: "desconocido", last_seen: null };
        const segundos = datos.last_seen ? segundosDesde(datos.last_seen, ahoraMs) : null;
        return (
          <li key={n.id} className="nodo">
            <span className={`estado-punto estado-${datos.estado}`} aria-hidden="true" />
            <div>
              <p className="nodo-nombre">
                {n.nombre}{" "}
                <span className={`estado-texto estado-${datos.estado}`}>{TEXTO[datos.estado] || TEXTO.desconocido}</span>
              </p>
              <p className="nota" title="Hora del último aviso de estado (en línea / fuera de línea) del nodo. Los datos de peso y volumen llegan aparte, por la telemetría.">
                {n.detalle} · {textoEstadoReportado(segundos)}
              </p>
            </div>
          </li>
        );
      })}
    </ul>
  );
}
