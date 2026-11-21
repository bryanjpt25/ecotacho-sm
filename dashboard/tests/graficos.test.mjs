import test from "node:test";
import assert from "node:assert/strict";
import { escalarBarras, puntoArco, puntosPolilinea, yDeValor } from "../lib/graficos.mjs";

const cerca = (a, b) => assert.ok(Math.abs(a - b) < 1e-9, `${a} ≉ ${b}`);

test("puntoArco: izquierda, arriba y derecha", () => {
  const izq = puntoArco(0, 80);
  cerca(izq.x, 20); cerca(izq.y, 100);
  const arriba = puntoArco(50, 80);
  cerca(arriba.x, 100); cerca(arriba.y, 20);
  const der = puntoArco(100, 80);
  cerca(der.x, 180); cerca(der.y, 100);
});

test("yDeValor y puntosPolilinea", () => {
  assert.equal(yDeValor(0, 50, 10), 40);
  assert.equal(yDeValor(100, 50, 10), 10);
  assert.equal(yDeValor(150, 50, 10), 10); // se limita a 100
  assert.equal(puntosPolilinea([{ v: 0 }], 100, 50, 10), "");
  assert.equal(puntosPolilinea([{ v: 0 }, { v: 100 }], 100, 50, 10), "10.0,40.0 90.0,10.0");
  assert.equal(puntosPolilinea([{ v: 50 }, { v: 50 }, { v: 50 }], 100, 50, 10), "10.0,25.0 50.0,25.0 90.0,25.0");
});

test("escalarBarras: el mayor ocupa la altura útil", () => {
  const b = escalarBarras([1, 2, 0], { ancho: 300, alto: 200, margen: 0, margenSup: 20, margenInf: 20 });
  assert.equal(b.length, 3);
  cerca(b[1].h, 160);
  cerca(b[0].h, 80);
  assert.equal(b[2].h, 0);
  cerca(b[1].y, 20);
  cerca(b[2].y, 180); // base
  assert.deepEqual(escalarBarras([], { ancho: 1, alto: 1, margen: 0, margenSup: 0, margenInf: 0 }), []);
  const ceros = escalarBarras([0, 0], { ancho: 100, alto: 100, margen: 0, margenSup: 0, margenInf: 0 });
  assert.equal(ceros[0].h, 0);
});
