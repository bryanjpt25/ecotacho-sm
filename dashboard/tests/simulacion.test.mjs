import test from "node:test";
import assert from "node:assert/strict";
import { crearRng, crearSimulador } from "../lib/simulacion.mjs";
import { CLASES, actualizarAlerta, agruparPorDia, resumenDe } from "../lib/formato.mjs";
import { estadoInicial, reducir } from "../lib/estado.mjs";

const AHORA = Date.parse("2026-11-20T15:00:00Z");

test("el generador es determinista", () => {
  const a = crearRng(7), b = crearRng(7), c = crearRng(8);
  const xs = [a(), a(), a()];
  assert.deepEqual(xs, [b(), b(), b()]);
  assert.notEqual(xs[0], c());
  assert.ok(xs.every((x) => x >= 0 && x < 1));
});

test("historial: 7 días, ordenado y dentro de horario", () => {
  const { depositos, estado } = crearSimulador(2026, AHORA).estadoInicial();
  assert.ok(depositos.length >= 20);
  for (let i = 1; i < depositos.length; i += 1) assert.ok(depositos[i - 1].received_at >= depositos[i].received_at);
  assert.ok(depositos.every((d) => Date.parse(d.received_at) < AHORA));
  assert.ok(depositos.every((d) => CLASES.includes(d.clase) && d.delta_kg >= 0.05 && d.delta_kg <= 0.6));
  assert.ok(agruparPorDia(depositos, AHORA).every((d) => d.kg > 0));
  assert.equal(estado.nodos.sensores.estado, "online");
  assert.ok(estado.volumen_pct >= 38 && estado.volumen_pct <= 58);
});

test("mismos parámetros, mismos datos", () => {
  assert.deepEqual(crearSimulador(5, AHORA).estadoInicial(), crearSimulador(5, AHORA).estadoInicial());
});

test("los mensajes cumplen el contrato y la alerta sigue la histéresis", () => {
  const sim = crearSimulador(2026, AHORA);
  let alerta = false;
  let depositos = 0, alertas = 0, vaciados = 0, previo = null;
  for (let i = 0; i < 1500; i += 1) {
    const mensajes = sim.siguiente(AHORA + i * 2000);
    const tele = mensajes.filter((m) => m.tipo === "telemetria");
    assert.equal(tele.length, 1);
    const { volumen_pct, peso_total_kg, alerta_llenado, received_at } = tele[0].data;
    assert.ok(volumen_pct >= 0 && volumen_pct <= 100 && peso_total_kg >= 0);
    assert.equal(typeof received_at, "string");
    alerta = actualizarAlerta(alerta, volumen_pct);
    assert.equal(alerta_llenado, alerta);
    if (previo !== null && volumen_pct < previo - 50) vaciados += 1;
    previo = volumen_pct;
    for (const m of mensajes) {
      if (m.tipo === "deposito") { depositos += 1; assert.ok(CLASES.includes(m.data.clase)); }
      if (m.tipo === "alerta_llenado") { alertas += 1; assert.equal(m.data.activa, alerta_llenado); }
    }
  }
  assert.ok(depositos > 300, `depósitos: ${depositos}`);
  assert.ok(alertas >= 2, "la alerta debe activarse y limpiarse");
  assert.ok(vaciados >= 1, "el tacho debe vaciarse");
});

test("integración con el reductor: el resumen del modo simulación crece con cada depósito", () => {
  const sim = crearSimulador(2026, AHORA);
  const ini = sim.estadoInicial();
  let e = reducir(estadoInicial(), { tipo: "REST_ESTADO", datos: ini.estado, ahoraMs: AHORA });
  e = reducir(e, { tipo: "REST_DEPOSITOS", datos: { items: ini.depositos }, ahoraMs: AHORA });
  e = reducir(e, { tipo: "RESUMEN_LOCAL", periodo: "dia", ahoraMs: AHORA });
  const antes = e.resumen.depositos;
  assert.deepEqual(e.resumen, resumenDe(e.depositos, "dia", AHORA));
  let nuevos = 0;
  for (let i = 0; i < 100; i += 1) {
    for (const m of sim.siguiente(AHORA + i * 2000)) {
      if (m.tipo === "deposito") nuevos += 1;
      e = reducir(e, { tipo: "WS_MENSAJE", mensaje: m, ahoraMs: AHORA + i * 2000 });
    }
  }
  assert.equal(e.resumen.depositos, antes + nuevos);
  assert.equal(e.depositos.length, ini.depositos.length + nuevos);
});
