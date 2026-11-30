// EcoTacho SM — captura de fotos para el dataset (ESP32-CAM AI-Thinker).
//
// Sirve en la red Wi-Fi una página con vista en vivo, selector de clase, botón de captura y ráfaga.
// Cada foto se descarga con el nombre "<clase>.<número>.jpg", que es justo lo que Edge Impulse usa para
// inferir la etiqueta al subir los archivos ("Infer from filename").
//
//   http://<ip>/           página de captura        (la IP sale por el monitor serial)
//   http://<ip>/capture    una foto JPEG
//   http://<ip>:81/stream  vista en vivo (MJPEG)
//   http://<ip>/led?on=1   LED de iluminación (0 = apagar)
//   http://<ip>/ctl?var=framesize&val=5   ajustes de cámara
//   http://<ip>/status     estado en JSON
//
// NO hay lógica de clasificación aquí: solo captura. Ver README.md.
#include <Arduino.h>
#include <WiFi.h>
#include <ESPmDNS.h>
#include "esp_camera.h"
#include "esp_http_server.h"

#if __has_include("secrets.h")
#include "secrets.h"
#else
#error "Falta include/secrets.h: copia include/secrets.example.h como include/secrets.h y completa tu Wi-Fi."
#endif

// --- Pines de la cámara: ESP32-CAM AI-Thinker -----------------------------------------------------------------
#define PWDN_GPIO_NUM 32
#define RESET_GPIO_NUM -1
#define XCLK_GPIO_NUM 0
#define SIOD_GPIO_NUM 26
#define SIOC_GPIO_NUM 27
#define Y9_GPIO_NUM 35
#define Y8_GPIO_NUM 34
#define Y7_GPIO_NUM 39
#define Y6_GPIO_NUM 36
#define Y5_GPIO_NUM 21
#define Y4_GPIO_NUM 19
#define Y3_GPIO_NUM 18
#define Y2_GPIO_NUM 5
#define VSYNC_GPIO_NUM 25
#define HREF_GPIO_NUM 23
#define PCLK_GPIO_NUM 22

// LED de iluminación. GPIO 4 = LED blanco integrado de la placa (sirve para las primeras pruebas).
// Cuando montes el LED externo con MOSFET (docs/02-hardware-pinout.md) cambia este pin a 13.
const uint8_t PIN_LED = 4;
bool ledEncendido = false;

httpd_handle_t httpdUi = nullptr;      // puerto 80: página, captura, ajustes
httpd_handle_t httpdStream = nullptr;  // puerto 81: vista en vivo (aparte, para que no bloquee a la captura)

