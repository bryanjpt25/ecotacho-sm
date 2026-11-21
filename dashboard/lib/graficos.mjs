// Geometría de los gráficos SVG (funciones puras).

// Punto sobre el arco del indicador semicircular: 0 % = izquierda, 50 % = arriba, 100 % = derecha.
export function puntoArco(pct, radio, cx = 100, cy = 100) {
  const angulo = Math.PI * (1 - pct / 100);
  return { x: cx + radio * Math.cos(angulo), y: cy - radio * Math.sin(angulo) };
}

export function yDeValor(valor, alto, margen) {
  const v = Math.min(100, Math.max(0, valor));
  return alto - margen - (v / 100) * (alto - 2 * margen);
}

// Serie [{ v }] -> "x,y x,y ..." para <polyline>; el último punto queda en el borde derecho.
export function puntosPolilinea(serie, ancho, alto, margen) {
  if (serie.length < 2) return "";
  const paso = (ancho - 2 * margen) / (serie.length - 1);
  return serie
    .map((p, i) => `${(margen + i * paso).toFixed(1)},${yDeValor(p.v, alto, margen).toFixed(1)}`)
    .join(" ");
}

// Barras verticales: devuelve { x, y, w, h } por valor, con el mayor ocupando toda la altura útil.
export function escalarBarras(valores, { ancho, alto, margen, margenSup, margenInf }) {
  const n = valores.length;
  if (n === 0) return [];
  const maximo = Math.max(...valores, 0.001);
  const util = alto - margenInf - margenSup;
  const ranura = (ancho - 2 * margen) / n;
  const w = ranura * 0.62;
  return valores.map((valor, i) => {
    const h = (Math.max(0, valor) / maximo) * util;
    return { x: margen + i * ranura + (ranura - w) / 2, y: alto - margenInf - h, w, h };
  });
}
