import test from "node:test";
import assert from "node:assert/strict";
import { baseDesdeLocation, fetchJson, leerConfig, limpiarBase, urlDepositos, urlEstado, urlResumen, urlWs } from "../lib/api.mjs";

const LOC = { protocol: "http:", hostname: "localhost" };

test("leerConfig: valores por defecto y parámetros", () => {
  assert.deepEqual(leerConfig("", LOC), { modo: "vivo", tachoId: "tacho-unmsm-01", apiBase: "http://localhost:8000", tema: null });
  const c = leerConfig("?modo=sim&tacho=tacho-sim-01&tema=oscuro", LOC, { tachoId: "x" });
  assert.equal(c.modo, "sim");
  assert.equal(c.tachoId, "tacho-sim-01");
  assert.equal(c.tema, "oscuro");
  assert.equal(leerConfig("", LOC, { tachoId: "t9" }).tachoId, "t9");
  assert.equal(leerConfig("?modo=otro&tema=verde", LOC).modo, "vivo");
  assert.equal(leerConfig("?modo=otro&tema=verde", LOC).tema, null);
});

test("leerConfig: la base de la API solo acepta http(s)", () => {
  assert.equal(leerConfig("?api=http://192.168.0.5:8000/", LOC).apiBase, "http://192.168.0.5:8000");
  assert.equal(leerConfig("?api=javascript:alert(1)", LOC).apiBase, "http://localhost:8000");
  assert.equal(leerConfig("", LOC, { apiBase: "https://api.ejemplo.pe" }).apiBase, "https://api.ejemplo.pe");
  assert.equal(baseDesdeLocation({ protocol: "https:", hostname: "mi-laptop" }), "https://mi-laptop:8000");
  assert.equal(limpiarBase(" http://x:8000// "), "http://x:8000");
});

test("construcción de URLs", () => {
  assert.equal(urlEstado("http://h:8000", "tacho-unmsm-01"), "http://h:8000/api/v1/tachos/tacho-unmsm-01/estado");
  assert.equal(urlDepositos("http://h:8000", "a b", 500), "http://h:8000/api/v1/depositos?tacho_id=a%20b&limite=500");
  assert.equal(urlResumen("http://h:8000", "t1", "semana"), "http://h:8000/api/v1/resumen?periodo=semana&tacho_id=t1");
  assert.equal(urlWs("http://h:8000", "t1"), "ws://h:8000/ws/tacho?tacho_id=t1");
  assert.equal(urlWs("https://h", "t1"), "wss://h/ws/tacho?tacho_id=t1");
});

const respuesta = (ok, status, cuerpo) => ({ ok, status, json: async () => { if (cuerpo === undefined) throw new Error("sin cuerpo"); return cuerpo; } });

test("fetchJson: éxito", async () => {
  const datos = await fetchJson("u", { fetchImpl: async () => respuesta(true, 200, { a: 1 }) });
  assert.deepEqual(datos, { a: 1 });
});

test("fetchJson: error del backend con formato del contrato", async () => {
  await assert.rejects(
    fetchJson("u", { fetchImpl: async () => respuesta(false, 404, { error: { codigo: "tacho_no_encontrado", mensaje: "No hay datos" } }) }),
    (e) => e.status === 404 && e.codigo === "tacho_no_encontrado" && e.message === "No hay datos"
  );
  await assert.rejects(
    fetchJson("u", { fetchImpl: async () => respuesta(false, 500, undefined) }),
    (e) => e.status === 500 && e.message === "Error HTTP 500"
  );
});

test("fetchJson: sin conexión y tiempo agotado", async () => {
  await assert.rejects(
    fetchJson("u", { fetchImpl: async () => { throw new TypeError("Failed to fetch"); } }),
    (e) => e.status === 0 && e.message === "No se pudo conectar con el backend"
  );
  const colgado = (_u, { signal }) =>
    new Promise((_, rechazar) => signal.addEventListener("abort", () => rechazar(Object.assign(new Error("abort"), { name: "AbortError" }))));
  await assert.rejects(
    fetchJson("u", { fetchImpl: colgado, timeoutMs: 20 }),
    (e) => e.status === 0 && e.message === "El backend no respondió a tiempo"
  );
});
