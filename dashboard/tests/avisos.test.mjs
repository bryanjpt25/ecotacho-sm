import test from "node:test";
import assert from "node:assert/strict";
import { estadoInicial } from "../lib/estado.mjs";
import { calcularAvisos } from "../lib/avisos.mjs";

const AHORA = 100000;
const ids = (estado, modo = "vivo", ahora = AHORA) => calcularAvisos(estado, ahora, modo).map((a) => a.id);
const base = (extra = {}) => ({ ...estadoInicial(), cargado: true, conexion: "conectado", ...extra });

test("sin avisos cuando todo está bien", () => {
  assert.deepEqual(ids(base({ llegada_telemetria_ms: AHORA - 3000 })), []);
});

test("modo simulación nunca muestra avisos", () => {
  assert.deepEqual(ids(base({ conexion: "reconectando", errorRest: "x" }), "sim"), []);
});

test("conectando al inicio", () => {
  assert.deepEqual(ids({ ...estadoInicial() }), ["conectando"]);
});

test("conexión interrumpida conserva los últimos datos y dice cuándo fueron", () => {
  const [aviso] = calcularAvisos(base({ conexion: "reconectando", llegada_telemetria_ms: AHORA - 45000 }), AHORA, "vivo");
  assert.equal(aviso.id, "ws");
  assert.match(aviso.texto, /hace 45 s/);
  assert.match(aviso.texto, /últimos datos/);
});

test("error REST, backend degradado y telemetría obsoleta", () => {
  assert.deepEqual(ids(base({ errorRest: "No se pudo conectar con el backend", llegada_telemetria_ms: AHORA })), ["rest"]);
  const degradado = base({ salud: { status: "degradado", mongo: "error", mqtt: "ok" }, llegada_telemetria_ms: AHORA });
  const [aviso] = calcularAvisos(degradado, AHORA, "vivo");
  assert.match(aviso.texto, /MongoDB/);
  assert.doesNotMatch(aviso.texto, /MQTT/);
  const sinIndices = base({ salud: { status: "degradado", mongo: "ok", mqtt: "ok", indices: "error" }, llegada_telemetria_ms: AHORA });
  const [aviso2] = calcularAvisos(sinIndices, AHORA, "vivo");
  assert.match(aviso2.texto, /índices/);
  assert.doesNotMatch(aviso2.texto, /sin conexión/);
  assert.deepEqual(ids(base({ llegada_telemetria_ms: AHORA - 60000 })), ["telemetria"]);
  assert.deepEqual(ids(base({ llegada_telemetria_ms: AHORA - 5000 })), []);
});

test("sin telemetría nunca recibida no genera aviso de obsoleta", () => {
  assert.deepEqual(ids(base()), []);
});
