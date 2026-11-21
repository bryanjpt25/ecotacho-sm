"use client";

import ErrorBoundary from "./ErrorBoundary";

export default function Panel({ titulo, clase = "", acciones = null, children }) {
  return (
    <section className={`panel ${clase}`} aria-label={titulo}>
      <header className="panel-cabecera">
        <h2>{titulo}</h2>
        {acciones}
      </header>
      <ErrorBoundary nombre={titulo}>{children}</ErrorBoundary>
    </section>
  );
}
