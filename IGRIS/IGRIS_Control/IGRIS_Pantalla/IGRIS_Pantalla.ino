/*
  =====================================================================
   IGRIS_Pantalla.ino  -  Panel táctil IGRIS
   Placa: ESP32-S3 2.8" ES3C28P (ILI9341V 240x320 + táctil FT6336G)
  =====================================================================
   - Pantalla de carga con el logo IGRIS
   - Fotoperiodo: controla el Arduino UNO R4 WiFi de las luces
   - Microbioma: controla el Arduino UNO R4 WiFi de las bombas peristálticas
   - Sensores: muestra datos de ambiente/suelo si alguien los difunde
   - Sistema: red, nodos, hora y brillo

   Comunicación: JSON sobre UDP (puerto 4210) en la red WiFi IGRIS-CAMPO.
   Configuración en config.h.  Ver README.md.

   Comandos por el monitor serie (115200), útiles para pruebas:
     demo        simula los nodos (para ver la interfaz sin los Arduino)
     tap X Y     simula un toque en la coordenada X,Y
     cap         envía una captura de pantalla (ver herramientas/captura.py)
*/
#include <Wire.h>
#include <Preferences.h>
#include "config.h"
#include "gfx.h"
#include "red.h"

TFT_eSPI tft = TFT_eSPI();
TFT_eSprite lienzo = TFT_eSprite(&tft);

#include "paginas.h"

// ---------------- pines fijos de la placa ES3C28P ----------------
#define PIN_BL   45      // retroiluminación
#define T_SDA    16      // táctil FT6336G
#define T_SCL    15
#define T_INT    17
#define T_RST    18
#define T_ADDR   0x38

Preferences prefs;
bool tactilOk = false;

// ================================================================= brillo
void aplicarBrillo(uint8_t v) { ledcWrite(PIN_BL, v); }
void guardarBrillo() { prefs.putUChar("brillo", brilloUsuario); }

// ================================================================= táctil
void iniciarTactil() {
  pinMode(T_INT, INPUT);
  pinMode(T_RST, OUTPUT);
  digitalWrite(T_RST, LOW);
  delay(20);
  digitalWrite(T_RST, HIGH);
  delay(300);
  Wire.begin(T_SDA, T_SCL, 400000);
  Wire.beginTransmission(T_ADDR);
  tactilOk = Wire.endTransmission() == 0;
  Serial.printf("[TACTIL] FT6336 %s\n", tactilOk ? "OK" : "NO RESPONDE");
}

bool leerTactil(int& x, int& y) {
  if (!tactilOk) return false;
  Wire.beginTransmission(T_ADDR);
  Wire.write(0x02);                                  // TD_STATUS + punto 1
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(T_ADDR, 5) != 5) return false;
  uint8_t n = Wire.read() & 0x0F, b[4];
  for (int i = 0; i < 4; i++) b[i] = Wire.read();
  if (n < 1 || n > 2) return false;
  int rx = ((b[0] & 0x0F) << 8) | b[1];               // coordenadas nativas (vertical 240x320)
  int ry = ((b[2] & 0x0F) << 8) | b[3];
#if ROTACION == 1
  x = ry;        y = 239 - rx;
#else
  x = 319 - ry;  y = rx;
#endif
  x = constrain(x, 0, ANCHO - 1);
  y = constrain(y, 0, ALTO - 1);
  return true;
}

// Máquina de estados del toque: presionar / arrastrar / repetir / soltar
uint32_t ultimoToque = 0;
bool atenuado = false;

void atenderTactil() {
  static bool tocando = false, ignorar = false, repetido = false;
  static uint32_t tInicio = 0, tRep = 0;
  static int ux = 0, uy = 0;
  static uint32_t tLect = 0;
  if (millis() - tLect < 15) return;
  tLect = millis();

  int x, y;
  bool t = leerTactil(x, y);
  if (t) {
    ultimoToque = millis();
    ux = x; uy = y;
    if (!tocando) {                                  // --- inicio del toque
      tocando = true;
      repetido = false;
      tInicio = tRep = millis();
      if (atenuado) {                                // el primer toque solo despierta
        atenuado = false;
        aplicarBrillo(brilloUsuario);
        ignorar = true;
        return;
      }
      ignorar = false;
      zonaPresionada = zonaEn(x, y);
      Serial.printf("[TACTIL] %d,%d zona %d\n", x, y, zonaPresionada);
      if (esDeslizador(zonaPresionada)) arrastrar(zonaPresionada, x);
      redibujar = true;
    } else if (!ignorar && zonaPresionada) {         // --- manteniendo
      if (esDeslizador(zonaPresionada)) arrastrar(zonaPresionada, x);
      else if (seRepite(zonaPresionada) && millis() - tInicio > 450 && millis() - tRep > 110) {
        tRep = millis();
        repetido = true;
        pulsar(zonaPresionada);
      }
    }
  } else if (tocando) {                              // --- soltar
    tocando = false;
    uint8_t id = zonaPresionada;
    zonaPresionada = 0;
    redibujar = true;
    if (!ignorar && id && !repetido && !esDeslizador(id) && zonaEn(ux, uy) == id) pulsar(id);
  }
}

