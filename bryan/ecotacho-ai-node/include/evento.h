#pragma once
// Lógica del nodo de visión SIN dependencias de Arduino, para poder probarla en la PC
// (ver extras/test_evento.cpp). Sigue docs/contratos.md §2.1.
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace eco {

constexpr float UMBRAL_CONFIANZA = 0.70f;  // por debajo se publica "no_seguro"
constexpr uint8_t CUADROS_ESTABLES = 3;    // cuadros seguidos con la misma clase antes de publicar

constexpr const char* VACIO = "vacio";
constexpr const char* PLASTICO = "plastico";
constexpr const char* PAPEL_CARTON = "papel_carton";
constexpr const char* OTROS = "otros";
constexpr const char* NO_SEGURO = "no_seguro";

inline char minuscula(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c; }

// ¿La etiqueta empieza con el prefijo (sin distinguir mayúsculas)?
inline bool empieza(const char* texto, const char* prefijo) {
  while (*prefijo) {
    if (minuscula(*texto) != *prefijo) return false;  // también corta si el texto se acabó
    ++texto;
    ++prefijo;
  }
  return true;
}

// Etiqueta del modelo (Edge Impulse) -> clase del contrato. Lo que no se reconoce (vidrio, metal,
// orgánico...) se agrupa en "otros"; el orgánico es clase propia solo en el Nivel 3.
inline const char* claseDeEtiqueta(const char* etiqueta) {
  if (etiqueta == nullptr) return OTROS;
  if (empieza(etiqueta, "vacio")) return VACIO;
  if (empieza(etiqueta, "plastico")) return PLASTICO;
  if (empieza(etiqueta, "papel") || empieza(etiqueta, "carton")) return PAPEL_CARTON;
  if (empieza(etiqueta, "no_identificado") || empieza(etiqueta, "no_seguro")) return NO_SEGURO;
  return OTROS;
}

// Clase que se atribuye a UN cuadro: con confianza < 0.70 es "no_seguro" (sea cual sea la clase).
inline const char* claseDeCuadro(const char* etiqueta, float confianza) {
  const char* clase = claseDeEtiqueta(etiqueta);
  if (strcmp(clase, NO_SEGURO) == 0 || confianza < UMBRAL_CONFIANZA) return NO_SEGURO;
  return clase;
}

struct Decision {
  bool publicar;
  const char* clase;  // una de las constantes de arriba
  float confianza;    // promedio de los cuadros de la racha
};

// Regla de publicación (contrato §2.1): una clase se publica solo tras >= 3 cuadros seguidos con la
// misma clase y DESPUÉS de un "vacio" estable; un solo evento por objeto (no se publica otro hasta
// volver a ver "vacio"). El propio "vacio" se publica una vez cuando se vuelve estable.
class EstabilidadVision {
 public:
  Decision cuadro(const char* clase, float confianza) {
    Decision d = {false, clase, 0.0f};
    if (strcmp(ultima_, clase) == 0) {
      ++racha_;
      suma_ += confianza;
    } else {
      strncpy(ultima_, clase, sizeof(ultima_) - 1);
      ultima_[sizeof(ultima_) - 1] = '\0';
      racha_ = 1;
      suma_ = confianza;
    }
    if (racha_ < CUADROS_ESTABLES) return d;
    d.confianza = suma_ / (float)racha_;
    if (strcmp(clase, VACIO) == 0) {
      armado_ = true;
      if (!vacioPublicado_) {
        vacioPublicado_ = true;
        d.publicar = true;
      }
    } else {
      vacioPublicado_ = false;
      if (armado_) {
        armado_ = false;
        d.publicar = true;
      }
    }
    return d;
  }

 private:
  char ultima_[16] = "";
  uint8_t racha_ = 0;
  float suma_ = 0.0f;
  bool armado_ = false;         // se vio un "vacio" estable: se puede publicar un objeto
  bool vacioPublicado_ = false; // ya se publicó el "vacio" actual
};

// event_id = prefijo + "-" + nonce hexadecimal de arranque + "-" + contador de 6 dígitos, p. ej. v-3fa9-000123.
// El nonce cambia en cada arranque: tras un reinicio el contador vuelve a 1 sin chocar con eventos viejos.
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
  char prefijo_ = 'v';
  uint32_t nonce_ = 0;
  unsigned long n_ = 0;
  char buf_[24] = "";
};

// JSON de vision/evento. Devuelve lo que devuelve snprintf: si es >= n, el buffer quedó corto.
inline int jsonVision(char* buf, size_t n, const char* eventId, const char* clase, float confianza,
                      bool manual, uint32_t uptimeMs) {
  if (manual) {
    return snprintf(buf, n,
                    "{\"event_id\":\"%s\",\"clase\":\"%s\",\"confianza\":null,\"fuente\":\"manual\",\"uptime_ms\":%lu}",
                    eventId, clase, (unsigned long)uptimeMs);
  }
  if (confianza < 0.0f) confianza = 0.0f;
  if (confianza > 1.0f) confianza = 1.0f;
  return snprintf(buf, n,
                  "{\"event_id\":\"%s\",\"clase\":\"%s\",\"confianza\":%.2f,\"fuente\":\"ia\",\"uptime_ms\":%lu}",
                  eventId, clase, (double)confianza, (unsigned long)uptimeMs);
}

}  // namespace eco
