// Utilidades puras de formato y agregación (sin dependencias; se prueban con `node --test`).

export const OFFSET_LIMA_MS = -5 * 60 * 60 * 1000; // Lima (UTC-5) no usa horario de verano
export const DIA_MS = 24 * 60 * 60 * 1000;
export const UMBRAL_ALERTA_ALTA = 85;
export const UMBRAL_ALERTA_BAJA = 70;

export const CLASES = ["plastico", "papel_carton", "otros", "no_seguro", "sin_clasificar"];

const ETIQUETAS = {
  plastico: "Plástico",
  papel_carton: "Papel / cartón",
  otros: "Otros",
  no_seguro: "No seguro",
  sin_clasificar: "Sin clasificar",
  vacio: "Vacío",
};
const DIAS = ["dom", "lun", "mar", "mié", "jue", "vie", "sáb"];

export function etiquetaClase(clase) {
  return ETIQUETAS[clase] ?? (clase ? String(clase) : "—");
}

export function numeroONull(v) {
  return typeof v === "number" && Number.isFinite(v) ? v : null;
}

export function limitarPct(v) {
  const n = numeroONull(v);
  return n === null ? null : Math.min(100, Math.max(0, n));
}

export function redondear(v, decimales = 3) {
  const f = 10 ** decimales;
  return Math.round(v * f) / f;
}

export function formatearKg(v) {
  const n = numeroONull(v);
  return n === null ? "—" : n.toFixed(2);
}

export function formatearPct(v) {
  const n = numeroONull(v);
  return n === null ? "—" : `${Math.round(n)} %`;
}

// Misma histéresis que el backend: se activa en >= alta y se limpia en <= baja.
export function actualizarAlerta(actual, volumenPct, alta = UMBRAL_ALERTA_ALTA, baja = UMBRAL_ALERTA_BAJA) {
  if (volumenPct >= alta) return true;
  if (volumenPct <= baja) return false;
  return actual;
}

export function nivelVolumen(pct, alerta) {
  if (alerta) return "alerta";
  if (pct === null || pct === undefined) return "sin_dato";
  return pct >= UMBRAL_ALERTA_BAJA ? "atencion" : "ok";
}

// --- Tiempo (hora de Lima) ---------------------------------------------------------
export function aMs(valor) {
  if (typeof valor === "number") return Number.isFinite(valor) ? valor : null;
  if (typeof valor === "string") {
    const t = Date.parse(valor);
    return Number.isNaN(t) ? null : t;
  }
  return null;
}

const dos = (n) => String(n).padStart(2, "0");

export function horaLima(valor) {
  const ms = aMs(valor);
  if (ms === null) return "—";
  const d = new Date(ms + OFFSET_LIMA_MS);
  return `${dos(d.getUTCHours())}:${dos(d.getUTCMinutes())}:${dos(d.getUTCSeconds())}`;
}

export function diaLima(valor) {
  const ms = aMs(valor);
  return ms === null ? null : new Date(ms + OFFSET_LIMA_MS).toISOString().slice(0, 10);
}

export function inicioDiaLimaMs(ms) {
  return Math.floor((ms + OFFSET_LIMA_MS) / DIA_MS) * DIA_MS - OFFSET_LIMA_MS;
}

export function etiquetaDia(ms) {
  const d = new Date(ms + OFFSET_LIMA_MS);
  return `${DIAS[d.getUTCDay()]} ${d.getUTCDate()}`;
}

export function segundosDesde(valor, ahoraMs) {
  const ms = aMs(valor);
  return ms === null ? null : Math.max(0, (ahoraMs - ms) / 1000);
}

export function haceTexto(segundos) {
  if (segundos === null || segundos === undefined) return "—";
  const s = Math.max(0, Math.floor(segundos));
  if (s < 5) return "ahora";
  if (s < 60) return `hace ${s} s`;
  if (s < 3600) return `hace ${Math.floor(s / 60)} min`;
  if (s < 86400) return `hace ${Math.floor(s / 3600)} h`;
  return `hace ${Math.floor(s / 86400)} d`;
}

// Texto bajo cada nodo. Cuenta solo los mensajes de ESTADO (online/offline), no la telemetría:
// un nodo encendido desde hace horas dice "estado reportado hace 3 h" aunque sus datos lleguen cada 5 s.
export function textoEstadoReportado(segundos) {
  if (segundos === null || segundos === undefined) return "sin estado reportado aún";
  return `estado reportado ${haceTexto(segundos)}`;
}

// --- Agregaciones --------------------------------------------------------------------
// kg por día de Lima durante los últimos `dias` días (el último es hoy), con ceros donde no hay datos.
export function agruparPorDia(depositos, ahoraMs, dias = 7) {
  const lista = [];
  for (let i = dias - 1; i >= 0; i -= 1) {
    const ms = ahoraMs - i * DIA_MS;
    lista.push({ dia: diaLima(ms), etiqueta: etiquetaDia(ms), kg: 0, n: 0, esHoy: i === 0 });
  }
  const indice = new Map(lista.map((d, i) => [d.dia, i]));
  for (const dep of depositos) {
    const dia = diaLima(dep.received_at);
    const kg = numeroONull(dep.delta_kg);
    const pos = indice.get(dia);
    if (pos === undefined || kg === null) continue;
    lista[pos].kg += kg;
    lista[pos].n += 1;
  }
  return lista.map((d) => ({ ...d, kg: redondear(d.kg) }));
}

// Mismo formato que GET /api/v1/resumen, calculado en el navegador (modo simulación).
export function resumenDe(depositos, periodo, ahoraMs) {
  const desdeMs = inicioDiaLimaMs(ahoraMs) - (periodo === "semana" ? 6 * DIA_MS : 0);
  const por_clase = Object.fromEntries(CLASES.map((c) => [c, 0]));
  let total = 0;
  let n = 0;
  for (const dep of depositos) {
    const ms = aMs(dep.received_at);
    const kg = numeroONull(dep.delta_kg);
    if (ms === null || kg === null || ms < desdeMs || ms > ahoraMs) continue;
    por_clase[dep.clase] = (por_clase[dep.clase] ?? 0) + kg;
    total += kg;
    n += 1;
  }
  for (const c of Object.keys(por_clase)) por_clase[c] = redondear(por_clase[c]);
  return { periodo, depositos: n, total_kg: redondear(total), por_clase };
}
