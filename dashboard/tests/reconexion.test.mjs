import test from "node:test";
import assert from "node:assert/strict";
import { esperaReintento } from "../lib/reconexion.mjs";

test("espera exponencial acotada a 10 s", () => {
  assert.deepEqual([0, 1, 2, 3, 4, 5, 20].map(esperaReintento), [1000, 2000, 4000, 8000, 10000, 10000, 10000]);
  assert.equal(esperaReintento(-3), 1000);
});