// ================================================================= modo demo
bool demo = false;
ConfigLuz demoLuz;
ConfigBombas demoBombas;

void tickDemo() {
  static uint32_t t = 0;
  if (!demo || millis() - t < 1000) return;
  t = millis();
  if (lucesPend.activo) demoLuz = lucesPend.cfg;      // el "nodo" acepta los cambios
  if (bombasPend.activo) demoBombas = bombasPend.cfg;
  int m = minutosAhora();
  bool luz = demoLuz.modo == MODO_ON ||
             (demoLuz.modo == MODO_AUTO && m >= 0 &&
              (demoLuz.on < demoLuz.off ? (m >= demoLuz.on && m < demoLuz.off) : (m >= demoLuz.on || m < demoLuz.off)));
  JsonDocument d;
  d["t"] = "stat"; d["n"] = "luces"; d["modo"] = demoLuz.modo; d["on"] = demoLuz.on;
  d["off"] = demoLuz.off; d["luz"] = luz ? 1 : 0; d["hv"] = 1; d["rssi"] = -52;
  procesarStat(d, IPAddress(192, 168, 50, 21));
  d.clear();
  d["t"] = "stat"; d["n"] = "bombas"; d["rssi"] = -60;
  for (int i = 0; i < NUM_BOMBAS; i++) {
    d["on"][i] = demoBombas.on[i] ? 1 : 0; d["p"][i] = demoBombas.p[i]; d["q"][i] = 120.0;
  }
  procesarStat(d, IPAddress(192, 168, 50, 22));
  d.clear();
  d["t"] = "stat"; d["n"] = "ambiente"; d["temp"] = 26.3; d["hr"] = 68; d["lux"] = 18400; d["co2"] = 612;
  procesarStat(d, IPAddress(192, 168, 50, 11));
  d.clear();
  d["t"] = "stat"; d["n"] = "suelo"; d["ph"] = 6.4; d["ce"] = 1.2; d["hum"] = 24; d["temp"] = 21.8;
  procesarStat(d, IPAddress(192, 168, 50, 12));
}

// ================================================================= comandos serie
void enviarCaptura() {
  uint16_t* buf = (uint16_t*)lienzo.getPointer();
  Serial.print("\nIGRISCAP\n");
  Serial.flush();
  const size_t total = ANCHO * ALTO * 2;
  const uint8_t* p = (const uint8_t*)buf;
  for (size_t i = 0; i < total; i += 1024) {
    Serial.write(p + i, min((size_t)1024, total - i));
    Serial.flush();
  }
  Serial.print("\nFIN\n");
}

void atenderSerie() {
  static char linea[40];
  static uint8_t n = 0;
  while (Serial.available()) {
    char c = Serial.read();
    if (c != '\n' && c != '\r') { if (n < sizeof(linea) - 1) linea[n++] = c; continue; }
    if (!n) continue;
    linea[n] = 0;
    n = 0;
    int x, y;
    if (!strcmp(linea, "cap")) enviarCaptura();
    else if (!strcmp(linea, "demo")) {
      demo = !demo;
      demoBombas.on[0] = true; demoBombas.p[0] = 45;
      demoBombas.on[1] = true; demoBombas.p[1] = 70;
      demoBombas.p[2] = 20;
      if (!horaValida()) ajustarHora(10 * 3600 + 32 * 60);
      Serial.printf("[DEMO] %s\n", demo ? "activado" : "desactivado");
    } else if (sscanf(linea, "tap %d %d", &x, &y) == 2) {
      zonaPresionada = 0;
      uint8_t id = zonaEn(x, y);
      Serial.printf("[TAP] %d,%d zona %d\n", x, y, id);
      if (esDeslizador(id)) arrastrar(id, x);
      else if (id) pulsar(id);
      redibujar = true;
    }
  }
}

