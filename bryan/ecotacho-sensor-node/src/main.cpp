// EcoTacho SM — nodo de sensores (ESP32): balanza HX711 + nivel HC-SR04.
// Publica por MQTT, según docs/contratos.md:
//   ecotacho/{id}/peso/evento   cuando el peso lleva >= 2 s estable y cambió más que el umbral
//   ecotacho/{id}/telemetria    volumen y peso, cada 5 s
//   ecotacho/{id}/estado/sensores   online / offline (LWT, retenido)
// La lógica (filtros, estabilidad, JSON, comandos) está en include/sensores.h y se prueba en la PC.
// Este archivo solo conecta esa lógica con el hardware. LEE README.md: el nodo NO publica hasta calibrarlo.
#include <Arduino.h>
#include <HX711.h>
#include <Preferences.h>
#include <PubSubClient.h>
#include <WiFi.h>

#include "sensores.h"

#if __has_include("secrets.h")
#include "secrets.h"
#else
#error "Falta include/secrets.h: copia include/secrets.example.h como include/secrets.h y completa tus datos."
#endif

// --- Pines (guía técnica, sección 4) ------------------------------------------------------------
const uint8_t PIN_HX_DT = 32;   // HX711 DT   (el HX711 se alimenta a 3.3 V)
const uint8_t PIN_HX_SCK = 33;  // HX711 SCK
const uint8_t PIN_TRIG = 25;    // HC-SR04 TRIG
const uint8_t PIN_ECHO = 26;    // HC-SR04 ECHO: SIEMPRE por divisor 1 kΩ en serie + 2 kΩ a GND (el sensor saca 5 V)
const uint8_t PIN_LED = 27;     // LED de estado: fijo = conectado a MQTT, parpadeo = sin conexión

// --- Plan B: clasificación manual con 3 pulsadores (docs/plan-b-botones.md) ---------------------------------------------
// 1 = activo (por defecto). Sin pulsadores conectados no hace nada: INPUT_PULLUP los mantiene en alto.
// Ponlo en 0 cuando la ESP32-CAM clasifique, o define ECO_PLAN_B_BOTONES=0 en build_flags de platformio.ini.
#ifndef ECO_PLAN_B_BOTONES
#define ECO_PLAN_B_BOTONES 1
#endif
#if ECO_PLAN_B_BOTONES
// Cada pulsador une el pin a GND: 18 = plástico, 19 = papel/cartón, 21 = otros.
const uint8_t PINES_BOTONES[eco::N_BOTONES_MANUAL] = {18, 19, 21};
#endif

// --- Temporización (sin delay() en el lazo principal) ---------------------------------------------------
const uint32_t DISTANCIA_MS = 500;    // muestreo del HC-SR04 a 2 Hz
const uint32_t TELEMETRIA_MS = 5000;  // contrato §2.3
const uint32_t REINTENTO_WIFI_MS = 10000;
const uint32_t REINTENTO_MQTT_MS = 3000;
const uint32_t SILENCIO_CALIBRACION_MS = 30000;  // tras calibrar no se publican eventos de peso (el patrón se retira)
uint32_t ultimaDistancia = 0, ultimaTelemetria = 0, ultimoWifi = 0, ultimoMqtt = 0;
uint32_t ultimoAviso = 0;
// Ventana de silencio tras calibrar: bandera + resta SIN signo, para que siga bien cuando millis() da la vuelta (49 días).
bool silencioActivo = false;
uint32_t silencioDesde = 0;
void iniciarSilencio() {
  silencioActivo = true;
  silencioDesde = millis();
}
bool enSilencio(uint32_t ahora) { return silencioActivo && (uint32_t)(ahora - silencioDesde) < SILENCIO_CALIBRACION_MS; }

// --- Objetos --------------------------------------------------------------------------------------------------
WiFiClient red;
PubSubClient mqtt(red);
HX711 balanza;
Preferences prefs;
char topicPeso[64], topicTelemetria[64], topicEstado[64], clientId[40];

