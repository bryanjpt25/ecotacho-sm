"use client";

import { useEffect, useReducer, useRef } from "react";
import { estadoInicial, reducir } from "../lib/estado.mjs";
import { fetchJson, urlDepositos, urlEstado, urlResumen, urlSalud, urlWs } from "../lib/api.mjs";
import { esperaReintento } from "../lib/reconexion.mjs";
import { crearSimulador } from "../lib/simulacion.mjs";

const INTERVALO_SALUD_MS = 10000;
const INTERVALO_SIMULACION_MS = 2000;
const REFRESCO_TRAS_DEPOSITO_MS = 600;

// Conexión en vivo: carga inicial por REST + eventos por WebSocket con reconexión automática.
function iniciarVivo({ config, dispatch, periodoRef, resumenAplicadoRef, recargarResumenRef }) {
  const base = config.apiBase;
  const tacho = config.tachoId;
  let cancelado = false;
  let socket = null;
  let intento = 0;
  let timerReintento = null;
  let timerRefresco = null;
  let timerSalud = null;

  async function cargarResumen(periodoPedido) {
    resumenAplicadoRef.current = periodoPedido;
    try {
      const datos = await fetchJson(urlResumen(base, tacho, periodoPedido));
      if (!cancelado && periodoRef.current === periodoPedido) dispatch({ tipo: "REST_RESUMEN", datos });
    } catch (e) {
      if (!cancelado) dispatch({ tipo: "REST_ERROR", mensaje: e.message });
    }
  }
  recargarResumenRef.current = cargarResumen;

  async function cargarTodo() {
    const periodoPedido = periodoRef.current;
    resumenAplicadoRef.current = periodoPedido;
    const [rEstado, rDepositos, rResumen] = await Promise.allSettled([
      fetchJson(urlEstado(base, tacho)),
      fetchJson(urlDepositos(base, tacho, 500)),
      fetchJson(urlResumen(base, tacho, periodoPedido)),
    ]);
    if (cancelado) return;
    let error = null;
    if (rEstado.status === "fulfilled") {
      dispatch({ tipo: "REST_ESTADO", datos: rEstado.value, ahoraMs: Date.now() });
    } else if (rEstado.reason && rEstado.reason.status === 404) {
      dispatch({ tipo: "SIN_DATOS" }); // el tacho aún no ha enviado nada: no es un error
    } else {
      error = rEstado.reason;
    }
    if (rDepositos.status === "fulfilled") {
      dispatch({ tipo: "REST_DEPOSITOS", datos: rDepositos.value, ahoraMs: Date.now() });
    } else {
      error = error || rDepositos.reason;
    }
    if (rResumen.status === "fulfilled") {
      if (periodoRef.current === periodoPedido) dispatch({ tipo: "REST_RESUMEN", datos: rResumen.value });
    } else {
      error = error || rResumen.reason;
    }
    dispatch(error ? { tipo: "REST_ERROR", mensaje: error.message } : { tipo: "REST_OK" });
  }

  async function consultarSalud() {
    try {
      const datos = await fetchJson(urlSalud(base), { timeoutMs: 4000 });
      if (!cancelado) dispatch({ tipo: "REST_SALUD", datos });
    } catch {
      if (!cancelado) dispatch({ tipo: "REST_SALUD", datos: null });
    }
  }

  function programarRefresco() {
    clearTimeout(timerRefresco);
    timerRefresco = setTimeout(async () => {
      const periodoPedido = periodoRef.current;
      const [rDep, rRes] = await Promise.allSettled([
        fetchJson(urlDepositos(base, tacho, 500)),
        fetchJson(urlResumen(base, tacho, periodoPedido)),
      ]);
      if (cancelado) return;
      if (rDep.status === "fulfilled") dispatch({ tipo: "REST_DEPOSITOS", datos: rDep.value, ahoraMs: Date.now() });
      if (rRes.status === "fulfilled" && periodoRef.current === periodoPedido) {
        dispatch({ tipo: "REST_RESUMEN", datos: rRes.value });
      }
    }, REFRESCO_TRAS_DEPOSITO_MS);
  }

  function programarReintento() {
    const espera = esperaReintento(intento);
    intento += 1;
    timerReintento = setTimeout(conectar, espera);
  }

  function conectar() {
    if (cancelado) return;
    dispatch({ tipo: "CONEXION", valor: intento === 0 ? "conectando" : "reconectando" });
    let nuevo;
    try {
      nuevo = new WebSocket(urlWs(base, tacho));
    } catch {
      programarReintento();
      return;
    }
    socket = nuevo;
    nuevo.onopen = () => {
      intento = 0;
      dispatch({ tipo: "CONEXION", valor: "conectado" });
      cargarTodo(); // se vuelve a sincronizar por si hubo eventos mientras no había conexión
    };
    nuevo.onmessage = (evento) => {
      let mensaje;
      try {
        mensaje = JSON.parse(evento.data);
      } catch {
        return;
      }
      dispatch({ tipo: "WS_MENSAJE", mensaje, ahoraMs: Date.now() });
      if (mensaje && mensaje.tipo === "deposito") programarRefresco();
    };
    nuevo.onclose = () => {
      if (cancelado) return;
      dispatch({ tipo: "CONEXION", valor: "reconectando" });
      programarReintento();
    };
    nuevo.onerror = () => {
      try {
        nuevo.close();
      } catch {
        // ya estaba cerrado
      }
    };
  }

  cargarTodo();
  consultarSalud();
  timerSalud = setInterval(consultarSalud, INTERVALO_SALUD_MS);
  conectar();

  return () => {
    cancelado = true;
    clearTimeout(timerReintento);
    clearTimeout(timerRefresco);
    clearInterval(timerSalud);
    recargarResumenRef.current = null;
    if (socket) {
      socket.onopen = null;
      socket.onmessage = null;
      socket.onclose = null;
      socket.onerror = null;
      try {
        socket.close();
      } catch {
        // ya estaba cerrado
      }
    }
  };
}

