import test from "node:test";
import assert from "node:assert/strict";
import {
  actualizarAlerta, agruparPorDia, diaLima, etiquetaClase, etiquetaDia, formatearKg, formatearPct,
  haceTexto, horaLima, inicioDiaLimaMs, limitarPct, nivelVolumen, resumenDe, segundosDesde, textoEstadoReportado,
} from "../lib/formato.mjs";

test("hora y día en Lima (UTC-5)", () => {
  assert.equal(horaLima("2026-11-20T15:11:17Z"), "10:11:17");
  assert.equal(horaLima("2026-11-20T03:00:00Z"), "22:00:00");
  assert.equal(horaLima("basura"), "—");
  assert.equal(horaLima(null), "—");
  assert.equal(diaLima("2026-11-20T03:30:00Z"), "2026-11-19"); // 22:30 del día anterior en Lima
  assert.equal(diaLima("2026-11-20T05:00:00Z"), "2026-11-20");
  assert.equal(diaLima("x"), null);
  assert.equal(inicioDiaLimaMs(Date.parse("2026-11-20T15:11:17Z")), Date.parse("2026-11-20T05:00:00Z"));
  assert.equal(etiquetaDia(Date.parse("2026-11-20T15:00:00Z")), "vie 20");
});

test("formatos numéricos", () => {
  assert.equal(formatearKg(0.31), "0.31");
  assert.equal(formatearKg(1), "1.00");
  assert.equal(formatearKg(null), "—");
  assert.equal(formatearKg(NaN), "—");
  assert.equal(formatearKg("1.5"), "—");
  assert.equal(formatearPct(44.6), "45 %");
  assert.equal(formatearPct(undefined), "—");
  assert.equal(limitarPct(120), 100);
  assert.equal(limitarPct(-5), 0);
  assert.equal(limitarPct(null), null);
  assert.equal(etiquetaClase("papel_carton"), "Papel / cartón");
  assert.equal(etiquetaClase("rara"), "rara");
  assert.equal(etiquetaClase(null), "—");
});

test("haceTexto y segundosDesde", () => {
  assert.equal(haceTexto(null), "—");
  assert.equal(haceTexto(2), "ahora");
  assert.equal(haceTexto(30), "hace 30 s");
  assert.equal(haceTexto(125), "hace 2 min");
  assert.equal(haceTexto(7300), "hace 2 h");
  assert.equal(haceTexto(200000), "hace 2 d");
  assert.equal(segundosDesde("2026-11-20T15:00:00Z", Date.parse("2026-11-20T15:00:30Z")), 30);
  assert.equal(segundosDesde("2026-11-20T15:00:30Z", Date.parse("2026-11-20T15:00:00Z")), 0); // reloj adelantado: nunca negativo
  assert.equal(segundosDesde("x", 0), null);
});

test("alerta con histéresis y nivel del indicador", () => {
  let a = false;
  const pasos = [[50, false], [84, false], [85, true], [80, true], [71, true], [70, false], [75, false], [90, true]];
  for (const [vol, esperado] of pasos) {
    a = actualizarAlerta(a, vol);
    assert.equal(a, esperado, `volumen ${vol}`);
  }
  assert.equal(nivelVolumen(50, false), "ok");
  assert.equal(nivelVolumen(72, false), "atencion");
  assert.equal(nivelVolumen(75, true), "alerta");
  assert.equal(nivelVolumen(null, false), "sin_dato");
});

const AHORA = Date.parse("2026-11-20T15:00:00Z"); // 10:00 en Lima, viernes 20
const dep = (iso, clase, kg) => ({ received_at: iso, clase, delta_kg: kg });

test("agruparPorDia: 7 días de Lima con ceros", () => {
  const dias = agruparPorDia(
    [
      dep("2026-11-20T14:00:00Z", "plastico", 0.3),
      dep("2026-11-20T13:00:00Z", "otros", 0.2),
      dep("2026-11-19T20:00:00Z", "plastico", 1),
      dep("2026-11-10T20:00:00Z", "plastico", 9), // fuera de la ventana
      { received_at: "2026-11-20T14:00:00Z", clase: "plastico", delta_kg: "x" }, // inválido
    ],
    AHORA
  );
  assert.equal(dias.length, 7);
  assert.equal(dias[6].dia, "2026-11-20");
  assert.equal(dias[6].esHoy, true);
  assert.equal(dias[6].kg, 0.5);
  assert.equal(dias[6].n, 2);
  assert.equal(dias[5].kg, 1);
  assert.equal(dias[0].dia, "2026-11-14");
  assert.equal(dias.reduce((s, d) => s + d.kg, 0), 1.5);
});

test("resumenDe: día y semana", () => {
  const lista = [
    dep("2026-11-20T14:00:00Z", "plastico", 0.31),
    dep("2026-11-20T12:00:00Z", "sin_clasificar", 0.2),
    dep("2026-11-19T20:00:00Z", "papel_carton", 1),
    dep("2026-11-13T12:00:00Z", "otros", 5), // hace 7 días: fuera de "semana"
  ];
  const dia = resumenDe(lista, "dia", AHORA);
  assert.equal(dia.depositos, 2);
  assert.equal(dia.total_kg, 0.51);
  assert.deepEqual(dia.por_clase, { plastico: 0.31, papel_carton: 0, otros: 0, no_seguro: 0, sin_clasificar: 0.2 });
  const semana = resumenDe(lista, "semana", AHORA);
  assert.equal(semana.depositos, 3);
  assert.equal(semana.total_kg, 1.51);
  assert.equal(resumenDe([], "dia", AHORA).total_kg, 0);
});

test("texto del estado de un nodo (solo cuenta mensajes de estado)", () => {
  assert.equal(textoEstadoReportado(null), "sin estado reportado aún");
  assert.equal(textoEstadoReportado(undefined), "sin estado reportado aún");
  assert.equal(textoEstadoReportado(2), "estado reportado ahora");
  assert.equal(textoEstadoReportado(300), "estado reportado hace 5 min");
  assert.equal(textoEstadoReportado(3 * 3600), "estado reportado hace 3 h");
});