// --- Página ----------------------------------------------------------------------------------------------------
static const char INDEX_HTML[] PROGMEM = R"rawliteral(<!doctype html>
<html lang="es"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>EcoTacho SM · Captura</title>
<style>
body{font-family:system-ui,sans-serif;margin:0;padding:12px;background:#f4f6f5;color:#12201a}
h1{font-size:1.1rem;margin:0 0 8px}
.fila{display:flex;flex-wrap:wrap;gap:8px;margin:8px 0;align-items:center}
button,select,input{font-size:1rem;padding:8px 12px;border-radius:8px;border:1px solid #9aa8a0;background:#fff}
button.p{background:#0a7d3b;color:#fff;border-color:#0a7d3b;font-weight:600}
button.s{background:#a31515;color:#fff;border-color:#a31515}
#vista{width:100%;max-width:640px;background:#000;border-radius:8px;display:block}
#msg{min-height:1.4em;font-weight:600}
table{border-collapse:collapse}td,th{padding:4px 10px;border-bottom:1px solid #ccd5cf;text-align:left}
.nota{font-size:.85rem;color:#4a5a52}
</style></head><body>
<h1>EcoTacho SM · captura de dataset</h1>
<img id="vista" alt="vista en vivo">
<div class="fila">
  <label>Clase <select id="clase">
    <option value="vacio">vacio</option><option value="plastico">plastico</option>
    <option value="papel_carton">papel_carton</option><option value="organico">organico</option>
    <option value="otros">otros</option></select></label>
  <button class="p" id="foto">Capturar (barra espaciadora)</button>
</div>
<div class="fila">
  <label>Ráfaga <input id="nrafaga" type="number" min="2" max="50" value="10" style="width:4.5em"> fotos cada
  <input id="intervalo" type="number" min="500" max="5000" step="100" value="1500" style="width:5.5em"> ms</label>
  <button id="rafaga">Iniciar ráfaga</button>
  <button class="s" id="parar" disabled>Parar</button>
</div>
<div id="msg"></div>
<div class="fila">
  <button id="led">LED: apagado</button>
  <label>Tamaño <select id="framesize"><option value="5">QVGA 320x240</option><option value="8">VGA 640x480</option></select></label>
  <label>Calidad JPEG <input id="quality" type="number" min="4" max="30" value="10" style="width:4.5em"></label>
</div>
<div class="fila">
  <label><input type="checkbox" id="hmirror"> Espejo horizontal</label>
  <label><input type="checkbox" id="vflip"> Voltear vertical</label>
</div>
<table><thead><tr><th>Clase</th><th>Fotos descargadas</th></tr></thead><tbody id="cuenta"></tbody></table>
<p class="nota">Los archivos se llaman <b>clase.0001.jpg</b>. En Edge Impulse: Data acquisition &rarr; Upload data &rarr;
<i>Infer from filename</i>. Contadores guardados en este navegador; si cambias de navegador empiezan de 1.</p>
<script>
const $=id=>document.getElementById(id);
const CLASES=["vacio","plastico","papel_carton","organico","otros"];
$("vista").src="http://"+location.hostname+":81/stream";
let parar=false, ocupado=false;
function contador(c){try{return parseInt(localStorage.getItem("n_"+c)||"0")}catch(e){return 0}}
function guardar(c,n){try{localStorage.setItem("n_"+c,String(n))}catch(e){}}
function pintar(){$("cuenta").innerHTML=CLASES.map(c=>"<tr><td>"+c+"</td><td>"+contador(c)+"</td></tr>").join("")}
function msg(t){$("msg").textContent=t}
async function foto(){
  if(ocupado) return false; ocupado=true;
  const c=$("clase").value;
  try{
    const r=await fetch("/capture?_="+Date.now()); if(!r.ok) throw new Error("HTTP "+r.status);
    const b=await r.blob(); const n=contador(c)+1; guardar(c,n);
    const a=document.createElement("a"); a.href=URL.createObjectURL(b);
    a.download=c+"."+String(n).padStart(4,"0")+".jpg"; document.body.appendChild(a); a.click(); a.remove();
    setTimeout(()=>URL.revokeObjectURL(a.href),2000); pintar(); msg("Guardada "+a.download); return true;
  }catch(e){msg("Error al capturar: "+e.message); return false;}
  finally{ocupado=false}
}
$("foto").onclick=foto;
document.addEventListener("keydown",e=>{if(e.code==="Space"&&e.target.tagName!=="INPUT"&&e.target.tagName!=="SELECT"){e.preventDefault();foto()}});
$("rafaga").onclick=async()=>{
  const n=parseInt($("nrafaga").value), ms=parseInt($("intervalo").value);
  parar=false; $("rafaga").disabled=true; $("parar").disabled=false;
  for(let i=1;i<=n&&!parar;i++){ msg("Ráfaga "+i+"/"+n+": cambia la posición del objeto"); if(!await foto())break; await new Promise(r=>setTimeout(r,ms)); }
  $("rafaga").disabled=false; $("parar").disabled=true; if(!parar) msg("Ráfaga terminada");
};
$("parar").onclick=()=>{parar=true;msg("Ráfaga detenida")};
async function ctl(v,x){await fetch("/ctl?var="+v+"&val="+x)}
$("framesize").onchange=e=>ctl("framesize",e.target.value);
$("quality").onchange=e=>ctl("quality",e.target.value);
$("hmirror").onchange=e=>ctl("hmirror",e.target.checked?1:0);
$("vflip").onchange=e=>ctl("vflip",e.target.checked?1:0);
$("led").onclick=async()=>{const on=$("led").dataset.on!=="1";await fetch("/led?on="+(on?1:0));leds(on)};
function leds(on){$("led").dataset.on=on?"1":"0";$("led").textContent="LED: "+(on?"encendido":"apagado")}
fetch("/status").then(r=>r.json()).then(s=>{leds(s.led===1);$("framesize").value=s.framesize;$("quality").value=s.quality;
  $("hmirror").checked=s.hmirror===1;$("vflip").checked=s.vflip===1;}).catch(()=>{});
pintar();
</script></body></html>)rawliteral";

// --- Manejadores HTTP ---------------------------------------------------------------------------------------
static esp_err_t indexHandler(httpd_req_t* req) {
  httpd_resp_set_type(req, "text/html; charset=utf-8");
  return httpd_resp_send(req, INDEX_HTML, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t captureHandler(httpd_req_t* req) {
  // Se descarta un cuadro: tras cambiar el LED o un ajuste, el primero puede venir viejo u oscuro.
  camera_fb_t* viejo = esp_camera_fb_get();
  if (viejo) esp_camera_fb_return(viejo);
  camera_fb_t* fb = esp_camera_fb_get();
  if (!fb) {
    Serial.println("[Cam] Falló la captura");
    httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "captura fallida");
    return ESP_FAIL;
  }
  httpd_resp_set_type(req, "image/jpeg");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  esp_err_t res = httpd_resp_send(req, (const char*)fb->buf, fb->len);
  esp_camera_fb_return(fb);
  return res;
}

static esp_err_t streamHandler(httpd_req_t* req) {
  static const char* TIPO = "multipart/x-mixed-replace;boundary=frame";
  static const char* LIMITE = "\r\n--frame\r\n";
  static const char* PARTE = "Content-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n";
  esp_err_t res = httpd_resp_set_type(req, TIPO);
  if (res != ESP_OK) return res;
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  char cabecera[64];
  int fallos = 0;
  while (true) {
    camera_fb_t* fb = esp_camera_fb_get();
    if (!fb) {
      // Un error puntual de la cámara no debe cortar la vista: reintenta unas veces.
      if (++fallos > 20) { res = ESP_FAIL; break; }
      delay(50);
      continue;
    } else {
      fallos = 0;
      size_t n = snprintf(cabecera, sizeof(cabecera), PARTE, (unsigned)fb->len);
      res = httpd_resp_send_chunk(req, LIMITE, strlen(LIMITE));
      if (res == ESP_OK) res = httpd_resp_send_chunk(req, cabecera, n);
      if (res == ESP_OK) res = httpd_resp_send_chunk(req, (const char*)fb->buf, fb->len);
      esp_camera_fb_return(fb);
    }
    if (res != ESP_OK) break;  // el navegador cerró la vista
    delay(70);  // ≈ 12 fps: la vista previa no necesita más y así no se satura el Wi-Fi
  }
  return res;
}

// Lee un parámetro de la consulta (?clave=valor). Devuelve false si falta.
static bool parametro(httpd_req_t* req, const char* clave, char* valor, size_t n) {
  size_t largo = httpd_req_get_url_query_len(req) + 1;
  if (largo <= 1 || largo > 128) return false;
  char consulta[128];
  if (httpd_req_get_url_query_str(req, consulta, sizeof(consulta)) != ESP_OK) return false;
  return httpd_query_key_value(consulta, clave, valor, n) == ESP_OK;
}

static esp_err_t ledHandler(httpd_req_t* req) {
  char v[8];
  if (!parametro(req, "on", v, sizeof(v))) {
    httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "falta on=0|1");
    return ESP_FAIL;
  }
  ledEncendido = atoi(v) != 0;
  digitalWrite(PIN_LED, ledEncendido ? HIGH : LOW);
  httpd_resp_set_type(req, "text/plain");
  return httpd_resp_send(req, ledEncendido ? "1" : "0", 1);
}

static esp_err_t ctlHandler(httpd_req_t* req) {
  char var[24], val[12];
  if (!parametro(req, "var", var, sizeof(var)) || !parametro(req, "val", val, sizeof(val))) {
    httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "faltan var y val");
    return ESP_FAIL;
  }
  int x = atoi(val);
  sensor_t* s = esp_camera_sensor_get();
  int r = -1;
  if (!s) {
    httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "sin sensor");
    return ESP_FAIL;
  }
  if (!strcmp(var, "framesize") && (x == FRAMESIZE_QVGA || x == FRAMESIZE_VGA)) r = s->set_framesize(s, (framesize_t)x);
  else if (!strcmp(var, "quality") && x >= 4 && x <= 30) r = s->set_quality(s, x);
  else if (!strcmp(var, "hmirror")) r = s->set_hmirror(s, x != 0);
  else if (!strcmp(var, "vflip")) r = s->set_vflip(s, x != 0);
  if (r != 0) {
    httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "ajuste no válido");
    return ESP_FAIL;
  }
  httpd_resp_set_type(req, "text/plain");
  return httpd_resp_send(req, "ok", 2);
}

static esp_err_t statusHandler(httpd_req_t* req) {
  sensor_t* s = esp_camera_sensor_get();
  char json[200];
  int n = snprintf(json, sizeof(json),
                   "{\"led\":%d,\"framesize\":%d,\"quality\":%d,\"hmirror\":%d,\"vflip\":%d,\"psram\":%s,\"rssi\":%d,\"heap\":%u}",
                   ledEncendido ? 1 : 0, s ? (int)s->status.framesize : -1, s ? (int)s->status.quality : -1,
                   s ? (int)s->status.hmirror : 0, s ? (int)s->status.vflip : 0, psramFound() ? "true" : "false",
                   (int)WiFi.RSSI(), (unsigned)ESP.getFreeHeap());
  httpd_resp_set_type(req, "application/json");
  return httpd_resp_send(req, json, n);
}

static void iniciarServidores() {
  httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
  cfg.server_port = 80;
  cfg.max_uri_handlers = 8;
  httpd_uri_t uris[] = {
      {"/", HTTP_GET, indexHandler, nullptr},
      {"/capture", HTTP_GET, captureHandler, nullptr},
      {"/led", HTTP_GET, ledHandler, nullptr},
      {"/ctl", HTTP_GET, ctlHandler, nullptr},
      {"/status", HTTP_GET, statusHandler, nullptr},
  };
  if (httpd_start(&httpdUi, &cfg) == ESP_OK) {
    for (const httpd_uri_t& u : uris) httpd_register_uri_handler(httpdUi, &u);
  } else {
    Serial.println("[HTTP] No se pudo iniciar el servidor del puerto 80");
  }
  httpd_config_t cfgStream = HTTPD_DEFAULT_CONFIG();
  cfgStream.server_port = 81;
  cfgStream.ctrl_port += 1;  // cada servidor necesita su propio puerto de control
  httpd_uri_t uriStream = {"/stream", HTTP_GET, streamHandler, nullptr};
  if (httpd_start(&httpdStream, &cfgStream) == ESP_OK) {
    httpd_register_uri_handler(httpdStream, &uriStream);
  } else {
    Serial.println("[HTTP] No se pudo iniciar el servidor de la vista en vivo (puerto 81)");
  }
}

// --- Cámara ----------------------------------------------------------------------------------------------------
static bool iniciarCamara() {
  camera_config_t c = {};
  c.ledc_channel = LEDC_CHANNEL_0;
  c.ledc_timer = LEDC_TIMER_0;
  c.pin_d0 = Y2_GPIO_NUM;
  c.pin_d1 = Y3_GPIO_NUM;
  c.pin_d2 = Y4_GPIO_NUM;
  c.pin_d3 = Y5_GPIO_NUM;
  c.pin_d4 = Y6_GPIO_NUM;
  c.pin_d5 = Y7_GPIO_NUM;
  c.pin_d6 = Y8_GPIO_NUM;
  c.pin_d7 = Y9_GPIO_NUM;
  c.pin_xclk = XCLK_GPIO_NUM;
  c.pin_pclk = PCLK_GPIO_NUM;
  c.pin_vsync = VSYNC_GPIO_NUM;
  c.pin_href = HREF_GPIO_NUM;
  c.pin_sscb_sda = SIOD_GPIO_NUM;
  c.pin_sscb_scl = SIOC_GPIO_NUM;
  c.pin_pwdn = PWDN_GPIO_NUM;
  c.pin_reset = RESET_GPIO_NUM;
  c.xclk_freq_hz = 10000000;      // 10 MHz: menos errores EV-EOF-OVF que 20 MHz con alimentación justa
  c.pixel_format = PIXFORMAT_JPEG;
  c.frame_size = FRAMESIZE_QVGA;  // 320x240: suficiente para entrenar a 96x96 y rápido de mover por Wi-Fi
  c.jpeg_quality = 10;            // menor número = mejor calidad
  c.grab_mode = CAMERA_GRAB_LATEST;
  if (psramFound()) {
    c.fb_location = CAMERA_FB_IN_PSRAM;
    c.fb_count = 2;
  } else {
    Serial.println("[Cam] AVISO: no se detecta PSRAM (revisa build_flags -DBOARD_HAS_PSRAM). Funcionará con 1 cuadro.");
    c.fb_location = CAMERA_FB_IN_DRAM;
    c.fb_count = 1;
  }
  esp_err_t err = esp_camera_init(&c);
  if (err != ESP_OK) {
    Serial.printf("[Cam] Error al iniciar la cámara: 0x%x. Revisa el cable USB y que la cámara esté bien encajada.\n", err);
    return false;
  }
  return true;
}

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println("\n[EcoTacho SM] Captura de dataset (ESP32-CAM)");
  pinMode(PIN_LED, OUTPUT);
  digitalWrite(PIN_LED, LOW);

  if (!iniciarCamara()) {
    Serial.println("[Cam] Sin cámara no hay nada que hacer: reinicia la placa tras revisar el cable.");
    return;
  }

  WiFi.mode(WIFI_STA);
  WiFi.begin(ECO_WIFI_SSID, ECO_WIFI_PASS);
  Serial.print("[WiFi] Conectando");
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 20000) {
    delay(500);
    Serial.print(".");
  }
  Serial.println();
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("[WiFi] No se pudo conectar (¿red de 2.4 GHz? ¿clave correcta?). Reinicia con la placa cerca del router.");
    return;
  }
  WiFi.setSleep(false);  // el modo de ahorro de energía hace lenta la vista en vivo
  if (MDNS.begin("ecotacho-cam")) Serial.println("[mDNS] http://ecotacho-cam.local/");
  iniciarServidores();
  Serial.printf("[Listo] Abre http://%s/ en el navegador (misma red)\n", WiFi.localIP().toString().c_str());
}

void loop() {
  delay(1000);  // todo ocurre en los servidores HTTP
}
