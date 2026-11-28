#pragma once
// Lógica del nodo de sensores (HX711 + HC-SR04) SIN dependencias de Arduino, para poder probarla en la PC
// (ver extras/test_sensores.cpp). Sigue docs/contratos.md §2.2 (peso) y §2.3 (telemetría).
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace eco {

constexpr uint32_t ESTABILIDAD_MS = 2000;        // el peso debe llevar >= 2 s estable (contrato §2.2)
constexpr float UMBRAL_PROVISIONAL_KG = 0.030f;  // PLACEHOLDER: el umbral real se MIDE (comando r) y se fija (comando u)
constexpr float DISTANCIA_MIN_CM = 2.0f;         // rango útil del HC-SR04
constexpr float DISTANCIA_MAX_CM = 400.0f;

// ---------------------------------------------------------------------------------------------
// Estadística básica
// ---------------------------------------------------------------------------------------------
inline float mediana(const float* v, size_t n) {
  float t[16];
  if (n == 0) return 0.0f;
  if (n > 16) n = 16;
  for (size_t i = 0; i < n; ++i) {  // ordenamiento por inserción
    float x = v[i];
    size_t j = i;
    while (j > 0 && t[j - 1] > x) {
      t[j] = t[j - 1];
      --j;
    }
    t[j] = x;
  }
  return (n % 2) ? t[n / 2] : (t[n / 2 - 1] + t[n / 2]) / 2.0f;
}

class MediaMovil {
 public:
  explicit MediaMovil(uint8_t ventana = 5) : ventana_(ventana < 1 ? 1 : (ventana > (uint8_t)MAX ? (uint8_t)MAX : ventana)) {}
  float agregar(float x) {
    if (n_ < ventana_) {
      buf_[n_++] = x;
    } else {
      buf_[idx_] = x;
      idx_ = (uint8_t)((idx_ + 1) % ventana_);
    }
    float s = 0.0f;
    for (uint8_t i = 0; i < n_; ++i) s += buf_[i];
    return s / n_;
  }
  void reiniciar() {
    n_ = 0;
    idx_ = 0;
  }

 private:
  enum { MAX = 16 };
  uint8_t ventana_;
  uint8_t n_ = 0, idx_ = 0;
  float buf_[MAX];
};

struct Estadisticas {
  uint32_t n;
  float media, desvEst, minimo, maximo;
  float picoAPico() const { return maximo - minimo; }
};

// Media y desviación estándar sin guardar las muestras (Welford). Sirve para medir el ruido de la balanza.
class AcumuladorEstadisticas {
 public:
  void agregar(float x) {
    ++n_;
    double d = x - media_;
    media_ += d / n_;
    m2_ += d * (x - media_);
    if (n_ == 1 || x < min_) min_ = x;
    if (n_ == 1 || x > max_) max_ = x;
  }
  Estadisticas resultado() const {
    Estadisticas e;
    e.n = n_;
    e.media = (float)media_;
    e.desvEst = n_ > 1 ? (float)sqrt(m2_ / (n_ - 1)) : 0.0f;
    e.minimo = min_;
    e.maximo = max_;
    return e;
  }

 private:
  uint32_t n_ = 0;
  double media_ = 0.0, m2_ = 0.0;
  float min_ = 0.0f, max_ = 0.0f;
};

// ---------------------------------------------------------------------------------------------
// Calibración
// ---------------------------------------------------------------------------------------------
struct Calibracion {
  float factor = 0.0f;                     // cuentas del HX711 por kg (0 = sin calibrar; puede ser negativo según el cableado)
  float offsetCuentas = 0.0f;              // tara (cuentas con el tacho vacío)
  float dVacioCm = 0.0f;                   // distancia del sensor al fondo con el tacho vacío
  float dLlenoCm = 0.0f;                   // distancia con el tacho lleno
  float umbralKg = UMBRAL_PROVISIONAL_KG;  // cambio mínimo de peso que cuenta como depósito
};

// Un HX711 que no responde (DT flotante o fijo en bajo/alto, módulo sin alimentar) entrega 0 o -1 (todo ceros /
// todo unos) o los extremos del rango de 24 bits. Con una celda conectada y bien alimentada, la lectura real
// cae lejos de estos valores; ninguno de ellos es una medición.
inline bool lecturaHx711Plausible(int32_t cuentas) {
  return cuentas != 0 && cuentas != -1 && cuentas != 8388607 && cuentas != -8388608;
}

// Ruido del HX711. Un módulo bien cableado, con la celda conectada y quieto, varía unas decenas o centenas de
// cuentas entre lecturas. Una línea DT flotante, un cable suelto o una celda sin conectar dan saltos de miles o
// millones de cuentas que SÍ pasan lecturaHx711Plausible() (no son 0, -1 ni saturación). Se compara el pico a pico
// de las últimas lecturas con este límite. VALOR PROVISIONAL: no está medido con la celda real; si una balanza
// sana se marca como inestable, el monitor imprime el pico a pico real para poder ajustarlo.
constexpr float LIMITE_PICO_CUENTAS = 5000.0f;
constexpr uint8_t VENTANA_HX711 = 20;          // ~2 s a 10 muestras por segundo
constexpr uint8_t MIN_MUESTRAS_HX711 = 10;     // con menos, no se juzga
constexpr uint32_t CADUCIDAD_HX711_MS = 2000;  // sin lecturas reales en 2 s = sin lecturas

inline bool ruidoAceptable(float picoCuentas) { return isfinite(picoCuentas) && picoCuentas <= LIMITE_PICO_CUENTAS; }

class MonitorHx711 {
 public:
  enum Estado : uint8_t { SIN_LECTURAS, INESTABLE, ESTABLE };

  // Una lectura cruda ya aceptada por lecturaHx711Plausible(). El tiempo se pasa de fuera para poder probarlo.
  void agregar(float cuentas, uint32_t ahoraMs) {
    buf_[idx_] = cuentas;
    idx_ = (uint8_t)((idx_ + 1) % VENTANA_HX711);
    if (n_ < VENTANA_HX711) ++n_;
    ultima_ = ahoraMs;
    hay_ = true;
  }
  float picoAPico() const {
    if (n_ == 0) return 0.0f;
    float mn = buf_[0], mx = buf_[0];
    for (uint8_t i = 1; i < n_; ++i) {
      if (buf_[i] < mn) mn = buf_[i];
      if (buf_[i] > mx) mx = buf_[i];
    }
    return mx - mn;
  }
  Estado estado(uint32_t ahoraMs) const {
    if (!hay_ || (uint32_t)(ahoraMs - ultima_) >= CADUCIDAD_HX711_MS || n_ < MIN_MUESTRAS_HX711) return SIN_LECTURAS;
    return ruidoAceptable(picoAPico()) ? ESTABLE : INESTABLE;
  }

 private:
  float buf_[VENTANA_HX711];
  uint8_t n_ = 0, idx_ = 0;
  uint32_t ultima_ = 0;
  bool hay_ = false;
};

inline bool factorValido(float f) { return isfinite(f) && fabsf(f) > 1.0f; }

inline float cuentasAKg(float cuentas, const Calibracion& c) {
  return factorValido(c.factor) ? (cuentas - c.offsetCuentas) / c.factor : 0.0f;
}

// Con un peso patrón conocido sobre la balanza: factor = (cuentas_con_patron - tara) / kg_patron.
inline float factorDesdePatron(float cuentasConPatron, float offsetCuentas, float kgPatron) {
  return kgPatron > 0.0f ? (cuentasConPatron - offsetCuentas) / kgPatron : 0.0f;
}

// El HC-SR04 no mide bien por debajo de ~2 cm; exigimos una diferencia útil entre vacío y lleno.
inline bool distanciasValidas(float dVacio, float dLleno) {
  return isfinite(dVacio) && isfinite(dLleno) && dLleno >= DISTANCIA_MIN_CM && dVacio <= DISTANCIA_MAX_CM &&
         (dVacio - dLleno) >= 5.0f;
}

// volumen_pct = (d_vacio - d) / (d_vacio - d_lleno) * 100, limitado a 0-100 (guía técnica, sección 6)
inline float volumenPct(float dCm, float dVacio, float dLleno) {
  if (!distanciasValidas(dVacio, dLleno)) return 0.0f;
  float pct = (dVacio - dCm) / (dVacio - dLleno) * 100.0f;
  if (pct < 0.0f) return 0.0f;
  if (pct > 100.0f) return 100.0f;
  return pct;
}

// ---------------------------------------------------------------------------------------------
// Peso: publica solo cuando el valor lleva >= 2 s estable y cambió más que el umbral
// ---------------------------------------------------------------------------------------------
struct EventoPeso {
  bool hay;
  float deltaKg;  // positivo = depósito, negativo = retiro o vaciado
  float totalKg;  // peso total estable (>= 0)
};

class DetectorPeso {
 public:
  void configurar(float umbralKg, uint32_t estabilidadMs) {
    umbral_ = umbralKg;
    estab_ = estabilidadMs;
  }
  void reiniciar(float baseKg) {
    base_ = baseKg;
    n_ = 0;
    suma_ = 0.0f;
  }
  float baseKg() const { return base_; }  // último peso estable confirmado

  // Una muestra de peso ya filtrada. El tiempo se pasa de fuera para poder probarlo.
  EventoPeso muestra(float kg, uint32_t ahoraMs) {
    EventoPeso e = {false, 0.0f, 0.0f};
    float banda = umbral_ * 0.5f;
    // Si la muestra se sale de la banda alrededor de la media de la ventana (impacto, rebote, objeto
    // moviéndose), la ventana de estabilidad empieza de nuevo: nunca se publica en el instante del golpe.
    if (n_ > 0 && fabsf(kg - suma_ / n_) > banda) {
      n_ = 0;
      suma_ = 0.0f;
    }
    if (n_ == 0) desde_ = ahoraMs;
    suma_ += kg;
    ++n_;
    if ((uint32_t)(ahoraMs - desde_) < estab_) return e;

    float media = suma_ / n_;
    float nuevaBase = (fabsf(media) <= banda) ? 0.0f : media;  // cerca de cero = vacío: se ajusta a 0
    float delta = nuevaBase - base_;
    if (fabsf(delta) < umbral_) return e;
    e.hay = true;
    e.deltaKg = delta;
    e.totalKg = nuevaBase > 0.0f ? nuevaBase : 0.0f;
    base_ = nuevaBase;
    return e;
  }

 private:
  float umbral_ = UMBRAL_PROVISIONAL_KG;
  uint32_t estab_ = ESTABILIDAD_MS;
  float base_ = 0.0f;
  float suma_ = 0.0f;
  uint32_t n_ = 0;
  uint32_t desde_ = 0;
};

// ---------------------------------------------------------------------------------------------
// Distancia -> volumen: mediana de 5 muestras + media móvil de 3 medianas (muestreo a 2 Hz)
// ---------------------------------------------------------------------------------------------
class FiltroDistancia {
 public:
  static bool lecturaValida(float cm) { return isfinite(cm) && cm >= DISTANCIA_MIN_CM && cm <= DISTANCIA_MAX_CM; }

  void agregar(float cm) {
    if (!lecturaValida(cm)) {  // sin eco, fuera de rango o NaN: no se inventa un valor
      if (invalidas_ < 65535) ++invalidas_;
      return;
    }
    invalidas_ = 0;
    buf_[idx_] = cm;
    idx_ = (uint8_t)((idx_ + 1) % 5);
    if (n_ < 5) ++n_;
    valor_ = suave_.agregar(mediana(buf_, n_));
    hay_ = true;
  }
  // Hay dato y el sensor no lleva demasiadas lecturas inválidas seguidas (10 = 5 s a 2 Hz).
  bool utilizable(uint16_t maxInvalidas = 10) const { return hay_ && invalidas_ < maxInvalidas; }
  float cm() const { return valor_; }
  uint16_t invalidasSeguidas() const { return invalidas_; }

 private:
  float buf_[5];
  uint8_t n_ = 0, idx_ = 0;
  MediaMovil suave_{3};
  uint16_t invalidas_ = 0;
  float valor_ = 0.0f;
  bool hay_ = false;
};

// ---------------------------------------------------------------------------------------------
// event_id y JSON (idénticos al contrato; mismo formato que el nodo de visión)
// ---------------------------------------------------------------------------------------------
// event_id = prefijo + "-" + nonce hexadecimal de arranque + "-" + contador de 6 dígitos, p. ej. p-91c2-000087.
class GeneradorEventId {
 public:
  void iniciar(char prefijo, uint32_t nonceAleatorio) {
    prefijo_ = prefijo;
    nonce_ = nonceAleatorio & 0xFFFF;  // 4 caracteres hexadecimales
    n_ = 0;
  }
  const char* siguiente() {
    n_ = (n_ % 999999UL) + 1UL;  // 1..999999
    snprintf(buf_, sizeof(buf_), "%c-%04x-%06lu", prefijo_, (unsigned)nonce_, (unsigned long)n_);
    return buf_;
  }

 private:
  char prefijo_ = 'p';
  uint32_t nonce_ = 0;
  unsigned long n_ = 0;
  char buf_[24] = "";
};

// Devuelven lo mismo que snprintf: si el resultado es >= n, el buffer quedó corto.
inline int jsonPeso(char* buf, size_t n, const char* eventId, float deltaKg, float totalKg, uint32_t uptimeMs) {
  if (!(totalKg > 0.0f)) totalKg = 0.0f;  // el contrato exige peso_total_kg >= 0 (y evita "-0.000")
  return snprintf(buf, n, "{\"event_id\":\"%s\",\"delta_kg\":%.3f,\"peso_total_kg\":%.3f,\"uptime_ms\":%lu}", eventId,
                  (double)deltaKg, (double)totalKg, (unsigned long)uptimeMs);
}

inline int jsonTelemetria(char* buf, size_t n, float volumenPct, float pesoTotalKg, uint32_t uptimeMs) {
  if (!(volumenPct > 0.0f)) volumenPct = 0.0f;
  if (volumenPct > 100.0f) volumenPct = 100.0f;
  if (!(pesoTotalKg > 0.0f)) pesoTotalKg = 0.0f;
  return snprintf(buf, n, "{\"volumen_pct\":%.1f,\"peso_total_kg\":%.3f,\"uptime_ms\":%lu}", (double)volumenPct,
                  (double)pesoTotalKg, (unsigned long)uptimeMs);
}

// ---------------------------------------------------------------------------------------------
// Plan B: clasificación manual con 3 pulsadores (docs/plan-b-botones.md)
// Publica en ecotacho/{id}/vision/evento con fuente "manual" y confianza null (docs/contratos.md §2.1).
// ---------------------------------------------------------------------------------------------
constexpr uint8_t N_BOTONES_MANUAL = 3;
constexpr uint32_t REBOTE_MS = 40;           // el contacto debe llevar 40 ms estable
constexpr uint32_t BLOQUEO_MANUAL_MS = 400;  // tras un evento se ignoran pulsaciones durante 400 ms

inline const char* claseManual(uint8_t i) {
  static const char* const nombres[N_BOTONES_MANUAL] = {"plastico", "papel_carton", "otros"};
  return i < N_BOTONES_MANUAL ? nombres[i] : nullptr;
}

// event_id lo pone GeneradorEventId con prefijo 'v'; confianza es null porque no hay modelo que la mida.
inline int jsonVisionManual(char* buf, size_t n, const char* eventId, const char* clase, uint32_t uptimeMs) {
  return snprintf(buf, n, "{\"event_id\":\"%s\",\"clase\":\"%s\",\"confianza\":null,\"fuente\":\"manual\",\"uptime_ms\":%lu}",
                  eventId, clase, (unsigned long)uptimeMs);
}

// Antirrebote y detección de flanco. pulsado[i] = true si el pin i está en bajo (INPUT_PULLUP). El tiempo se pasa de fuera.
class BotonesManual {
 public:
  // Fija el estado inicial: un botón ya mantenido al arrancar (o un pin en corto) no cuenta como pulsación.
  void reiniciar(const bool* pulsado) {
    for (uint8_t i = 0; i < N_BOTONES_MANUAL; ++i) {
      crudo_[i] = estable_[i] = pulsado[i];
      cambio_[i] = 0;
    }
    hayUltimo_ = false;
  }
  // Devuelve el índice del botón recién pulsado, o -1. Una pulsación = un solo evento aunque se mantenga.
  int actualizar(const bool* pulsado, uint32_t ahoraMs) {
    int nuevo = -1;
    for (uint8_t i = 0; i < N_BOTONES_MANUAL; ++i) {
      if (pulsado[i] != crudo_[i]) {
        crudo_[i] = pulsado[i];
        cambio_[i] = ahoraMs;
      } else if (pulsado[i] != estable_[i] && (uint32_t)(ahoraMs - cambio_[i]) >= REBOTE_MS) {
        estable_[i] = pulsado[i];
        bool libre = !hayUltimo_ || (uint32_t)(ahoraMs - ultimo_) >= BLOQUEO_MANUAL_MS;
        if (estable_[i] && nuevo < 0 && libre) nuevo = (int)i;  // flanco de bajada: si hay dos a la vez, gana el de menor índice
      }
    }
    if (nuevo >= 0) {
      ultimo_ = ahoraMs;
      hayUltimo_ = true;
    }
    return nuevo;
  }

 private:
  bool crudo_[N_BOTONES_MANUAL] = {false, false, false};
  bool estable_[N_BOTONES_MANUAL] = {false, false, false};
  uint32_t cambio_[N_BOTONES_MANUAL] = {0, 0, 0};
  uint32_t ultimo_ = 0;
  bool hayUltimo_ = false;
};

// ---------------------------------------------------------------------------------------------
// Comandos por el monitor serial (calibración)
// ---------------------------------------------------------------------------------------------
enum Cmd : uint8_t {
  CMD_NINGUNO,        // línea vacía
  CMD_AYUDA,          // h
  CMD_ESTADO,         // p
  CMD_TARA,           // t
  CMD_CALIBRAR_PESO,  // c <kg>
  CMD_DIST_VACIO,     // v
  CMD_DIST_LLENO,     // l
  CMD_RUIDO,          // r
  CMD_UMBRAL,         // u <kg>
  CMD_BORRAR,         // x
  CMD_CLASE_MANUAL,   // 1, 2 o 3: Plan B sin botones (valor = índice 0, 1, 2)
  CMD_INVALIDO
};

struct Comando {
  Cmd cmd;
  float valor;
};

inline Comando parsearComando(const char* linea) {
  Comando c = {CMD_NINGUNO, 0.0f};
  if (linea == nullptr) return c;
  while (*linea == ' ' || *linea == '\t') ++linea;
  if (*linea == '\0' || *linea == '\r' || *linea == '\n') return c;
  char k = *linea;
  if (k >= 'A' && k <= 'Z') k = (char)(k - 'A' + 'a');
  const char* resto = linea + 1;

  if (k == 'c' || k == 'u') {  // estos llevan un valor positivo: "c 0.500", "u 0.03"
    char* fin = nullptr;
    float v = strtof(resto, &fin);
    bool conValor = fin != resto && isfinite(v) && v > 0.0f;
    while (conValor && (*fin == ' ' || *fin == '\t' || *fin == '\r' || *fin == '\n')) ++fin;
    if (!conValor || *fin != '\0') {
      c.cmd = CMD_INVALIDO;
      return c;
    }
    c.cmd = (k == 'c') ? CMD_CALIBRAR_PESO : CMD_UMBRAL;
    c.valor = v;
    return c;
  }

  while (*resto == ' ' || *resto == '\t' || *resto == '\r' || *resto == '\n') ++resto;
  if (*resto != '\0') {  // "tara" o "t 5" no son comandos válidos: una sola letra
    c.cmd = CMD_INVALIDO;
    return c;
  }
  switch (k) {
    case 'h':
    case '?': c.cmd = CMD_AYUDA; break;
    case 'p': c.cmd = CMD_ESTADO; break;
    case 't': c.cmd = CMD_TARA; break;
    case 'v': c.cmd = CMD_DIST_VACIO; break;
    case 'l': c.cmd = CMD_DIST_LLENO; break;
    case 'r': c.cmd = CMD_RUIDO; break;
    case 'x': c.cmd = CMD_BORRAR; break;
    case '1': c.cmd = CMD_CLASE_MANUAL; c.valor = 0.0f; break;  // plástico
    case '2': c.cmd = CMD_CLASE_MANUAL; c.valor = 1.0f; break;  // papel/cartón
    case '3': c.cmd = CMD_CLASE_MANUAL; c.valor = 2.0f; break;  // otros
    default: c.cmd = CMD_INVALIDO; break;
  }
  return c;
}

}  // namespace eco
