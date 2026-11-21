// Configuración y acceso a la API (contrato: docs/contratos.md).

export function limpiarBase(base) {
  return String(base).trim().replace(/\/+$/, "");
}

export function baseDesdeLocation(location) {
  return `${location.protocol}//${location.hostname}:8000`;
}

// Lee los parámetros de la URL: ?modo=sim  ?tacho=...  ?api=http://host:8000  ?tema=claro|oscuro
export function leerConfig(search, location, defaults = {}) {
  const p = new URLSearchParams(search || "");
  const candidata = p.get("api") || defaults.apiBase || "";
  const apiBase = /^https?:\/\//.test(candidata) ? limpiarBase(candidata) : baseDesdeLocation(location);
  const tema = p.get("tema");
  return {
    modo: p.get("modo") === "sim" ? "sim" : "vivo",
    tachoId: (p.get("tacho") || defaults.tachoId || "tacho-unmsm-01").trim(),
    apiBase,
    tema: tema === "oscuro" || tema === "claro" ? tema : null,
  };
}

export const urlEstado = (base, tacho) => `${base}/api/v1/tachos/${encodeURIComponent(tacho)}/estado`;
export const urlDepositos = (base, tacho, limite = 500) =>
  `${base}/api/v1/depositos?tacho_id=${encodeURIComponent(tacho)}&limite=${limite}`;
export const urlResumen = (base, tacho, periodo) =>
  `${base}/api/v1/resumen?periodo=${encodeURIComponent(periodo)}&tacho_id=${encodeURIComponent(tacho)}`;
export const urlSalud = (base) => `${base}/api/v1/salud`;
export const urlWs = (base, tacho) =>
  `${base.replace(/^http/, "ws")}/ws/tacho?tacho_id=${encodeURIComponent(tacho)}`;

// GET con tiempo límite. Los errores traen `status` (0 = sin conexión o sin respuesta) y mensaje en español.
export async function fetchJson(url, { fetchImpl = globalThis.fetch, timeoutMs = 5000 } = {}) {
  const controlador = new AbortController();
  const temporizador = setTimeout(() => controlador.abort(), timeoutMs);
  try {
    let respuesta;
    try {
      respuesta = await fetchImpl(url, { signal: controlador.signal, headers: { Accept: "application/json" } });
    } catch (e) {
      const error = new Error(
        e && e.name === "AbortError" ? "El backend no respondió a tiempo" : "No se pudo conectar con el backend"
      );
      error.status = 0;
      throw error;
    }
    let cuerpo = null;
    try {
      cuerpo = await respuesta.json();
    } catch {
      cuerpo = null;
    }
    if (!respuesta.ok) {
      const error = new Error((cuerpo && cuerpo.error && cuerpo.error.mensaje) || `Error HTTP ${respuesta.status}`);
      error.status = respuesta.status;
      error.codigo = (cuerpo && cuerpo.error && cuerpo.error.codigo) || null;
      throw error;
    }
    return cuerpo;
  } finally {
    clearTimeout(temporizador);
  }
}
