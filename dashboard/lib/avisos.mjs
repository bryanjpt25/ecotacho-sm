// Avisos discretos del tablero (conexión, backend degradado, telemetría obsoleta). Función pura.
import { aMs, haceTexto } from "./formato.mjs";

export const UMBRAL_TELEMETRIA_OBSOLETA_S = 20; // la telemetría llega cada 5 s

export function calcularAvisos(estado, ahoraMs, modo) {
  if (modo === "sim") return [];
  const avisos = [];
  const refMs = estado.llegada_telemetria_ms ?? aMs(estado.actualizado_en);
  const seg = refMs === null ? null : Math.max(0, (ahoraMs - refMs) / 1000);

  if (estado.conexion === "conectando" && !estado.cargado) {
    avisos.push({ id: "conectando", nivel: "info", texto: "Conectando con el backend…" });
  } else if (estado.conexion !== "conectado") {
    const ultimo = seg === null ? "" : ` (último dato ${haceTexto(seg)})`;
    avisos.push({
      id: "ws",
      nivel: "aviso",
      texto: `Conexión en vivo interrumpida. Reintentando… Se muestran los últimos datos${ultimo}.`,
    });
  }
  if (estado.errorRest) {
    avisos.push({ id: "rest", nivel: "aviso", texto: `No se pudo consultar el backend: ${estado.errorRest}.` });
  }
  if (estado.salud && estado.salud.status === "degradado") {
    const fallas = [];
    if (estado.salud.mongo !== "ok") fallas.push("MongoDB");
    if (estado.salud.mqtt !== "ok") fallas.push("MQTT");
    // `indices` (contrato v1.7): un índice de MongoDB no se pudo crear; el servicio sigue conectado.
    const texto = fallas.length
      ? `Backend degradado: sin conexión con ${fallas.join(" y ")}.`
      : estado.salud.indices === "error"
        ? "Backend degradado: falló la creación de índices en MongoDB (revisa el log del backend)."
        : "Backend degradado: un servicio no responde.";
    avisos.push({ id: "salud", nivel: "aviso", texto });
  }
  if (estado.conexion === "conectado" && seg !== null && seg > UMBRAL_TELEMETRIA_OBSOLETA_S) {
    avisos.push({
      id: "telemetria",
      nivel: "aviso",
      texto: `Sin telemetría reciente (${haceTexto(seg)}). Revisa el nodo de sensores.`,
    });
  }
  return avisos;
}
