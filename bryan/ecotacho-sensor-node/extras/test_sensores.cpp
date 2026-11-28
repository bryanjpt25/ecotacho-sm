// Pruebas de include/sensores.h en la PC (no hace falta la placa ni PlatformIO):
//   g++ -std=gnu++11 -Wall -Wextra -I include extras/test_sensores.cpp -o /tmp/test_sensores && /tmp/test_sensores
// Con --json imprime ejemplos de mensajes para validarlos contra el backend (extras/validar_json.py).
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "sensores.h"

static int comprobaciones = 0;
#define CHECK(c) do { ++comprobaciones; if (!(c)) { printf("FALLO línea %d: %s\n", __LINE__, #c); return 1; } } while (0)
#define IGUAL(a, b) CHECK(strcmp((a), (b)) == 0)
#define CERCA(a, b, tol) CHECK(fabsf((a) - (b)) <= (tol))

// Simula el tramo de la balanza de main.cpp: muestra cruda -> media móvil de 5 -> detector, a 10 muestras por segundo.
struct Sim {
  eco::DetectorPeso det;
  eco::MediaMovil mm{5};
  uint32_t t = 0, semilla = 12345, tUltimo = 0;
  int eventos = 0;
  eco::EventoPeso ultimo = {false, 0.0f, 0.0f};

  float ruido(float amp) {  // ruido uniforme y repetible en [-amp, amp]
    semilla = semilla * 1664525u + 1013904223u;
    return ((((semilla >> 8) & 0xFFFF) / 32767.5f) - 1.0f) * amp;
  }
  void paso(float kgReal, float amp = 0.005f) {
    float f = mm.agregar(kgReal + ruido(amp));
    eco::EventoPeso e = det.muestra(f, t);
    if (e.hay) {
      ++eventos;
      ultimo = e;
      tUltimo = t;
    }
    t += 100;
  }
  void mantener(float kg, uint32_t ms, float amp = 0.005f) {
    for (uint32_t i = 0; i < ms / 100; ++i) paso(kg, amp);
  }
};

