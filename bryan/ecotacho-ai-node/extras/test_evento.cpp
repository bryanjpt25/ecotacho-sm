// Pruebas de include/evento.h en la PC (no hace falta la placa ni PlatformIO):
//   g++ -std=gnu++11 -Wall -Wextra -I include extras/test_evento.cpp -o /tmp/test_evento && /tmp/test_evento
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "evento.h"

static int comprobaciones = 0;
#define CHECK(c) do { ++comprobaciones; if (!(c)) { printf("FALLO línea %d: %s\n", __LINE__, #c); return 1; } } while (0)
#define IGUAL(a, b) CHECK(strcmp((a), (b)) == 0)

int main() {
  using namespace eco;

  // Etiquetas del modelo -> clases del contrato
  IGUAL(claseDeEtiqueta("PLASTICO_PET"), "plastico");
  IGUAL(claseDeEtiqueta("CARTON_PAPEL"), "papel_carton");
  IGUAL(claseDeEtiqueta("papel_carton"), "papel_carton");
  IGUAL(claseDeEtiqueta("RESIDUO_ORGANICO"), "otros");
  IGUAL(claseDeEtiqueta("vidrio"), "otros");
  IGUAL(claseDeEtiqueta("VACIO"), "vacio");
  IGUAL(claseDeEtiqueta("NO_IDENTIFICADO"), "no_seguro");
  IGUAL(claseDeEtiqueta(nullptr), "otros");
  IGUAL(claseDeEtiqueta(""), "otros");

  // Umbral 0.70 (el límite exacto ya es válido)
  IGUAL(claseDeCuadro("PLASTICO_PET", 0.94f), "plastico");
  IGUAL(claseDeCuadro("PLASTICO_PET", 0.70f), "plastico");
  IGUAL(claseDeCuadro("PLASTICO_PET", 0.69f), "no_seguro");
  IGUAL(claseDeCuadro("NO_IDENTIFICADO", 0.99f), "no_seguro");
  IGUAL(claseDeCuadro("VACIO", 0.50f), "no_seguro");

  // event_id: formato del contrato, contador y vuelta al llegar a 999999
  GeneradorEventId g;
  g.iniciar('v', 0x3fa9);
  IGUAL(g.siguiente(), "v-3fa9-000001");
  IGUAL(g.siguiente(), "v-3fa9-000002");
  g.iniciar('p', 0xABCD3fa9);  // se queda con los 16 bits bajos
  IGUAL(g.siguiente(), "p-3fa9-000001");
  GeneradorEventId h;
  h.iniciar('v', 0x00af);
  IGUAL(h.siguiente(), "v-00af-000001");  // el nonce siempre tiene 4 caracteres
  for (int i = 0; i < 999997; ++i) h.siguiente();
  IGUAL(h.siguiente(), "v-00af-999999");
  IGUAL(h.siguiente(), "v-00af-000001");

  // JSON idéntico al ejemplo de docs/contratos.md §2.1
  char buf[200];
  int n = jsonVision(buf, sizeof(buf), "v-3fa9-000123", "plastico", 0.82f, false, 123456);
  IGUAL(buf, "{\"event_id\":\"v-3fa9-000123\",\"clase\":\"plastico\",\"confianza\":0.82,\"fuente\":\"ia\",\"uptime_ms\":123456}");
  CHECK(n == (int)strlen(buf));
  jsonVision(buf, sizeof(buf), "v-3fa9-000124", "otros", 0.0f, true, 5);
  IGUAL(buf, "{\"event_id\":\"v-3fa9-000124\",\"clase\":\"otros\",\"confianza\":null,\"fuente\":\"manual\",\"uptime_ms\":5}");
  char corto[20];
  CHECK(jsonVision(corto, sizeof(corto), "v-3fa9-000125", "otros", 0.9f, false, 1) >= (int)sizeof(corto));  // se detecta el desborde

  // Estabilidad: el guion de main.cpp publica 8 eventos por vuelta y ninguno repetido
  struct Esc { const char* e; float c; int n; };
  const Esc guion[] = {{"VACIO", .97f, 4}, {"PLASTICO_PET", .94f, 4}, {"VACIO", .96f, 4}, {"CARTON_PAPEL", .89f, 4},
                       {"VACIO", .96f, 4}, {"RESIDUO_ORGANICO", .96f, 4}, {"VACIO", .96f, 4}, {"NO_IDENTIFICADO", .45f, 4}};
  const char* esperado[] = {"vacio", "plastico", "vacio", "papel_carton", "vacio", "otros", "vacio", "no_seguro"};
  EstabilidadVision est;
  int publicados = 0;
  for (int vuelta = 0; vuelta < 2; ++vuelta)
    for (const Esc& s : guion)
      for (int i = 0; i < s.n; ++i) {
        Decision d = est.cuadro(claseDeCuadro(s.e, s.c), s.c);
        if (d.publicar) {
          IGUAL(d.clase, esperado[publicados % 8]);
          ++publicados;
        }
      }
  CHECK(publicados == 16);
  // la confianza publicada de no_seguro es la medida (0.45), no un valor inventado
  EstabilidadVision e2;
  Decision d2 = {false, "", 0};
  for (int i = 0; i < 3; ++i) d2 = e2.cuadro("vacio", 0.9f);
  for (int i = 0; i < 3; ++i) d2 = e2.cuadro("no_seguro", 0.45f);
  CHECK(d2.publicar);
  CHECK(d2.confianza > 0.44f && d2.confianza < 0.46f);

  // Un objeto = un evento: más cuadros iguales no publican otro
  EstabilidadVision e3;
  int pub = 0;
  for (int i = 0; i < 3; ++i) pub += e3.cuadro("vacio", 0.9f).publicar;  // 1 (el vacío)
  for (int i = 0; i < 12; ++i) pub += e3.cuadro("plastico", 0.9f).publicar;
  CHECK(pub == 2);

  // Parpadeo: con cuadros intercalados no se publica hasta tener 3 seguidos
  EstabilidadVision e4;
  for (int i = 0; i < 3; ++i) e4.cuadro("vacio", 0.9f);
  CHECK(!e4.cuadro("plastico", 0.9f).publicar);
  CHECK(!e4.cuadro("plastico", 0.9f).publicar);
  CHECK(!e4.cuadro("otros", 0.9f).publicar);
  CHECK(!e4.cuadro("plastico", 0.9f).publicar);
  CHECK(!e4.cuadro("plastico", 0.9f).publicar);
  CHECK(e4.cuadro("plastico", 0.9f).publicar);

  // Un segundo objeto sin pasar por "vacio" NO publica; después de un vacío estable, sí
  EstabilidadVision e5;
  for (int i = 0; i < 3; ++i) e5.cuadro("vacio", 0.9f);
  for (int i = 0; i < 3; ++i) e5.cuadro("plastico", 0.9f);
  int extra = 0;
  for (int i = 0; i < 6; ++i) extra += e5.cuadro("otros", 0.9f).publicar;
  CHECK(extra == 0);
  for (int i = 0; i < 3; ++i) e5.cuadro("vacio", 0.9f);
  int ultimo = 0;
  for (int i = 0; i < 3; ++i) ultimo += e5.cuadro("otros", 0.9f).publicar;
  CHECK(ultimo == 1);

  // Si el nodo arranca con un objeto a la vista, no publica nada hasta ver "vacio"
  EstabilidadVision e6;
  int arranque = 0;
  for (int i = 0; i < 10; ++i) arranque += e6.cuadro("plastico", 0.9f).publicar;
  CHECK(arranque == 0);

  printf("OK: %d comprobaciones\n", comprobaciones);
  return 0;
}
