import test from "node:test";
import assert from "node:assert/strict";
import { MAX_DEPOSITOS, MAX_TENDENCIA, estadoInicial, normalizarNodo, reducir } from "../lib/estado.mjs";

const ws = (tipo, data, ahoraMs = 1000) => ({ tipo: "WS_MENSAJE", mensaje: { tipo, data }, ahoraMs });
const aplicar = (estado, ...acciones) => acciones.reduce(reducir, estado);

test("telemetría: actualiza valores, tendencia y llegada", () => {
  const e = aplicar(estadoInicial(), ws("telemetria", { volumen_pct: 44.5, peso_total_kg: 1.2, alerta_llenado: false, received_at: "2026-11-20T15:00:00Z" }, 5000));
  assert.equal(e.volumen_pct, 44.5);
  assert.equal(e.peso_total_kg, 1.2);
  assert.equal(e.llegada_telemetria_ms, 5000);
  assert.deepEqual(e.tendencia, [{ t: 5000, v: 44.5 }]);
  assert.equal(e.cargado, true);
});

test("telemetría: valores inválidos no rompen ni borran lo anterior", () => {
  const base = aplicar(estadoInicial(), ws("telemetria", { volumen_pct: 50, peso_total_kg: 1 }));
  assert.equal(aplicar(base, ws("telemetria", { volumen_pct: null, peso_total_kg: null })), base);
  const e = aplicar(base, ws("telemetria", { volumen_pct: null, peso_total_kg: 2 }));
  assert.equal(e.volumen_pct, 50);
  assert.equal(e.peso_total_kg, 2);
  assert.equal(aplicar(base, { tipo: "WS_MENSAJE", mensaje: null }), base);
  assert.equal(aplicar(base, { tipo: "WS_MENSAJE", mensaje: { tipo: "telemetria" } }), base);
  assert.equal(aplicar(base, { tipo: "WS_MENSAJE", mensaje: { tipo: "desconocido", data: {} } }), base);
  assert.equal(aplicar(base, { tipo: "ACCION_RARA" }), base);
});

test("telemetría: volumen se limita a 0-100 y la alerta se deduce si falta", () => {
  let e = aplicar(estadoInicial(), ws("telemetria", { volumen_pct: 130, peso_total_kg: 1 }));
  assert.equal(e.volumen_pct, 100);
  assert.equal(e.alerta_llenado, true);
  e = aplicar(e, ws("telemetria", { volumen_pct: 75, peso_total_kg: 1 }));
  assert.equal(e.alerta_llenado, true); // histéresis
  e = aplicar(e, ws("telemetria", { volumen_pct: 70, peso_total_kg: 1 }));
  assert.equal(e.alerta_llenado, false);
});

test("la tendencia conserva solo las últimas lecturas", () => {
  let e = estadoInicial();
  for (let i = 0; i < MAX_TENDENCIA + 30; i += 1) e = aplicar(e, ws("telemetria", { volumen_pct: i % 100, peso_total_kg: 1 }, i));
  assert.equal(e.tendencia.length, MAX_TENDENCIA);
  assert.equal(e.tendencia[e.tendencia.length - 1].t, MAX_TENDENCIA + 29);
});

test("depósito: se antepone y suma al resumen", () => {
  let e = aplicar(estadoInicial(), { tipo: "REST_RESUMEN", datos: { periodo: "dia", depositos: 1, total_kg: 0.2, por_clase: { plastico: 0.2 } } });
  e = aplicar(e, ws("deposito", { clase: "plastico", delta_kg: 0.31, peso_total_kg: 1.25, fuente: "ia", received_at: "2026-11-20T15:00:00Z" }));
  assert.equal(e.depositos.length, 1);
  assert.equal(e.depositos[0].clase, "plastico");
  assert.equal(e.resumen.depositos, 2);
  assert.equal(e.resumen.total_kg, 0.51);
  assert.equal(e.resumen.por_clase.plastico, 0.51);
  assert.equal(e.resumen.por_clase.otros, 0);
});

test("depósito sin resumen cargado no inventa uno; datos inválidos se ignoran", () => {
  const e = aplicar(estadoInicial(), ws("deposito", { clase: "otros", delta_kg: 0.1, fuente: null }));
  assert.equal(e.resumen, null);
  assert.equal(e.depositos[0].fuente, null);
  assert.equal(aplicar(e, ws("deposito", { clase: "otros", delta_kg: "x" })), e);
});

test("la lista de depósitos tiene tope", () => {
  let e = estadoInicial();
  for (let i = 0; i < MAX_DEPOSITOS + 5; i += 1) e = aplicar(e, ws("deposito", { clase: "otros", delta_kg: 0.1, received_at: `2026-11-20T15:00:${String(i % 60).padStart(2, "0")}Z` }));
  assert.equal(e.depositos.length, MAX_DEPOSITOS);
});