int main(int argc, char** argv) {
  using namespace eco;

  if (argc > 1 && strcmp(argv[1], "--json") == 0) {
    char b[200];
    GeneradorEventId g;
    g.iniciar('p', 0x91c2);
    jsonPeso(b, sizeof(b), g.siguiente(), 0.31f, 1.25f, 123456);   printf("peso %s\n", b);
    jsonPeso(b, sizeof(b), g.siguiente(), -1.25f, 0.0f, 130000);   printf("peso %s\n", b);  // vaciado
    jsonPeso(b, sizeof(b), g.siguiente(), -0.5f, -0.004f, 131000); printf("peso %s\n", b);  // total negativo -> 0
    jsonTelemetria(b, sizeof(b), 45.0f, 1.25f, 5000);              printf("telemetria %s\n", b);
    jsonTelemetria(b, sizeof(b), 130.0f, -0.2f, 10000);            printf("telemetria %s\n", b);  // se limita
    jsonTelemetria(b, sizeof(b), 0.0f, 0.0f, 0);                   printf("telemetria %s\n", b);
    { GeneradorEventId v; v.iniciar('v', 0x3fa9);
      for (uint8_t i = 0; i < N_BOTONES_MANUAL; ++i) { jsonVisionManual(b, sizeof(b), v.siguiente(), claseManual(i), 123456 + i); printf("vision %s\n", b); } }
    return 0;
  }

  // --- mediana y media móvil ---------------------------------------------------------------
  { float a[] = {5, 1, 3}; CERCA(mediana(a, 3), 3.0f, 1e-6f); }
  { float a[] = {4, 1, 3, 2}; CERCA(mediana(a, 4), 2.5f, 1e-6f); }
  { float a[] = {7}; CERCA(mediana(a, 1), 7.0f, 1e-6f); }
  { float a[] = {50, 50, 200, 50, 50}; CERCA(mediana(a, 5), 50.0f, 1e-6f); }  // un dato atípico no afecta
  { MediaMovil m(3); CERCA(m.agregar(3), 3.0f, 1e-6f); CERCA(m.agregar(6), 4.5f, 1e-6f);
    CERCA(m.agregar(9), 6.0f, 1e-6f); CERCA(m.agregar(12), 9.0f, 1e-6f);  // sale el 3
    m.reiniciar(); CERCA(m.agregar(10), 10.0f, 1e-6f); }

  // --- estadísticas (para medir el ruido) ------------------------------------------------------
  { AcumuladorEstadisticas s;
    float xs[] = {2, 4, 4, 4, 5, 5, 7, 9};
    for (float x : xs) s.agregar(x);
    Estadisticas e = s.resultado();
    CHECK(e.n == 8); CERCA(e.media, 5.0f, 1e-5f); CERCA(e.desvEst, 2.13809f, 1e-4f);
    CERCA(e.minimo, 2.0f, 1e-6f); CERCA(e.maximo, 9.0f, 1e-6f); CERCA(e.picoAPico(), 7.0f, 1e-6f); }

  // --- calibración de peso ----------------------------------------------------------------------
  { Calibracion c;
    CHECK(!factorValido(c.factor));                       // sin calibrar
    CERCA(cuentasAKg(123456.0f, c), 0.0f, 1e-6f);         // no inventa un peso
    c.offsetCuentas = 100000.0f;
    c.factor = factorDesdePatron(100000.0f + 21000.0f, c.offsetCuentas, 0.5f);  // 0.5 kg = 21000 cuentas
    CERCA(c.factor, 42000.0f, 1e-2f); CHECK(factorValido(c.factor));
    CERCA(cuentasAKg(100000.0f + 42000.0f, c), 1.0f, 1e-4f);
    CERCA(cuentasAKg(100000.0f, c), 0.0f, 1e-6f);
    c.factor = -42000.0f;                                 // celda cableada al revés: el factor es negativo
    CERCA(cuentasAKg(100000.0f - 42000.0f, c), 1.0f, 1e-4f);
    CHECK(factorDesdePatron(1.0f, 0.0f, 0.0f) == 0.0f);   // patrón inválido
    CHECK(!factorValido(NAN)); CHECK(!factorValido(0.5f)); }

  // --- lecturas imposibles del HX711 (módulo sin responder) ---------------------------------------------
  CHECK(!lecturaHx711Plausible(0));          // DT fijo en bajo: todo ceros
  CHECK(!lecturaHx711Plausible(-1));         // DT fijo en alto: todo unos
  CHECK(!lecturaHx711Plausible(8388607));    // saturado (celda desconectada)
  CHECK(!lecturaHx711Plausible(-8388608));
  CHECK(lecturaHx711Plausible(104523));      // lecturas reales
  CHECK(lecturaHx711Plausible(-352981));
  CHECK(lecturaHx711Plausible(1));

  // --- distancia y volumen ------------------------------------------------------------------------
  // --- ruido del HX711 (línea DT flotante / celda sin conectar) --------------------------------------------------
  {
    MonitorHx711 m;
    CHECK(m.estado(0) == MonitorHx711::SIN_LECTURAS);                     // nunca hubo lecturas
    for (int i = 0; i < 9; ++i) m.agregar(100000.0f + i, 100u * i);
    CHECK(m.estado(900) == MonitorHx711::SIN_LECTURAS);                   // menos de 10 muestras: no se juzga
    m.agregar(100009.0f, 900);
    CHECK(m.estado(1000) == MonitorHx711::ESTABLE);                       // pico a pico 9 cuentas
    CHECK(m.estado(900 + CADUCIDAD_HX711_MS) == MonitorHx711::SIN_LECTURAS);  // lecturas viejas = sin lecturas
  }
  {  // lecturas reales capturadas con DT flotante (HX711 sin conectar): valores «plausibles» pero saltando por millones
    const float ruido[] = {4613947.0f, 3583.0f, 2306969.0f, 6763313.0f, -128.0f, -2097152.0f, 127.0f, 524287.0f,
                           -3072.0f, 65792.0f, 458751.0f, -65536.0f, 15.0f, 262143.0f, 5242879.0f};
    MonitorHx711 m;
    for (float v : ruido) { CHECK(lecturaHx711Plausible((int32_t)v)); m.agregar(v, 1000); }  // pasan el filtro viejo
    CHECK(m.estado(1000) == MonitorHx711::INESTABLE);
    CHECK(m.picoAPico() > 8e6f);
    CHECK(!ruidoAceptable(m.picoAPico()));
  }
  {  // un cambio real de peso (poner un objeto) también se ve como pico; al asentarse la ventana vuelve a ESTABLE
    MonitorHx711 m;
    uint32_t t = 0;
    for (int i = 0; i < 20; ++i, t += 100) m.agregar(50000.0f + (float)(i % 3), t);
    CHECK(m.estado(t) == MonitorHx711::ESTABLE);
    for (int i = 0; i < 5; ++i, t += 100) m.agregar(200000.0f, t);        // 150000 cuentas de salto
    CHECK(m.estado(t) == MonitorHx711::INESTABLE);
    for (int i = 0; i < 20; ++i, t += 100) m.agregar(200000.0f + (float)(i % 3), t);
    CHECK(m.estado(t) == MonitorHx711::ESTABLE);                          // la ventana (20) ya solo tiene lecturas nuevas
  }
  CHECK(ruidoAceptable(0.0f)); CHECK(ruidoAceptable(LIMITE_PICO_CUENTAS));
  CHECK(!ruidoAceptable(LIMITE_PICO_CUENTAS + 1.0f)); CHECK(!ruidoAceptable(NAN)); CHECK(!ruidoAceptable(INFINITY));

  CHECK(distanciasValidas(60.0f, 10.0f));
  CHECK(!distanciasValidas(60.0f, 1.0f));    // demasiado cerca del sensor
  CHECK(!distanciasValidas(12.0f, 10.0f));   // diferencia útil menor a 5 cm
  CHECK(!distanciasValidas(0.0f, 0.0f));     // sin calibrar
  CHECK(!distanciasValidas(500.0f, 10.0f));
  CERCA(volumenPct(60.0f, 60.0f, 10.0f), 0.0f, 1e-4f);
  CERCA(volumenPct(10.0f, 60.0f, 10.0f), 100.0f, 1e-4f);
  CERCA(volumenPct(35.0f, 60.0f, 10.0f), 50.0f, 1e-4f);
  CERCA(volumenPct(70.0f, 60.0f, 10.0f), 0.0f, 1e-4f);     // más lejos que vacío: se limita
  CERCA(volumenPct(5.0f, 60.0f, 10.0f), 100.0f, 1e-4f);    // más cerca que lleno: se limita
  CERCA(volumenPct(35.0f, 0.0f, 0.0f), 0.0f, 1e-4f);       // sin calibrar

  // --- filtro de distancia -------------------------------------------------------------------------
  { FiltroDistancia f;
    CHECK(!f.utilizable());
    for (int i = 0; i < 6; ++i) f.agregar(50.0f);
    CERCA(f.cm(), 50.0f, 1e-4f); CHECK(f.utilizable());
    f.agregar(200.0f);                                     // un pico aislado lo rechaza la mediana
    CERCA(f.cm(), 50.0f, 1e-4f);
    for (int i = 0; i < 9; ++i) f.agregar(-1.0f);          // sin eco
    CHECK(f.utilizable()); CHECK(f.invalidasSeguidas() == 9);
    f.agregar(NAN); CHECK(!f.utilizable());                // 10 inválidas seguidas: el sensor falla
    CERCA(f.cm(), 50.0f, 1e-4f);                           // el último valor bueno no se inventa
    f.agregar(500.0f); CHECK(f.invalidasSeguidas() == 11); // fuera de rango
    f.agregar(40.0f); CHECK(f.utilizable()); CHECK(f.invalidasSeguidas() == 0); }

  // --- detector de peso -------------------------------------------------------------------------------
  { // Reposo con ruido: ningún evento
    Sim s; s.mantener(0.0f, 30000); CHECK(s.eventos == 0); }

  { // Depósito con impacto y rebotes: un solo evento y nunca en el instante del golpe
    Sim s; s.mantener(0.0f, 3000);
    const float rebote[] = {0.9f, 0.1f, 0.5f, 0.25f, 0.34f, 0.30f};
    for (float r : rebote) s.paso(r, 0.0f);
    uint32_t finRebote = s.t;
    s.mantener(0.31f, 6000);
    CHECK(s.eventos == 1);
    CERCA(s.ultimo.deltaKg, 0.31f, 0.01f); CERCA(s.ultimo.totalKg, 0.31f, 0.01f);
    CHECK(s.tUltimo >= finRebote + ESTABILIDAD_MS);        // espera >= 2 s tras el último golpe
    s.mantener(0.31f, 10000); CHECK(s.eventos == 1);       // y no se repite mientras sigue estable

    // segundo depósito: el total se acumula
    s.mantener(0.51f, 6000);
    CHECK(s.eventos == 2); CERCA(s.ultimo.deltaKg, 0.20f, 0.01f); CERCA(s.ultimo.totalKg, 0.51f, 0.01f);

    // vaciado: delta negativo y total 0
    s.mantener(0.0f, 6000);
    CHECK(s.eventos == 3); CERCA(s.ultimo.deltaKg, -0.51f, 0.01f); CHECK(s.ultimo.totalKg == 0.0f);
    CHECK(s.det.baseKg() == 0.0f);
    s.mantener(0.0f, 5000); CHECK(s.eventos == 3); }

  { // Un cambio menor al umbral (0.02 < 0.03) no es un depósito
    Sim s; s.mantener(0.0f, 3000); s.mantener(0.02f, 8000); CHECK(s.eventos == 0); }

  { // Con otro umbral configurado (0.1 kg), un objeto de 0.05 kg se ignora y uno de 0.3 kg no
    Sim s; s.det.configurar(0.10f, ESTABILIDAD_MS);
    s.mantener(0.0f, 3000); s.mantener(0.05f, 6000); CHECK(s.eventos == 0);
    s.mantener(0.30f, 6000); CHECK(s.eventos == 1); CERCA(s.ultimo.deltaKg, 0.30f, 0.02f); }

  { // Ruido grande y constante (un objeto que se mueve, la celda rozando): nunca se estabiliza
    Sim s; s.mantener(0.0f, 3000); s.mantener(0.5f, 20000, 0.10f); CHECK(s.eventos == 0); }

  { // Ruido alrededor de 0 con el tacho vacío: el total nunca es negativo
    Sim s; s.mantener(0.0f, 3000);
    s.mantener(1.0f, 6000); CHECK(s.eventos == 1);
    s.mantener(-0.004f, 6000);
    CHECK(s.eventos == 2); CHECK(s.ultimo.totalKg >= 0.0f); CHECK(s.det.baseKg() == 0.0f); }

  { // El contador de milisegundos da la vuelta a los 49 días: no debe romper la estabilidad
    Sim s; s.t = 0xFFFFFFFFu - 3000u;
    s.mantener(0.0f, 3000); s.mantener(0.4f, 8000);
    CHECK(s.eventos == 1); CERCA(s.ultimo.deltaKg, 0.4f, 0.01f); }

  { // LIMITACIÓN CONOCIDA (no es un comportamiento deseado): una deriva lenta de la celda (p. ej. por temperatura)
    // acaba cruzando el umbral y se publica como un falso depósito. Se mitiga con la tara al arrancar.
    Sim s; s.mantener(0.0f, 3000);
    for (int i = 0; i < 900; ++i) s.paso(0.0001f * i);     // 1 g por segundo durante 90 s
    CHECK(s.eventos >= 1); }

  // --- event_id y JSON ---------------------------------------------------------------------------------------
  { GeneradorEventId g;
    g.iniciar('p', 0x91c2);
    IGUAL(g.siguiente(), "p-91c2-000001"); IGUAL(g.siguiente(), "p-91c2-000002");
    g.iniciar('p', 0xABCD00AF); IGUAL(g.siguiente(), "p-00af-000001");   // nonce de 4 caracteres hexadecimales
    GeneradorEventId h; h.iniciar('p', 1);
    for (int i = 0; i < 999998; ++i) h.siguiente();
    IGUAL(h.siguiente(), "p-0001-999999"); IGUAL(h.siguiente(), "p-0001-000001"); }

  { char b[200];
    // idéntico al ejemplo de docs/contratos.md §2.2 (el contrato muestra 2 decimales; aquí van 3, igual de válido)
    int n = jsonPeso(b, sizeof(b), "p-91c2-000087", 0.31f, 1.25f, 123456);
    IGUAL(b, "{\"event_id\":\"p-91c2-000087\",\"delta_kg\":0.310,\"peso_total_kg\":1.250,\"uptime_ms\":123456}");
    CHECK(n == (int)strlen(b));
    jsonPeso(b, sizeof(b), "p-91c2-000088", -1.25f, 0.0f, 5);
    IGUAL(b, "{\"event_id\":\"p-91c2-000088\",\"delta_kg\":-1.250,\"peso_total_kg\":0.000,\"uptime_ms\":5}");
    jsonPeso(b, sizeof(b), "p-91c2-000089", -0.5f, -0.004f, 5);          // el total nunca sale negativo
    CHECK(strstr(b, "\"peso_total_kg\":0.000") != nullptr); CHECK(strstr(b, "-0.000") == nullptr);
    jsonTelemetria(b, sizeof(b), 45.0f, 1.25f, 5000);
    IGUAL(b, "{\"volumen_pct\":45.0,\"peso_total_kg\":1.250,\"uptime_ms\":5000}");
    jsonTelemetria(b, sizeof(b), 130.0f, -0.2f, 1);                       // se limita a 0-100 y a >= 0
    IGUAL(b, "{\"volumen_pct\":100.0,\"peso_total_kg\":0.000,\"uptime_ms\":1}");
    char corto[20];
    CHECK(jsonPeso(corto, sizeof(corto), "p-91c2-000087", 0.31f, 1.25f, 1) >= (int)sizeof(corto));  // se detecta el desborde
    CHECK(jsonTelemetria(corto, sizeof(corto), 45.0f, 1.25f, 1) >= (int)sizeof(corto)); }

  // --- Plan B: botones manuales ---------------------------------------------------------------------------------
  {
    char b[200];
    int n = jsonVisionManual(b, sizeof(b), "v-3fa9-000001", "plastico", 123456);
    IGUAL(b, "{\"event_id\":\"v-3fa9-000001\",\"clase\":\"plastico\",\"confianza\":null,\"fuente\":\"manual\",\"uptime_ms\":123456}");
    CHECK(n == (int)strlen(b));
    char corto[20];
    CHECK(jsonVisionManual(corto, sizeof(corto), "v-3fa9-000001", "plastico", 1) >= (int)sizeof(corto));  // se detecta el desborde
    IGUAL(claseManual(0), "plastico"); IGUAL(claseManual(1), "papel_carton"); IGUAL(claseManual(2), "otros");
    CHECK(claseManual(3) == nullptr);
  }
  {  // rebote corto y pulsación mantenida: un solo evento por pulsación
    BotonesManual bt; const bool off[3] = {false, false, false}, p1[3] = {false, true, false};
    uint32_t t = 0; int ev = 0, ultimo = -1;
    auto paso = [&](const bool* est, uint32_t ms) { for (uint32_t i = 0; i < ms; i += 10, t += 10) { int r = bt.actualizar(est, t); if (r >= 0) { ++ev; ultimo = r; } } };
    paso(off, 200); CHECK(ev == 0);
    paso(p1, 30); paso(off, 100); CHECK(ev == 0);            // rebote de 30 ms: no cuenta
    paso(p1, 500); CHECK(ev == 1); CHECK(ultimo == 1);       // pulsación real
    paso(off, 200); CHECK(ev == 1);                          // soltar no genera evento
  }
  {  // bloqueo de 400 ms tras un evento
    BotonesManual bt; const bool off[3] = {false, false, false}, p1[3] = {false, true, false};
    uint32_t t = 0; int ev = 0;
    auto paso = [&](const bool* est, uint32_t ms) { for (uint32_t i = 0; i < ms; i += 10, t += 10) { if (bt.actualizar(est, t) >= 0) ++ev; } };
    paso(off, 100); paso(p1, 100); CHECK(ev == 1);
    paso(off, 60); paso(p1, 100); CHECK(ev == 1);            // segunda pulsación dentro del bloqueo: se ignora
    paso(off, 500); paso(p1, 100); CHECK(ev == 2);           // pasado el bloqueo vuelve a funcionar
  }
  {  // dos botones a la vez: un solo evento (el de menor índice)
    BotonesManual bt; const bool dos[3] = {true, false, true};
    uint32_t t = 0; int ev = 0, ultimo = -1;
    for (; t < 200; t += 10) { int r = bt.actualizar(dos, t); if (r >= 0) { ++ev; ultimo = r; } }
    CHECK(ev == 1); CHECK(ultimo == 0);
  }
  {  // botón ya mantenido al arrancar: no cuenta
    BotonesManual bt; const bool p1[3] = {false, true, false};
    bt.reiniciar(p1);
    int ev = 0;
    for (uint32_t t = 0; t < 500; t += 10) if (bt.actualizar(p1, t) >= 0) ++ev;
    CHECK(ev == 0);
  }
  { Comando c = parsearComando("1"); CHECK(c.cmd == CMD_CLASE_MANUAL); CERCA(c.valor, 0.0f, 1e-6f); }
  { Comando c = parsearComando("2\r\n"); CHECK(c.cmd == CMD_CLASE_MANUAL); CERCA(c.valor, 1.0f, 1e-6f); }
  { Comando c = parsearComando(" 3 "); CHECK(c.cmd == CMD_CLASE_MANUAL); CERCA(c.valor, 2.0f, 1e-6f); }
  CHECK(parsearComando("4").cmd == CMD_INVALIDO);
  CHECK(parsearComando("12").cmd == CMD_INVALIDO);

  // --- comandos por serial ------------------------------------------------------------------------------------
  CHECK(parsearComando("").cmd == CMD_NINGUNO);
  CHECK(parsearComando("   \r\n").cmd == CMD_NINGUNO);
  CHECK(parsearComando(nullptr).cmd == CMD_NINGUNO);
  CHECK(parsearComando("h").cmd == CMD_AYUDA);
  CHECK(parsearComando("?").cmd == CMD_AYUDA);
  CHECK(parsearComando("P\r\n").cmd == CMD_ESTADO);
  CHECK(parsearComando("  t  ").cmd == CMD_TARA);
  CHECK(parsearComando("v").cmd == CMD_DIST_VACIO);
  CHECK(parsearComando("l").cmd == CMD_DIST_LLENO);
  CHECK(parsearComando("r").cmd == CMD_RUIDO);
  CHECK(parsearComando("x").cmd == CMD_BORRAR);
  { Comando c = parsearComando("c 0.500"); CHECK(c.cmd == CMD_CALIBRAR_PESO); CERCA(c.valor, 0.5f, 1e-6f); }
  { Comando c = parsearComando("C 2\r\n"); CHECK(c.cmd == CMD_CALIBRAR_PESO); CERCA(c.valor, 2.0f, 1e-6f); }
  { Comando c = parsearComando("u 0.025"); CHECK(c.cmd == CMD_UMBRAL); CERCA(c.valor, 0.025f, 1e-6f); }
  CHECK(parsearComando("c").cmd == CMD_INVALIDO);          // falta el peso patrón
  CHECK(parsearComando("c abc").cmd == CMD_INVALIDO);
  CHECK(parsearComando("c -1").cmd == CMD_INVALIDO);
  CHECK(parsearComando("c 0").cmd == CMD_INVALIDO);
  CHECK(parsearComando("c 0.5 kg").cmd == CMD_INVALIDO);
  CHECK(parsearComando("u").cmd == CMD_INVALIDO);
  CHECK(parsearComando("tara").cmd == CMD_INVALIDO);       // una sola letra
  CHECK(parsearComando("t 5").cmd == CMD_INVALIDO);
  CHECK(parsearComando("z").cmd == CMD_INVALIDO);

  printf("OK: %d comprobaciones\n", comprobaciones);
  return 0;
}