eco::Calibracion cal;
eco::DetectorPeso detector;
eco::MediaMovil mediaPeso(5);  // media móvil de 5 muestras (a 10 SPS ≈ 0,5 s)
eco::FiltroDistancia filtroDist;
eco::MonitorHx711 monitorHx;  // ruido de las últimas lecturas reales del HX711
eco::GeneradorEventId idsPeso;
#if ECO_PLAN_B_BOTONES
eco::GeneradorEventId idsVision;  // eventos manuales: prefijo v-, con su propio nonce de arranque
eco::BotonesManual botones;
char topicVision[64];
#endif
float ultimoCuentas = 0.0f, ultimoKg = 0.0f;
uint32_t ultimaLecturaHx = 0, ultimoAvisoHx = 0, ultimoAvisoRuido = 0;  // última lectura REAL del HX711 (no 0 / -1 / saturada)
bool hxVisto = false;

bool pesoCalibrado() { return eco::factorValido(cal.factor); }
bool distanciaCalibrada() { return eco::distanciasValidas(cal.dVacioCm, cal.dLlenoCm); }

// --- Calibración guardada en la memoria flash (NVS): sobrevive a los reinicios -------------------------------------
void cargarCalibracion() {
  prefs.begin("ecotacho", false);
  // isKey antes de leer: en el primer arranque las claves no existen y getFloat llenaría el monitor de errores NOT_FOUND.
  cal.factor = prefs.isKey("factor") ? prefs.getFloat("factor", 0.0f) : 0.0f;
  cal.dVacioCm = prefs.isKey("dvacio") ? prefs.getFloat("dvacio", 0.0f) : 0.0f;
  cal.dLlenoCm = prefs.isKey("dlleno") ? prefs.getFloat("dlleno", 0.0f) : 0.0f;
  cal.umbralKg = prefs.isKey("umbral") ? prefs.getFloat("umbral", eco::UMBRAL_PROVISIONAL_KG) : eco::UMBRAL_PROVISIONAL_KG;
  prefs.end();
  if (!(cal.umbralKg > 0.0f)) cal.umbralKg = eco::UMBRAL_PROVISIONAL_KG;
}

void guardarFloat(const char* clave, float valor) {
  prefs.begin("ecotacho", false);
  prefs.putFloat(clave, valor);
  prefs.end();
}

// --- Lecturas ------------------------------------------------------------------------------------------------------------
// Promedia n lecturas crudas REALES del HX711; NAN si no responde (cables, alimentación). Las lecturas imposibles
// (0, -1, saturación) no cuentan: un HX711 desconectado no puede salir como «tara hecha, 0 cuentas».
// Si se pasa picoOut, devuelve el pico a pico (máx - mín) de esas lecturas para juzgar el ruido.
float promediarCuentas(uint8_t n, uint32_t timeoutMs, float* picoOut = nullptr) {
  float suma = 0.0f, mn = 0.0f, mx = 0.0f;
  uint8_t k = 0;
  uint32_t t0 = millis();
  while (k < n && millis() - t0 < timeoutMs) {
    if (balanza.is_ready()) {
      long crudo = balanza.read();
      if (eco::lecturaHx711Plausible((int32_t)crudo)) {
        float v = (float)crudo;
        suma += v;
        if (k == 0 || v < mn) mn = v;
        if (k == 0 || v > mx) mx = v;
        ++k;
      } else {
        delay(5);
      }
    } else {
      delay(5);
    }
  }
  if (picoOut) *picoOut = mx - mn;
  return k == n ? suma / n : NAN;
}

void avisarInestable(float pico) {
  Serial.printf("[Balanza] HX711 INESTABLE: las lecturas varían %.0f cuentas (límite %.0f). ", pico, eco::LIMITE_PICO_CUENTAS);
  Serial.println("Cable suelto, DT/SCK/GND/3.3 V mal conectados o celda sin conectar (E+, E-, A+, A-). No se usa.");
}

