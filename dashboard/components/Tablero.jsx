"use client";

import { useEffect, useMemo, useState } from "react";
import { useTacho } from "../hooks/useTacho";
import { agruparPorDia, diaLima } from "../lib/formato.mjs";
import { calcularAvisos } from "../lib/avisos.mjs";
import Panel from "./Panel";
import Cabecera from "./Cabecera";
import BannerSimulacion from "./BannerSimulacion";
import AvisosConexion from "./AvisosConexion";
import BannerLlenado from "./BannerLlenado";
import GaugeVolumen from "./GaugeVolumen";
import TarjetaPeso from "./TarjetaPeso";
import KgPorClase from "./KgPorClase";
import EstadoNodos from "./EstadoNodos";
import UltimosDepositos from "./UltimosDepositos";
import TendenciaVolumen from "./TendenciaVolumen";
import HistorialDiario from "./HistorialDiario";

const PERIODOS = [
  { id: "dia", texto: "Hoy" },
  { id: "semana", texto: "7 días" },
];
const CLAVE_TEMA = "ecotacho_tema";

export default function Tablero({ config }) {
  const [periodo, setPeriodo] = useState("dia");
  const [tema, setTema] = useState(config.tema || "claro");
  const [ahoraMs, setAhoraMs] = useState(() => Date.now());
  const estado = useTacho(config, periodo);

  // Reloj: refresca "hace X s", la hora de Lima y la detección de telemetría obsoleta.
  useEffect(() => {
    const t = setInterval(() => setAhoraMs(Date.now()), 1000);
    return () => clearInterval(t);
  }, []);

  // Tema guardado (si la URL no lo fuerza).
  useEffect(() => {
    if (config.tema) return;
    try {
      const guardado = window.localStorage.getItem(CLAVE_TEMA);
      if (guardado === "claro" || guardado === "oscuro") setTema(guardado);
    } catch {
      // el almacenamiento puede no estar disponible
    }
  }, [config.tema]);

  useEffect(() => {
    document.documentElement.dataset.tema = tema;
  }, [tema]);

  function alternarTema() {
    const siguiente = tema === "claro" ? "oscuro" : "claro";
    setTema(siguiente);
    try {
      window.localStorage.setItem(CLAVE_TEMA, siguiente);
    } catch {
      // el almacenamiento puede no estar disponible
    }
  }

  const hoy = diaLima(ahoraMs);
  const dias = useMemo(() => agruparPorDia(estado.depositos, Date.now(), 7), [estado.depositos, hoy]);
  const avisos = calcularAvisos(estado, ahoraMs, config.modo);

  const selectorPeriodo = (
    <div className="grupo-botones" role="group" aria-label="Período del resumen">
      {PERIODOS.map((p) => (
        <button
          key={p.id}
          type="button"
          className={periodo === p.id ? "boton activo" : "boton"}
          aria-pressed={periodo === p.id}
          onClick={() => setPeriodo(p.id)}
        >
          {p.texto}
        </button>
      ))}
    </div>
  );

  return (
    <>
      <BannerSimulacion config={config} />
      <Cabecera config={config} estado={estado} ahoraMs={ahoraMs} tema={tema} onTema={alternarTema} />
      <AvisosConexion avisos={avisos} />
      <BannerLlenado estado={estado} />
      <main className="contenido">
        <div className="rejilla">
          <Panel titulo="Nivel de llenado" clase="p-volumen">
            <GaugeVolumen pct={estado.volumen_pct} alerta={estado.alerta_llenado} />
          </Panel>
          <Panel titulo="Peso total" clase="p-peso">
            <TarjetaPeso estado={estado} ahoraMs={ahoraMs} />
          </Panel>
          <Panel titulo="Estado de los nodos" clase="p-nodos">
            <EstadoNodos nodos={estado.nodos} ahoraMs={ahoraMs} />
          </Panel>
          <Panel titulo="Kilogramos por tipo de residuo" clase="p-clases" acciones={selectorPeriodo}>
            <KgPorClase resumen={estado.resumen} />
          </Panel>
          <Panel titulo="Últimos depósitos" clase="p-depositos">
            <UltimosDepositos depositos={estado.depositos} />
          </Panel>
          <Panel titulo="Tendencia del llenado (últimos minutos)" clase="p-tendencia">
            <TendenciaVolumen serie={estado.tendencia} />
          </Panel>
          <Panel titulo="Kilogramos por día (7 días)" clase="p-historial">
            <HistorialDiario dias={dias} />
          </Panel>
        </div>
      </main>
      <footer className="pie">
        EcoTacho SM · Hackathon Smart City San Marcos 2026 · Hora de Lima (UTC−5)
      </footer>
    </>
  );
}
