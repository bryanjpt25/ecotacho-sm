// Generador de datos de ejemplo para el modo ?modo=sim (todo ocurre en el navegador; no toca el backend).
import { DIA_MS, actualizarAlerta, inicioDiaLimaMs, redondear } from "./formato.mjs";

// mulberry32: generador pseudoaleatorio determinista.
export function crearRng(semilla) {
  let a = semilla >>> 0;
  return function rng() {
    a = (a + 0x6d2b79f5) | 0;
    let t = Math.imul(a ^ (a >>> 15), 1 | a);
    t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
}

const PESOS_CLASE = [
  ["plastico", 0.4],
  ["papel_carton", 0.3],
  ["otros", 0.22],
  ["no_seguro", 0.05],
  ["sin_clasificar", 0.03],
];
const PCT_POR_KG = 14; // cuánto sube el volumen por kg depositado
const VOLUMEN_VACIADO = 96;

function elegirClase(rnd) {
  let r = rnd();
  for (const [clase, p] of PESOS_CLASE) {
    if (r < p) return clase;
    r -= p;
  }
  return "otros";
}

const iso = (ms) => new Date(ms).toISOString();

function generarHistorial(rnd, ahoraMs) {
  const items = [];
  const hoy = inicioDiaLimaMs(ahoraMs);
  for (let atras = 6; atras >= 0; atras -= 1) {
    const inicio = hoy - atras * DIA_MS;
    const cantidad = 5 + Math.floor(rnd() * 9);
    for (let i = 0; i < cantidad; i += 1) {
      const ms = inicio + (8 + rnd() * 12) * 3600 * 1000; // entre 08:00 y 20:00 hora de Lima
      if (ms > ahoraMs - 60 * 1000) continue;
      const delta = redondear(0.05 + rnd() * 0.55, 2);
      items.push({
        event_id_vision: null,
        event_id_peso: null,
        clase: elegirClase(rnd),
        delta_kg: delta,
        peso_total_kg: null,
        fuente: "ia",
        received_at: iso(ms),
      });
    }
  }
  return items.sort((a, b) => (a.received_at < b.received_at ? 1 : -1));
}

export function crearSimulador(semilla = 2026, ahoraMs = Date.now()) {
  const rnd = crearRng(semilla);
  const historial = generarHistorial(rnd, ahoraMs);
  let volumen = 38 + rnd() * 20;
  let peso = redondear(1.2 + rnd(), 2);
  let alerta = false;

  return {
    // Equivale a las respuestas de GET /estado y GET /depositos.
    estadoInicial() {
      return {
        estado: {
          tacho_id: "tacho-sim-01",
          volumen_pct: redondear(volumen, 1),
          peso_total_kg: peso,
          alerta_llenado: false,
          nodos: {
            sensores: { estado: "online", last_seen: iso(ahoraMs) },
            vision: { estado: "online", last_seen: iso(ahoraMs) },
          },
          actualizado_en: iso(ahoraMs),
        },
        depositos: historial,
      };
    },
    // Mensajes WebSocket de un ciclo (cada ~2 s): [deposito?], telemetria, [alerta_llenado?].
    siguiente(ahora) {
      const mensajes = [];
      const recibido = iso(ahora);
      if (rnd() < 0.3) {
        const clase = elegirClase(rnd);
        const delta = redondear(0.05 + rnd() * 0.55, 2);
        volumen += delta * PCT_POR_KG;
        peso = redondear(peso + delta, 2);
        mensajes.push({
          tipo: "deposito",
          data: {
            clase,
            delta_kg: delta,
            peso_total_kg: peso,
            fuente: clase === "sin_clasificar" ? null : "ia",
            received_at: recibido,
          },
        });
      } else {
        volumen += (rnd() - 0.5) * 0.4;
      }
      if (volumen >= VOLUMEN_VACIADO) {
        volumen = 6;
        peso = 0;
      }
      volumen = Math.min(100, Math.max(0, volumen));
      const previa = alerta;
      alerta = actualizarAlerta(alerta, volumen);
      const volumenPct = redondear(volumen, 1);
      mensajes.push({
        tipo: "telemetria",
        data: { volumen_pct: volumenPct, peso_total_kg: peso, alerta_llenado: alerta, received_at: recibido },
      });
      if (alerta !== previa) {
        mensajes.push({ tipo: "alerta_llenado", data: { activa: alerta, volumen_pct: volumenPct, received_at: recibido } });
      }
      return mensajes;
    },
  };
}