// Distancia en cm con el HC-SR04; -1 si no hay eco. Velocidad del sonido a ~20 °C (sin compensar temperatura).
float medirDistanciaCm() {
  digitalWrite(PIN_TRIG, LOW);
  delayMicroseconds(2);
  digitalWrite(PIN_TRIG, HIGH);
  delayMicroseconds(10);
  digitalWrite(PIN_TRIG, LOW);
  unsigned long us = pulseIn(PIN_ECHO, HIGH, 30000UL);  // 30 ms ≈ 5 m
  if (us == 0) return -1.0f;
  return (float)us * 0.0343f / 2.0f;
}

// Mediana de n medidas válidas (para calibrar d_vacio / d_lleno); NAN si menos de la mitad son válidas.
float medirDistanciaMediana(uint8_t n) {
  float v[16];
  uint8_t validas = 0;
  if (n > 16) n = 16;
  for (uint8_t i = 0; i < n; ++i) {
    float d = medirDistanciaCm();
    if (eco::FiltroDistancia::lecturaValida(d)) v[validas++] = d;
    delay(80);  // el HC-SR04 necesita >= 60 ms entre disparos
  }
  return validas >= (n + 1) / 2 ? eco::mediana(v, validas) : NAN;
}

bool tararAhora() {
  float pico = 0.0f;
  float prom = promediarCuentas(20, 4000, &pico);  // 20 muestras a 10 SPS ≈ 2 s
  if (!isfinite(prom)) {
    Serial.println("[Balanza] El HX711 no responde: revisa DT/SCK, la alimentación de 3.3 V y los cables.");
    return false;
  }
  if (!eco::ruidoAceptable(pico)) {  // lecturas «válidas» pero saltando: no es una tara, es ruido
    avisarInestable(pico);
    Serial.println("[Balanza] Tara NO hecha.");
    return false;
  }
  cal.offsetCuentas = prom;
  detector.reiniciar(0.0f);
  mediaPeso.reiniciar();
  Serial.printf("[Balanza] Tara hecha: %.0f cuentas (el tacho debe estar VACÍO).\n", prom);
  return true;
}

// --- Comandos por serial ----------------------------------------------------------------------------------------------
void imprimirAyuda() {
  Serial.println("Comandos (una letra, Enter):");
  Serial.println("  p        estado y lecturas actuales");
  Serial.println("  t        tara con el tacho vacío");
  Serial.println("  c <kg>   calibra la escala con un peso patrón sobre la balanza, p. ej. c 0.500");
  Serial.println("  r        mide el ruido de la balanza (10 s, vacía y quieta) y sugiere un umbral");
  Serial.println("  u <kg>   fija el umbral de depósito, p. ej. u 0.03");
  Serial.println("  v        guarda la distancia actual como tacho VACÍO");
  Serial.println("  l        guarda la distancia actual como tacho LLENO");
  Serial.println("  x        borra la calibración guardada");
#if ECO_PLAN_B_BOTONES
  Serial.println("  1 / 2 / 3  Plan B sin botones: publica plástico / papel_carton / otros (fuente manual)");
#endif
}

