// Estado del tablero: un reductor puro que combina la carga inicial (REST) y los eventos en vivo (WebSocket).
import { CLASES, actualizarAlerta, aMs, limitarPct, numeroONull, redondear, resumenDe } from "./formato.mjs";

export const MAX_TENDENCIA = 120; // ~10 min de telemetría a 5 s por lectura
export const MAX_DEPOSITOS = 500;
const NODOS = ["sensores", "vision"];

const nodoVacio = () => ({ estado: "desconocido", last_seen: null });

export function estadoInicial() {
  return {
    cargado: false,
    volumen_pct: null,
    peso_total_kg: null,
    alerta_llenado: false,
    actualizado_en: null, // ISO que informa el servidor
    llegada_telemetria_ms: null, // reloj local, para detectar telemetría obsoleta
    nodos: { sensores: nodoVacio(), vision: nodoVacio() },
    depositos: [], // más reciente primero
    resumen: null,
    tendencia: [], // [{ t, v }]
    salud: null,
    conexion: "conectando", // conectando | conectado | reconectando | simulacion
    errorRest: null,
    alertaEvento: null,
  };
}

export function normalizarNodo(n) {
  return {
    estado: n && (n.estado === "online" || n.estado === "offline") ? n.estado : "desconocido",
    last_seen: n && typeof n.last_seen === "string" ? n.last_seen : null,
  };
}

export function normalizarDeposito(d, ahoraMs = 0) {
  if (!d || typeof d !== "object") return null;
  const kg = numeroONull(d.delta_kg);
  if (kg === null) return null;
  return {
    clase: typeof d.clase === "string" ? d.clase : "sin_clasificar",
    delta_kg: kg,
    peso_total_kg: numeroONull(d.peso_total_kg),
    fuente: typeof d.fuente === "string" ? d.fuente : null,
    received_at: typeof d.received_at === "string" ? d.received_at : new Date(ahoraMs).toISOString(),
  };
}

export function normalizarResumen(r) {
  if (!r || typeof r !== "object") return null;
  const por_clase = Object.fromEntries(CLASES.map((c) => [c, 0]));
  for (const [clase, kg] of Object.entries(r.por_clase || {})) {
    const n = numeroONull(kg);
    if (n !== null) por_clase[clase] = n;
  }
  return {
    periodo: typeof r.periodo === "string" ? r.periodo : "dia",
    depositos: Number.isInteger(r.depositos) ? r.depositos : 0,
    total_kg: numeroONull(r.total_kg) ?? 0,
    por_clase,
  };
}

export function sumarAResumen(resumen, dep) {
  if (!resumen) return resumen;
  return {
    ...resumen,
    depositos: resumen.depositos + 1,
    total_kg: redondear(resumen.total_kg + dep.delta_kg),
    por_clase: { ...resumen.por_clase, [dep.clase]: redondear((resumen.por_clase[dep.clase] ?? 0) + dep.delta_kg) },
  };
}

function aplicarMensaje(estado, m, ahoraMs) {
  if (!m || typeof m !== "object" || typeof m.tipo !== "string" || !m.data || typeof m.data !== "object") {
    return estado;
  }
  const d = m.data;
  switch (m.tipo) {
    case "telemetria": {
      const volumen = limitarPct(d.volumen_pct);
      const peso = numeroONull(d.peso_total_kg);
      if (volumen === null && peso === null) return estado;
      const alerta =
        typeof d.alerta_llenado === "boolean"
          ? d.alerta_llenado
          : volumen === null
            ? estado.alerta_llenado
            : actualizarAlerta(estado.alerta_llenado, volumen);
      return {
        ...estado,
        cargado: true,
        volumen_pct: volumen ?? estado.volumen_pct,
        peso_total_kg: peso ?? estado.peso_total_kg,
        alerta_llenado: alerta,
        actualizado_en: typeof d.received_at === "string" ? d.received_at : estado.actualizado_en,
        llegada_telemetria_ms: ahoraMs,
        tendencia:
          volumen === null ? estado.tendencia : [...estado.tendencia, { t: ahoraMs, v: volumen }].slice(-MAX_TENDENCIA),
      };
    }
    case "deposito": {
      const dep = normalizarDeposito(d, ahoraMs);
      if (!dep) return estado;
      return {
        ...estado,
        depositos: [dep, ...estado.depositos].slice(0, MAX_DEPOSITOS),
        resumen: sumarAResumen(estado.resumen, dep),
      };
    }
    case "estado_nodo": {
      if (!NODOS.includes(d.nodo)) return estado;
      return { ...estado, nodos: { ...estado.nodos, [d.nodo]: normalizarNodo(d) } };
    }
    case "alerta_llenado": {
      if (typeof d.activa !== "boolean") return estado;
      return {
        ...estado,
        alerta_llenado: d.activa,
        alertaEvento: {
          activa: d.activa,
          volumen_pct: numeroONull(d.volumen_pct),
          received_at: typeof d.received_at === "string" ? d.received_at : null,
        },
      };
    }
    default:
      return estado;
  }
}

export function reducir(estado, accion) {
  switch (accion.tipo) {
    case "REST_ESTADO": {
      const d = accion.datos || {};
      // Si ya llegó telemetría en vivo, es más reciente que esta carga: solo se completan los nodos sin dato.
      const nodos = { ...estado.nodos };
      for (const id of NODOS) {
        if (estado.nodos[id].estado === "desconocido") nodos[id] = normalizarNodo(d.nodos && d.nodos[id]);
      }
      const base = { ...estado, cargado: true, nodos };
      if (estado.llegada_telemetria_ms !== null) return base;
      const volumen = limitarPct(d.volumen_pct);
      return {
        ...base,
        volumen_pct: volumen,
        peso_total_kg: numeroONull(d.peso_total_kg),
        alerta_llenado: Boolean(d.alerta_llenado),
        actualizado_en: typeof d.actualizado_en === "string" ? d.actualizado_en : null,
        tendencia:
          volumen === null || estado.tendencia.length > 0
            ? estado.tendencia
            : [{ t: aMs(d.actualizado_en) ?? accion.ahoraMs ?? 0, v: volumen }],
      };
    }
    case "SIN_DATOS":
      return { ...estado, cargado: true };
    case "REST_DEPOSITOS": {
      const items = Array.isArray(accion.datos && accion.datos.items) ? accion.datos.items : [];
      return {
        ...estado,
        depositos: items.map((i) => normalizarDeposito(i, accion.ahoraMs)).filter(Boolean).slice(0, MAX_DEPOSITOS),
      };
    }
    case "REST_RESUMEN": {
      const resumen = normalizarResumen(accion.datos);
      return resumen ? { ...estado, resumen } : estado;
    }
    case "RESUMEN_LOCAL":
      return { ...estado, resumen: resumenDe(estado.depositos, accion.periodo, accion.ahoraMs) };
    case "REST_SALUD": {
      const s = accion.datos;
      return {
        ...estado,
        salud:
          s && typeof s === "object" ? { status: String(s.status), mongo: String(s.mongo), mqtt: String(s.mqtt) } : null,
      };
    }
    case "REST_ERROR":
      return { ...estado, errorRest: accion.mensaje || "error desconocido" };
    case "REST_OK":
      return estado.errorRest === null ? estado : { ...estado, errorRest: null };
    case "CONEXION":
      return { ...estado, conexion: accion.valor };
    case "WS_MENSAJE":
      return aplicarMensaje(estado, accion.mensaje, accion.ahoraMs);
    default:
      return estado;
  }
}