// Modo ?modo=sim: datos de ejemplo generados en el navegador (no usa el backend).
function iniciarSimulacion({ dispatch, periodoRef, resumenAplicadoRef, recargarResumenRef }) {
  const inicio = Date.now();
  const sim = crearSimulador(2026, inicio);
  const ini = sim.estadoInicial();
  dispatch({ tipo: "REST_ESTADO", datos: ini.estado, ahoraMs: inicio });
  dispatch({ tipo: "REST_DEPOSITOS", datos: { items: ini.depositos }, ahoraMs: inicio });
  dispatch({ tipo: "RESUMEN_LOCAL", periodo: periodoRef.current, ahoraMs: inicio });
  dispatch({ tipo: "CONEXION", valor: "simulacion" });
  resumenAplicadoRef.current = periodoRef.current;
  recargarResumenRef.current = (periodo) => {
    resumenAplicadoRef.current = periodo;
    dispatch({ tipo: "RESUMEN_LOCAL", periodo, ahoraMs: Date.now() });
  };
  const temporizador = setInterval(() => {
    const ahora = Date.now();
    for (const mensaje of sim.siguiente(ahora)) dispatch({ tipo: "WS_MENSAJE", mensaje, ahoraMs: ahora });
  }, INTERVALO_SIMULACION_MS);
  return () => {
    clearInterval(temporizador);
    recargarResumenRef.current = null;
  };
}

export function useTacho(config, periodo) {
  const [estado, dispatch] = useReducer(reducir, undefined, estadoInicial);
  const periodoRef = useRef(periodo);
  const resumenAplicadoRef = useRef(null);
  const recargarResumenRef = useRef(null);
  periodoRef.current = periodo;

  useEffect(() => {
    const refs = { config, dispatch, periodoRef, resumenAplicadoRef, recargarResumenRef };
    return config.modo === "sim" ? iniciarSimulacion(refs) : iniciarVivo(refs);
  }, [config]);

  // Al cambiar el período (Hoy / 7 días) solo se vuelve a pedir el resumen.
  useEffect(() => {
    if (resumenAplicadoRef.current === periodo) return;
    if (recargarResumenRef.current) recargarResumenRef.current(periodo);
  }, [periodo]);

  return estado;
}
