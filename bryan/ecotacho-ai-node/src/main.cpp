// EcoTacho SM — nodo de visión (ESP32-CAM). Motor de inferencia SIMULADO: publica por MQTT los eventos
// definidos en docs/contratos.md. Cuando exista el modelo de Edge Impulse, solo hay que sustituir
// siguienteCuadroSimulado() por la inferencia real; el resto (estabilidad, event_id, MQTT) se mantiene.
#include <Arduino.h>
#include <PubSubClient.h>
#include <WiFi.h>

#include "evento.h"

#if __has_include("secrets.h")
#include "secrets.h"
#else
#error "Falta include/secrets.h: copia include/secrets.example.h como include/secrets.h y completa tus datos."
#endif

// --- Temporización (sin delay(): el lazo nunca se bloquea) ----------------------------------
const unsigned long CUADRO_MS = 500;            // 2 cuadros por segundo
const unsigned long REINTENTO_WIFI_MS = 10000;
const unsigned long REINTENTO_MQTT_MS = 3000;
unsigned long ultimoCuadro = 0, ultimoWifi = 0, ultimoMqtt = 0;

// --- Red y MQTT ---------------------------------------------------------------------------------
WiFiClient red;
PubSubClient mqtt(red);
char topicEvento[64], topicEstado[64], clientId[40];

// --- Visión ----------------------------------------------------------------------------------------
eco::EstabilidadVision estabilidad;
eco::GeneradorEventId idsVision;

// Guion del simulador: cada escena dura N cuadros. Incluye un objeto de baja confianza (no_seguro).
struct Escena {
  const char* etiqueta;
  float confianza;
  uint8_t cuadros;
};
const Escena GUION[] = {
    {"VACIO", 0.97f, 4},          {"PLASTICO_PET", 0.94f, 4}, {"VACIO", 0.96f, 4},
    {"CARTON_PAPEL", 0.89f, 4},   {"VACIO", 0.96f, 4},        {"RESIDUO_ORGANICO", 0.96f, 4},
    {"VACIO", 0.96f, 4},          {"NO_IDENTIFICADO", 0.45f, 4},
};
const size_t N_ESCENAS = sizeof(GUION) / sizeof(GUION[0]);
size_t escenaActual = 0;
uint8_t cuadroEnEscena = 0;

struct Cuadro {
  const char* etiqueta;
  float confianza;
};

Cuadro siguienteCuadroSimulado() {
  const Escena& e = GUION[escenaActual];
  Cuadro c = {e.etiqueta, e.confianza};
  if (++cuadroEnEscena >= e.cuadros) {
    cuadroEnEscena = 0;
    escenaActual = (escenaActual + 1) % N_ESCENAS;
  }
  return c;
}

// QoS 0 (PubSubClient): si no hay conexión el evento se descarta y se avisa por Serial.
void publicarVision(const eco::Decision& d) {
  if (!mqtt.connected()) {
    Serial.printf("[MQTT] Sin conexión: se descarta el evento '%s' (QoS 0, no se reenvía)\n", d.clase);
    return;
  }
  char json[200];
  const char* id = idsVision.siguiente();
  int n = eco::jsonVision(json, sizeof(json), id, d.clase, d.confianza, false, millis());
  if (n < 0 || (size_t)n >= sizeof(json)) {
    Serial.println("[MQTT] JSON demasiado largo para el buffer: evento descartado");
    return;
  }
  bool ok = mqtt.publish(topicEvento, json);
  Serial.printf("[MQTT] %s %s -> %s\n", ok ? "Publicado" : "ERROR al publicar", topicEvento, json);
}

// --- Conexión no bloqueante ---------------------------------------------------------------------------
void mantenerConexion(unsigned long ahora) {
  if (WiFi.status() != WL_CONNECTED) {
    if (ahora - ultimoWifi >= REINTENTO_WIFI_MS) {
      ultimoWifi = ahora;
      Serial.println("[WiFi] Conectando...");
      WiFi.disconnect();
      WiFi.begin(ECO_WIFI_SSID, ECO_WIFI_PASS);
    }
    return;
  }
  if (!mqtt.connected() && ahora - ultimoMqtt >= REINTENTO_MQTT_MS) {
    ultimoMqtt = ahora;
    // LWT: si el nodo cae, el broker publica "offline" (retenido) en el tópico de estado.
    if (mqtt.connect(clientId, ECO_MQTT_USER, ECO_MQTT_PASS, topicEstado, 0, true, "offline")) {
      mqtt.publish(topicEstado, "online", true);
      Serial.printf("[MQTT] Conectado como %s\n", clientId);
    } else {
      Serial.printf("[MQTT] Falló la conexión (rc=%d); se reintenta\n", mqtt.state());
    }
  }
}

void setup() {
  Serial.begin(115200);
  while (!Serial && millis() < 3000) {
  }
  Serial.println("=================================================");
  Serial.println("   EcoTacho SM - Nodo de visión (motor simulado)  ");
  Serial.println("=================================================");

  snprintf(topicEvento, sizeof(topicEvento), "ecotacho/%s/vision/evento", ECO_TACHO_ID);
  snprintf(topicEstado, sizeof(topicEstado), "ecotacho/%s/estado/vision", ECO_TACHO_ID);
  snprintf(clientId, sizeof(clientId), "tacho01-vision");  // único por nodo (el de sensores es tacho01-sensores)
  idsVision.iniciar('v', esp_random());                     // nonce de arranque: evita choques tras un reinicio

  WiFi.mode(WIFI_STA);
  mqtt.setServer(ECO_MQTT_HOST, ECO_MQTT_PORT);
  mqtt.setKeepAlive(60);      // el valor por defecto de PubSubClient es 15 s
  mqtt.setBufferSize(512);    // el buffer por defecto (256 B) es chico
}

void loop() {
  unsigned long ahora = millis();
  mantenerConexion(ahora);
  if (mqtt.connected()) mqtt.loop();

  if (ahora - ultimoCuadro >= CUADRO_MS) {
    ultimoCuadro = ahora;
    Cuadro c = siguienteCuadroSimulado();
    const char* clase = eco::claseDeCuadro(c.etiqueta, c.confianza);
    eco::Decision d = estabilidad.cuadro(clase, c.confianza);
    Serial.printf("[Cuadro] %-16s %3d%% -> %s%s\n", c.etiqueta, (int)(c.confianza * 100.0f), clase,
                  d.publicar ? "  (estable: se publica)" : "");
    if (d.publicar) publicarVision(d);
  }
}