void imprimirEstado() {
  Serial.println("---- Estado ----");
  Serial.printf("WiFi: %s | MQTT: %s | id %s\n", WiFi.status() == WL_CONNECTED ? "conectado" : "SIN conexión",
                mqtt.connected() ? "conectado" : "SIN conexión", ECO_TACHO_ID);
  switch (monitorHx.estado(millis())) {
    case eco::MonitorHx711::ESTABLE:
      Serial.printf("HX711: responde y estable (pico a pico %.0f cuentas en ~2 s; límite %.0f)\n", monitorHx.picoAPico(),
                    eco::LIMITE_PICO_CUENTAS);
      break;
    case eco::MonitorHx711::INESTABLE:
      Serial.printf("HX711: INESTABLE (pico a pico %.0f cuentas en ~2 s; límite %.0f): cable suelto o celda sin conectar\n",
                    monitorHx.picoAPico(), eco::LIMITE_PICO_CUENTAS);
      break;
    default:
      Serial.println("HX711: SIN lecturas válidas (revisa DT, SCK, 3.3 V y la celda)");
      break;
  }
  Serial.printf("Balanza: %s | factor %.2f | tara %.0f | umbral %.3f kg%s\n",
                pesoCalibrado() ? "calibrada" : "SIN CALIBRAR (usa t y c)", cal.factor, cal.offsetCuentas, cal.umbralKg,
                cal.umbralKg == eco::UMBRAL_PROVISIONAL_KG ? " (PROVISIONAL: mídelo con r)" : "");
  Serial.printf("  cuentas %.0f | peso %.3f kg | peso estable %.3f kg\n", ultimoCuentas, ultimoKg, detector.baseKg());
  Serial.printf("Nivel: %s | d_vacio %.1f cm | d_lleno %.1f cm\n",
                distanciaCalibrada() ? "calibrado" : "SIN CALIBRAR (usa v y l)", cal.dVacioCm, cal.dLlenoCm);
  if (filtroDist.utilizable()) {
    Serial.printf("  distancia %.1f cm -> volumen %.1f %%\n", filtroDist.cm(),
                  eco::volumenPct(filtroDist.cm(), cal.dVacioCm, cal.dLlenoCm));
  } else {
    Serial.printf("  HC-SR04 sin lecturas válidas (%u seguidas inválidas): revisa el cableado y el divisor de ECHO.\n",
                  (unsigned)filtroDist.invalidasSeguidas());
  }
}

#if ECO_PLAN_B_BOTONES
void publicarClaseManual(uint8_t idx);  // definida más abajo, junto a publicarPeso
#endif