test("estado de nodos", () => {
  let e = aplicar(estadoInicial(), ws("estado_nodo", { nodo: "vision", estado: "online", last_seen: "2026-11-20T15:00:00Z" }));
  assert.deepEqual(e.nodos.vision, { estado: "online", last_seen: "2026-11-20T15:00:00Z" });
  assert.equal(e.nodos.sensores.estado, "desconocido");
  e = aplicar(e, ws("estado_nodo", { nodo: "vision", estado: "offline", last_seen: null }));
  assert.deepEqual(e.nodos.vision, { estado: "offline", last_seen: null });
  assert.equal(aplicar(e, ws("estado_nodo", { nodo: "otro", estado: "online" })), e);
  assert.deepEqual(normalizarNodo({ estado: "raro", last_seen: 5 }), { estado: "desconocido", last_seen: null });
});

test("evento alerta_llenado", () => {
  const e = aplicar(estadoInicial(), ws("alerta_llenado", { activa: true, volumen_pct: 88, received_at: "2026-11-20T15:00:00Z" }));
  assert.equal(e.alerta_llenado, true);
  assert.deepEqual(e.alertaEvento, { activa: true, volumen_pct: 88, received_at: "2026-11-20T15:00:00Z" });
  assert.equal(aplicar(e, ws("alerta_llenado", { activa: "si" })), e);
});

test("REST_ESTADO inicial rellena todo", () => {
  const e = aplicar(estadoInicial(), {
    tipo: "REST_ESTADO",
    ahoraMs: 9000,
    datos: {
      volumen_pct: 72, peso_total_kg: 1.5, alerta_llenado: true, actualizado_en: "2026-11-20T15:00:00Z",
      nodos: { sensores: { estado: "online", last_seen: null }, vision: { estado: "offline", last_seen: "2026-11-20T14:59:00Z" } },
    },
  });
  assert.equal(e.volumen_pct, 72);
  assert.equal(e.alerta_llenado, true);
  assert.equal(e.nodos.sensores.estado, "online");
  assert.equal(e.nodos.vision.estado, "offline");
  assert.equal(e.tendencia.length, 1);
  assert.equal(e.cargado, true);
});

test("REST_ESTADO no pisa telemetría en vivo más reciente", () => {
  let e = aplicar(estadoInicial(), ws("telemetria", { volumen_pct: 90, peso_total_kg: 2, alerta_llenado: true }, 7000));
  e = aplicar(e, { tipo: "REST_ESTADO", datos: { volumen_pct: 10, peso_total_kg: 0.1, alerta_llenado: false, nodos: { sensores: { estado: "online", last_seen: null } } } });
  assert.equal(e.volumen_pct, 90);
  assert.equal(e.alerta_llenado, true);
  assert.equal(e.nodos.sensores.estado, "online"); // nodo sin dato: sí se completa
});

test("REST: depósitos, resumen, salud, errores y 404", () => {
  let e = aplicar(estadoInicial(), { tipo: "REST_DEPOSITOS", datos: { items: [{ clase: "otros", delta_kg: 0.2, received_at: "2026-11-20T15:00:00Z" }, { clase: "otros", delta_kg: null }, null] } });
  assert.equal(e.depositos.length, 1);
  assert.equal(aplicar(e, { tipo: "REST_DEPOSITOS", datos: null }).depositos.length, 0);
  assert.equal(aplicar(e, { tipo: "REST_RESUMEN", datos: null }).resumen, null);
  e = aplicar(e, { tipo: "REST_RESUMEN", datos: { periodo: "semana", depositos: 3, total_kg: 1.5, por_clase: { plastico: 1, extra: 0.5, malo: "x" } } });
  assert.equal(e.resumen.por_clase.extra, 0.5);
  assert.equal(e.resumen.por_clase.otros, 0);
  assert.equal("malo" in e.resumen.por_clase, false);
  e = aplicar(e, { tipo: "REST_SALUD", datos: { status: "degradado", mongo: "error", mqtt: "ok" } });
  assert.equal(e.salud.status, "degradado");
  assert.equal(aplicar(e, { tipo: "REST_SALUD", datos: null }).salud, null);
  e = aplicar(e, { tipo: "REST_ERROR", mensaje: "sin conexión" });
  assert.equal(e.errorRest, "sin conexión");
  assert.equal(aplicar(e, { tipo: "REST_OK" }).errorRest, null);
  const vacio = aplicar(estadoInicial(), { tipo: "SIN_DATOS" });
  assert.equal(vacio.cargado, true);
  assert.equal(vacio.volumen_pct, null);
});

test("RESUMEN_LOCAL calcula desde los depósitos", () => {
  const ahora = Date.parse("2026-11-20T15:00:00Z");
  let e = aplicar(estadoInicial(), { tipo: "REST_DEPOSITOS", datos: { items: [{ clase: "plastico", delta_kg: 0.5, received_at: "2026-11-20T14:00:00Z" }, { clase: "otros", delta_kg: 1, received_at: "2026-11-18T14:00:00Z" }] } });
  assert.equal(aplicar(e, { tipo: "RESUMEN_LOCAL", periodo: "dia", ahoraMs: ahora }).resumen.total_kg, 0.5);
  assert.equal(aplicar(e, { tipo: "RESUMEN_LOCAL", periodo: "semana", ahoraMs: ahora }).resumen.total_kg, 1.5);
});

test("CONEXION", () => {
  assert.equal(aplicar(estadoInicial(), { tipo: "CONEXION", valor: "conectado" }).conexion, "conectado");
});
