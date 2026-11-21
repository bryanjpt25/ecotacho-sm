"use client";

import { useEffect, useState } from "react";
import { leerConfig } from "../lib/api.mjs";
import Tablero from "./Tablero";

// Lee la configuración de la URL en el navegador (evita diferencias entre servidor y cliente).
export default function Dashboard() {
  const [config, setConfig] = useState(null);

  useEffect(() => {
    setConfig(
      leerConfig(window.location.search, window.location, {
        tachoId: process.env.NEXT_PUBLIC_TACHO_ID || "tacho-unmsm-01",
        apiBase: process.env.NEXT_PUBLIC_API_URL || "",
      })
    );
  }, []);

  if (!config) {
    return (
      <main className="cargando" aria-busy="true">
        Cargando EcoTacho SM…
      </main>
    );
  }
  return <Tablero config={config} />;
}