void ejecutarComando(const eco::Comando& c) {
  switch (c.cmd) {
    case eco::CMD_NINGUNO: break;
    case eco::CMD_AYUDA: imprimirAyuda(); break;
    case eco::CMD_ESTADO: imprimirEstado(); break;
    case eco::CMD_TARA:
      if (tararAhora()) iniciarSilencio();
      break;
    case eco::CMD_CALIBRAR_PESO: {
      float pico = 0.0f;
      float prom = promediarCuentas(20, 4000, &pico);
      if (!isfinite(prom)) {
        Serial.println("[Balanza] El HX711 no responde.");
        break;
      }
      if (!eco::ruidoAceptable(pico)) {
        avisarInestable(pico);
        Serial.println("[Balanza] Calibración NO hecha.");
        break;
      }
      float f = eco::factorDesdePatron(prom, cal.offsetCuentas, c.valor);
      if (!eco::factorValido(f)) {
        Serial.println("[Balanza] Factor inválido: ¿está el peso patrón sobre la balanza y la tara se hizo antes, sin nada encima?");
        break;
      }
      cal.factor = f;
      guardarFloat("factor", f);
      detector.reiniciar(c.valor);  // el patrón sigue encima
      mediaPeso.reiniciar();
      iniciarSilencio();
      Serial.printf("[Balanza] Calibrada: %.2f cuentas/kg. Retira el patrón (30 s sin publicar eventos de peso).\n", f);
      break;
    }
    case eco::CMD_RUIDO: {
      if (!pesoCalibrado()) {
        Serial.println("[Ruido] Calibra primero la escala (t y c).");
        break;
      }
      Serial.println("[Ruido] Midiendo 10 s: no toques ni muevas nada, balanza vacía...");
      eco::AcumuladorEstadisticas acc;
      uint32_t t0 = millis();
      while (millis() - t0 < 10000) {
        if (balanza.is_ready()) {
          long crudo = balanza.read();
          if (eco::lecturaHx711Plausible((int32_t)crudo)) acc.agregar(eco::cuentasAKg((float)crudo, cal));
        } else {
          delay(2);
        }
      }
      eco::Estadisticas e = acc.resultado();
      if (e.n < 20) {
        Serial.printf("[Ruido] Solo %lu lecturas válidas en 10 s: el HX711 no responde bien. Revisa el cableado.\n", (unsigned long)e.n);
        break;
      }
      // Regla práctica (mía, no del contrato): 3 veces el pico a pico, redondeado hacia arriba a 5 g.
      float sugerido = ceilf(3.0f * e.picoAPico() / 0.005f) * 0.005f;
      if (sugerido < 0.010f) sugerido = 0.010f;
      Serial.printf("[Ruido] n=%lu media=%.4f kg desv=%.4f kg pico a pico=%.4f kg\n", (unsigned long)e.n, e.media,
                    e.desvEst, e.picoAPico());
      Serial.printf("[Ruido] Umbral sugerido: %.3f kg. Verifícalo con un objeto liviano real y fíjalo con: u %.3f\n",
                    sugerido, sugerido);
      break;
    }
    case eco::CMD_UMBRAL:
      cal.umbralKg = c.valor;
      detector.configurar(cal.umbralKg, eco::ESTABILIDAD_MS);
      guardarFloat("umbral", cal.umbralKg);
      Serial.printf("[Balanza] Umbral de depósito: %.3f kg.\n", cal.umbralKg);
      break;
    case eco::CMD_DIST_VACIO:
    case eco::CMD_DIST_LLENO: {
      bool vacio = c.cmd == eco::CMD_DIST_VACIO;
      float d = medirDistanciaMediana(9);
      if (!isfinite(d)) {
        Serial.println("[Nivel] Sin lecturas válidas del HC-SR04: revisa el cableado y el divisor de ECHO.");
        break;
      }
      (vacio ? cal.dVacioCm : cal.dLlenoCm) = d;
      guardarFloat(vacio ? "dvacio" : "dlleno", d);
      Serial.printf("[Nivel] %s = %.1f cm guardado.\n", vacio ? "d_vacio" : "d_lleno", d);
      if (distanciaCalibrada()) Serial.println("[Nivel] Calibración de nivel completa.");
      else Serial.println("[Nivel] Falta la otra distancia, o la diferencia es menor a 5 cm / d_lleno menor a 2 cm.");
      break;
    }
    case eco::CMD_BORRAR:
      prefs.begin("ecotacho", false);
      prefs.clear();
      prefs.end();
      cal = eco::Calibracion();
      detector.configurar(cal.umbralKg, eco::ESTABILIDAD_MS);
      Serial.println("[Calib] Calibración guardada borrada.");
      break;
    case eco::CMD_CLASE_MANUAL:
#if ECO_PLAN_B_BOTONES
      publicarClaseManual((uint8_t)c.valor);
#else
      Serial.println("[PlanB] Desactivado (ECO_PLAN_B_BOTONES = 0).");
#endif
      break;
    case eco::CMD_INVALIDO:
    default: Serial.println("Comando no válido. Escribe h para ver la ayuda."); break;
  }
}

void atenderSerial() {
  static char linea[32];
  static uint8_t n = 0;
  while (Serial.available()) {
    char ch = (char)Serial.read();
    if (ch == '\n' || ch == '\r') {
      if (n > 0) {
        linea[n] = '\0';
        n = 0;
        ejecutarComando(eco::parsearComando(linea));
      }
    } else if (n < sizeof(linea) - 1) {
      linea[n++] = ch;
    }
  }
}

// --- Publicación (QoS 0: si no hay conexión el mensaje se descarta y se avisa) --------------------------------------------
void publicarPeso(const eco::EventoPeso& ev) {
  if (!mqtt.connected()) {
    Serial.printf("[MQTT] Sin conexión: se descarta el evento de peso (%+.3f kg, QoS 0, no se reenvía)\n", ev.deltaKg);
    return;
  }
  char json[160];
  int n = eco::jsonPeso(json, sizeof(json), idsPeso.siguiente(), ev.deltaKg, ev.totalKg, millis());
  if (n < 0 || (size_t)n >= sizeof(json)) {
    Serial.println("[MQTT] JSON de peso demasiado largo: evento descartado");
    return;
  }
  bool ok = mqtt.publish(topicPeso, json);
  Serial.printf("[MQTT] %s %s -> %s\n", ok ? "Publicado" : "ERROR al publicar", topicPeso, json);
}