// ================================================================= carga inicial
float progreso = 0;

// Anima la barra hasta 'meta' mientras espera que 'listo' se cumpla (o se agote el tiempo)
bool etapa(const char* txt, float meta, uint32_t maxMs, bool (*listo)() = nullptr, uint32_t minMs = 350) {
  uint32_t t0 = millis();
  float desde = progreso;
  bool ok = false;
  while (true) {
    uint32_t dt = millis() - t0;
    ok = listo ? listo() : true;
    if ((ok && dt >= minMs) || dt >= maxMs) break;
    float k = listo ? min(1.0f, dt / (float)maxMs) : min(1.0f, dt / (float)minMs);
    progreso = desde + (meta - desde) * (1 - (1 - k) * (1 - k));
    dibujarCarga(progreso, txt);
    lienzo.pushSprite(0, 0);
    atenderRed();
    delay(10);
  }
  progreso = meta;
  dibujarCarga(progreso, txt);
  lienzo.pushSprite(0, 0);
  return ok;
}

bool lucesVisto() { atenderRed(); return enLinea(luces.n); }
bool bombasVisto() { atenderRed(); return enLinea(bombas.n); }

void pantallaDeCarga() {
  dibujarCarga(0, "Iniciando...");
  lienzo.pushSprite(0, 0);
  for (int b = 0; b <= brilloUsuario; b += 6) { aplicarBrillo(b); delay(12); }   // aparición suave
  aplicarBrillo(brilloUsuario);

  etapa("Iniciando pantalla táctil", 0.10f, 600);
  iniciarTactil();
  etapa("Cargando configuración", 0.18f, 400);

  char s[48];
  snprintf(s, sizeof(s), "Conectando a %s", WIFI_SSID);
  bool red = etapa(s, 0.55f, 12000, wifiOk);
  Serial.printf("[RED] WiFi %s  IP %s\n", red ? "conectado" : "NO conectado", miIP().toString().c_str());
  if (red) {
#if !MODO_AP
    etapa("Sincronizando hora", 0.68f, 4000, horaValida);
#endif
    etapa("Buscando Arduino de luces", 0.84f, 4500, lucesVisto);
    etapa("Buscando Arduino de bombas", 0.97f, 2500, bombasVisto);
    int n = enLinea(luces.n) + enLinea(bombas.n);
    snprintf(s, sizeof(s), "Listo  ·  %d de 2 nodos en línea", n);
  } else {
    strlcpy(s, "Sin red: se seguirá intentando", sizeof(s));
  }
  etapa(s, 1.0f, 900, nullptr, 900);
}

// ================================================================= setup / loop
void setup() {
  Serial.begin(115200);
  delay(100);
  Serial.println("\n=== IGRIS Pantalla ===");

  prefs.begin("igris", false);
  brilloUsuario = prefs.getUChar("brillo", BRILLO_DEFECTO);

  tft.begin();
  tft.setRotation(ROTACION);
  tft.invertDisplay(INVERTIR_COLOR);
  ledcAttach(PIN_BL, 5000, 8);
  aplicarBrillo(0);
  tft.fillScreen(TFT_WHITE);

  lienzo.setColorDepth(16);
  lienzo.setTextWrap(false, false);
  if (!lienzo.createSprite(ANCHO, ALTO)) {
    Serial.println("ERROR: sin memoria para el lienzo (¿PSRAM activada?)");
    while (true) delay(1000);
  }
  Serial.printf("[MEM] PSRAM %s, libre %u\n", psramFound() ? "si" : "no", ESP.getFreePsram());

  iniciarWiFi();
  pantallaDeCarga();
  ultimoToque = millis();
  irA(P_INICIO);
}

void loop() {
  atenderRed();
  atenderTactil();
  atenderSerie();
  tickDemo();

  // reposo: atenuar si nadie toca
  if (BRILLO_REPOSO && !atenuado && millis() - ultimoToque > REPOSO_MS) {
    atenuado = true;
    aplicarBrillo(min((int)BRILLO_REPOSO, (int)brilloUsuario));
  }

  // repintar cuando algo cambia, o cada segundo (reloj / "hace X s")
  static uint32_t ultDibujo = 0;
  if (redibujar || millis() - ultDibujo > 1000) {
    redibujar = false;
    ultDibujo = millis();
    dibujarPagina();
  }
  delay(2);
}
