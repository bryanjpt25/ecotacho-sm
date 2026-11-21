export const ESPERA_MIN_MS = 1000;
export const ESPERA_MAX_MS = 10000;

// Espera exponencial acotada: 1 s, 2 s, 4 s, 8 s, 10 s, 10 s...
export function esperaReintento(intento) {
  const n = Math.max(0, Math.floor(intento));
  return Math.min(ESPERA_MAX_MS, ESPERA_MIN_MS * 2 ** n);
}