#if ECO_PLAN_B_BOTONES
// Plan B: la clase la elige una persona (fuente "manual", confianza null). Mismo tópico que la visión por IA.
void publicarClaseManual(uint8_t idx) {
  const char* clase = eco::claseManual(idx);
  if (clase == nullptr) return;
  if (!mqtt.connected()) {
    Serial.printf("[PlanB] Sin conexión: se descarta la clase manual '%s' (QoS 0, no se reenvía)\n", clase);
    return;
  }
  char json[160];
  int n = eco::jsonVisionManual(json, sizeof(json), idsVision.siguiente(), clase, millis());
  if (n < 0 || (size_t)n >= sizeof(json)) {
    Serial.println("[PlanB] JSON demasiado largo: evento descartado");
    return;
  }
  bool ok = mqtt.publish(topicVision, json);
  Serial.printf("[PlanB] %s %s -> %s\n", ok ? "Publicado" : "ERROR al publicar", topicVision, json);
}
#endif

void publicarTelemetria() {
  if (!pesoCalibrado() || !distanciaCalibrada()) {
    if (millis() - ultimoAviso >= 30000) {  // no se inventan datos: sin calibrar no hay telemetría
      ultimoAviso = millis();
      Serial.printf("[Calib] Sin telemetría: falta calibrar %s%s%s. Escribe h para ver los comandos.\n",
                    pesoCalibrado() ? "" : "la balanza (t, c)", (!pesoCalibrado() && !distanciaCalibrada()) ? " y " : "",
                    distanciaCalibrada() ? "" : "el nivel (v, l)");
    }
    return;
  }
  if (!filtroDist.utilizable()) {
    Serial.println("[Nivel] HC-SR04 sin lecturas válidas: no se publica telemetría (el dashboard avisará de datos obsoletos).");
    return;
  }
  if (!mqtt.connected()) return;
  char json[120];
  float vol = eco::volumenPct(filtroDist.cm(), cal.dVacioCm, cal.dLlenoCm);
  int n = eco::jsonTelemetria(json, sizeof(json), vol, detector.baseKg(), millis());  // peso = último valor estable
  if (n < 0 || (size_t)n >= sizeof(json)) return;
  bool ok = mqtt.publish(topicTelemetria, json);
  Serial.printf("[MQTT] %s %s -> %s\n", ok ? "Publicado" : "ERROR al publicar", topicTelemetria, json);
}

