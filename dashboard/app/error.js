"use client";

// Último recurso: si falla algo fuera de los paneles, se muestra esto en lugar de una pantalla en blanco.
export default function Error({ error, reset }) {
  return (
    <main className="cargando" role="alert">
      <p>EcoTacho SM encontró un problema inesperado.</p>
      <p className="nota">{error && error.message ? error.message : "Error desconocido"}</p>
      <button type="button" className="boton" onClick={() => reset()}>
        Reintentar
      </button>
    </main>
  );
}
