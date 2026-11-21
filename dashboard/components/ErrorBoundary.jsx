"use client";

import { Component } from "react";

// Aísla los fallos: si un panel lanza un error, el resto del tablero sigue funcionando.
export default class ErrorBoundary extends Component {
  constructor(props) {
    super(props);
    this.state = { error: null };
  }

  static getDerivedStateFromError(error) {
    return { error };
  }

  componentDidCatch(error, info) {
    console.error(`[EcoTacho] error en el panel "${this.props.nombre}":`, error, info && info.componentStack);
  }

  render() {
    if (this.state.error) {
      return (
        <div className="panel-error" role="alert">
          <p>Este panel no pudo mostrarse.</p>
          <button type="button" className="boton" onClick={() => this.setState({ error: null })}>
            Reintentar
          </button>
        </div>
      );
    }
    return this.props.children;
  }
}