// --- Conexión no bloqueante -----------------------------------------------------------------------------------------------------
void mantenerConexion(uint32_t ahora) {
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

void actualizarLed(uint32_t ahora) {
  bool encendido = mqtt.connected() ? true : ((ahora / 500) % 2 == 0);
  digitalWrite(PIN_LED, encendido ? HIGH : LOW);
}

void setup() {
  Serial.begin(115200);
  while (!Serial && millis() < 3000) {
  }
  Serial.println("=================================================");
  Serial.println("   EcoTacho SM - Nodo de sensores (HX711 + HC-SR04)");
  Serial.println("=================================================");

  pinMode(PIN_TRIG, OUTPUT);
  pinMode(PIN_ECHO, INPUT);
  pinMode(PIN_LED, OUTPUT);
  digitalWrite(PIN_TRIG, LOW);
  balanza.begin(PIN_HX_DT, PIN_HX_SCK);

  cargarCalibracion();
  detector.configurar(cal.umbralKg, eco::ESTABILIDAD_MS);

  snprintf(topicPeso, sizeof(topicPeso), "ecotacho/%s/peso/evento", ECO_TACHO_ID);
  snprintf(topicTelemetria, sizeof(topicTelemetria), "ecotacho/%s/telemetria", ECO_TACHO_ID);
  snprintf(topicEstado, sizeof(topicEstado), "ecotacho/%s/estado/sensores", ECO_TACHO_ID);
  snprintf(clientId, sizeof(clientId), "tacho01-sensores");  // único por nodo (el de visión es tacho01-vision)
  idsPeso.iniciar('p', esp_random());                         // nonce de arranque: evita choques tras un reinicio
#if ECO_PLAN_B_BOTONES
  snprintf(topicVision, sizeof(topicVision), "ecotacho/%s/vision/evento", ECO_TACHO_ID);
  idsVision.iniciar('v', esp_random());
  bool inicial[eco::N_BOTONES_MANUAL];
  for (uint8_t i = 0; i < eco::N_BOTONES_MANUAL; ++i) {
    pinMode(PINES_BOTONES[i], INPUT_PULLUP);
    inicial[i] = digitalRead(PINES_BOTONES[i]) == LOW;
  }
  botones.reiniciar(inicial);
  Serial.println("[PlanB] Activo: pulsadores en GPIO 18 (plástico), 19 (papel/cartón) y 21 (otros); o escribe 1, 2 o 3.");
#endif

  WiFi.mode(WIFI_STA);
  mqtt.setServer(ECO_MQTT_HOST, ECO_MQTT_PORT);
  mqtt.setKeepAlive(60);    // el valor por defecto de PubSubClient es 15 s
  mqtt.setBufferSize(512);  // el buffer por defecto (256 B) es chico

  Serial.println("[Balanza] Tara al arrancar: el tacho debe estar VACÍO...");
  tararAhora();
  imprimirEstado();
  Serial.println("Escribe h para ver los comandos de calibración.");
}

void loop() {
  uint32_t ahora = millis();
  mantenerConexion(ahora);
  if (mqtt.connected()) mqtt.loop();
  atenderSerial();

#if ECO_PLAN_B_BOTONES
  {  // Plan B: pulsadores (antirrebote y un evento por pulsación)
    bool pulsado[eco::N_BOTONES_MANUAL];
    for (uint8_t i = 0; i < eco::N_BOTONES_MANUAL; ++i) pulsado[i] = digitalRead(PINES_BOTONES[i]) == LOW;
    int b = botones.actualizar(pulsado, ahora);
    if (b >= 0) publicarClaseManual((uint8_t)b);
  }
#endif

  // Balanza: se procesa cada muestra que el HX711 tenga lista (~10 por segundo)
  if (balanza.is_ready()) {
    long crudo = balanza.read();
    if (eco::lecturaHx711Plausible((int32_t)crudo)) {
      hxVisto = true;
      ultimaLecturaHx = ahora;
      ultimoCuentas = (float)crudo;
      monitorHx.agregar(ultimoCuentas, ahora);
      if (monitorHx.estado(ahora) == eco::MonitorHx711::INESTABLE && ahora - ultimoAvisoRuido >= 10000) {
        ultimoAvisoRuido = ahora;
        avisarInestable(monitorHx.picoAPico());
      }
      if (pesoCalibrado()) {
        ultimoKg = mediaPeso.agregar(eco::cuentasAKg(ultimoCuentas, cal));
        eco::EventoPeso ev = detector.muestra(ultimoKg, ahora);
        if (ev.hay) {
          if (enSilencio(ahora)) Serial.printf("[Balanza] Evento ignorado por calibración reciente (%+.3f kg)\n", ev.deltaKg);
          else publicarPeso(ev);
        }
      }
    } else if (ahora - ultimoAvisoHx >= 10000) {  // 0, -1 o saturación: el módulo no responde; no se usa como peso
      ultimoAvisoHx = ahora;
      Serial.println("[Balanza] El HX711 no entrega lecturas válidas (0, -1 o saturadas): revisa DT, SCK, 3.3 V y la celda.");
    }
  }

  // Nivel: 2 Hz
  if (ahora - ultimaDistancia >= DISTANCIA_MS) {
    ultimaDistancia = ahora;
    filtroDist.agregar(medirDistanciaCm());
  }

  // Telemetría: cada 5 s
  if (ahora - ultimaTelemetria >= TELEMETRIA_MS) {
    ultimaTelemetria = ahora;
    publicarTelemetria();
  }

  actualizarLed(ahora);
}
