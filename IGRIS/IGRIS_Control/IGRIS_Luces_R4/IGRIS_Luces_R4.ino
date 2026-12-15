/*
  =====================================================================
   IGRIS_Luces_R4.ino  -  Nodo de luces de fotoperiodo
   Placa: Arduino UNO R4 WiFi
  =====================================================================
   - Enciende/apaga el relé de las luces según el horario (modo AUTO) o
     en forma fija (ON / OFF).
   - Es autónomo: guarda la configuración en EEPROM y sigue funcionando
     aunque la pantalla o la Raspberry estén apagadas.
   - Recibe órdenes por WiFi (UDP, desde la pantalla IGRIS) y por el
     puerto USB (desde la Raspberry Pi): el MISMO JSON por ambas vías.
   - Informa su estado cada 2 s por WiFi (difusión) y por USB.
   - La matriz LED muestra un sol (luz encendida) o una luna (apagada).

   Mensajes (una línea JSON):
     recibe  {"t":"set","n":"luces","modo":0,"on":360,"off":1320}
               modo: 0 = AUTO, 1 = ON fijo, 2 = OFF fijo
               on/off: minutos desde medianoche (360 = 06:00)
     recibe  {"t":"ping","loc":<epoch hora local>,"utc":<epoch UTC>}   (hora)
     envía   {"t":"stat","n":"luces","modo":0,"on":360,"off":1320,
              "luz":1,"hv":1,"min":615,"rssi":-55}
               luz: relé encendido   hv: tiene hora válida   min: hora actual

   Librerías: ArduinoJson (Gestor de librerías). WiFiS3, EEPROM y
   Arduino_LED_Matrix vienen con la placa UNO R4.
*/
#include <WiFiS3.h>
#include <WiFiUdp.h>
#include <EEPROM.h>
#include <ArduinoJson.h>
#include "Arduino_LED_Matrix.h"

// ======================= CONFIGURACIÓN =======================
#define WIFI_SSID   "IGRIS-CAMPO"        // igual que en la pantalla
#define WIFI_PASS   "igrisadmin"
#define PUERTO_UDP  4210
#define USAR_IP_FIJA 1
IPAddress IP_NODO(192, 168, 50, 21);
IPAddress IP_GATEWAY(192, 168, 50, 1);   // Raspberry Pi
IPAddress IP_MASCARA(255, 255, 255, 0);

#define PIN_RELE          7
#define RELE_ACTIVO_ALTO  true   // muchos módulos de relé se activan con LOW: pon false
// =============================================================

enum { MODO_AUTO = 0, MODO_ON = 1, MODO_OFF = 2 };

struct Config {
  uint32_t magia;
  uint8_t modo;
  uint16_t on, off;          // minutos desde medianoche
  int32_t offsetUTC;         // hora local - UTC (s), para usar la hora de internet
};
const uint32_t MAGIA = 0x49475231;   // "IGR1"
Config cfg;

WiFiUDP udp;
ArduinoLEDMatrix matriz;
const IPAddress DIFUSION(255, 255, 255, 255);
IPAddress ipPantalla;
bool hayPantalla = false;

// hora local mantenida con millis() y corregida con cada ping
bool horaOk = false;
uint32_t locBase = 0, msBase = 0;
bool luz = false;

// ---------------------------------------------------------------- hora
uint32_t ahoraLocal() { return locBase + (millis() - msBase) / 1000; }
int minutosDelDia() { return horaOk ? (ahoraLocal() % 86400UL) / 60 : -1; }

void fijarHora(uint32_t loc) {
  locBase = loc;
  msBase = millis();
  horaOk = true;
}

// ---------------------------------------------------------------- EEPROM
void guardar() { EEPROM.put(0, cfg); }

void cargar() {
  EEPROM.get(0, cfg);
  if (cfg.magia != MAGIA || cfg.modo > 2 || cfg.on >= 1440 || cfg.off >= 1440) {
    cfg = { MAGIA, MODO_AUTO, 6 * 60, 22 * 60, -3 * 3600 };   // 06:00 - 22:00
    guardar();
  }
}

// ---------------------------------------------------------------- luces
bool dentroDelHorario(int m) {
  if (cfg.on == cfg.off) return false;
  if (cfg.on < cfg.off) return m >= cfg.on && m < cfg.off;
  return m >= cfg.on || m < cfg.off;         // cruza la medianoche
}

// Matriz LED 8x12: '#' encendido
const char* SOL[8] = {
  ".....##.....",
  "..#......#..",
  "....####....",
  "#..######..#",
  "#..######..#",
  "....####....",
  "..#......#..",
  ".....##.....",
};
const char* LUNA[8] = {
  "....###.....",
  "...##.......",
  "..##........",
  "..##........",
  "..##.....#..",
  "..##....##..",
  "...##..##...",
  "....####....",
};

void dibujarMatriz() {
  static int8_t ultimo = -1;
  int8_t estado = (luz ? 1 : 0) | ((WiFi.status() == WL_CONNECTED) ? 2 : 0);
  if (estado == ultimo) return;
  ultimo = estado;
  uint8_t f[8][12];
  const char** dib = luz ? SOL : LUNA;
  for (int y = 0; y < 8; y++)
    for (int x = 0; x < 12; x++) f[y][x] = dib[y][x] == '#';
  if (!(estado & 2)) f[0][11] = 1;           // punto en la esquina = sin WiFi
  matriz.renderBitmap(f, 8, 12);
}

void aplicar() {
  int m = minutosDelDia();
  bool nueva;
  if (cfg.modo == MODO_ON) nueva = true;
  else if (cfg.modo == MODO_OFF) nueva = false;
  else nueva = horaOk && dentroDelHorario(m);   // sin hora: apagado por seguridad
  if (nueva != luz) {
    luz = nueva;
    Serial.print(F("# luz ")); Serial.println(luz ? F("ENCENDIDA") : F("APAGADA"));
  }
  digitalWrite(PIN_RELE, (luz == RELE_ACTIVO_ALTO) ? HIGH : LOW);
  dibujarMatriz();
}

// ---------------------------------------------------------------- mensajes
void enviarEstado() {
  JsonDocument d;
  d["t"] = "stat";
  d["n"] = "luces";
  d["modo"] = cfg.modo;
  d["on"] = cfg.on;
  d["off"] = cfg.off;
  d["luz"] = luz ? 1 : 0;
  d["hv"] = horaOk ? 1 : 0;
  d["min"] = minutosDelDia();
  d["rssi"] = WiFi.RSSI();
  char buf[200];
  size_t n = serializeJson(d, buf, sizeof(buf));
  Serial.println(buf);                                    // Raspberry Pi por USB
  if (WiFi.status() != WL_CONNECTED) return;
  udp.beginPacket(DIFUSION, PUERTO_UDP);                  // cualquiera en la red
  udp.write((const uint8_t*)buf, n);
  udp.endPacket();
  if (hayPantalla) {                                      // y directo a la pantalla
    udp.beginPacket(ipPantalla, PUERTO_UDP);
    udp.write((const uint8_t*)buf, n);
    udp.endPacket();
  }
}

void procesar(const char* txt, bool desdeRed) {
  JsonDocument d;
  if (deserializeJson(d, txt)) return;
  const char* t = d["t"] | "";
  const char* n = d["n"] | "";

  if (!strcmp(t, "ping")) {                                // hora desde la pantalla / Raspberry
    if (desdeRed && !strcmp(n, "pantalla")) { ipPantalla = udp.remoteIP(); hayPantalla = true; }
    if (!d["loc"].isNull()) {
      uint32_t loc = d["loc"].as<uint32_t>();
      fijarHora(loc);
      if (!d["utc"].isNull()) {
        int32_t off = (int32_t)(loc - d["utc"].as<uint32_t>());
        if (off != cfg.offsetUTC) { cfg.offsetUTC = off; guardar(); }
      }
    }
    return;
  }
  if (!strcmp(t, "set") && !strcmp(n, "luces")) {
    Config nueva = cfg;
    if (!d["modo"].isNull()) nueva.modo = constrain(d["modo"].as<int>(), 0, 2);
    if (!d["on"].isNull()) nueva.on = constrain(d["on"].as<int>(), 0, 1439);
    if (!d["off"].isNull()) nueva.off = constrain(d["off"].as<int>(), 0, 1439);
    if (memcmp(&nueva, &cfg, sizeof(cfg))) { cfg = nueva; guardar(); }
    aplicar();
    enviarEstado();                                         // confirmación inmediata
    return;
  }
  if (!strcmp(t, "get")) enviarEstado();
}

// ---------------------------------------------------------------- WiFi
void conectarWiFi() {
  if (WiFi.status() == WL_NO_MODULE) { Serial.println(F("# ERROR: modulo WiFi no responde")); return; }
  Serial.print(F("# conectando a ")); Serial.println(WIFI_SSID);
#if USAR_IP_FIJA
  WiFi.config(IP_NODO, IP_GATEWAY, IP_GATEWAY, IP_MASCARA);   // ip, dns, gateway, máscara
#endif
  WiFi.begin(WIFI_SSID, WIFI_PASS);                            // bloquea unos segundos
  if (WiFi.status() == WL_CONNECTED) {
    udp.begin(PUERTO_UDP);
    Serial.print(F("# WiFi OK, IP ")); Serial.println(WiFi.localIP());
  }
}

void revisarWiFi() {
  static uint32_t ult = 0;
  static bool antes = false;
  bool ok = WiFi.status() == WL_CONNECTED;
  if (!ok && millis() - ult > 15000) {
    ult = millis();
    conectarWiFi();
    ok = WiFi.status() == WL_CONNECTED;
  }
  if (ok && !antes) udp.begin(PUERTO_UDP);
  antes = ok;
  // sin pantalla: intentar la hora de internet (si la Raspberry comparte internet)
  static uint32_t ultNtp = 0;
  if (ok && !horaOk && millis() - ultNtp > 30000) {
    ultNtp = millis();
    unsigned long utc = WiFi.getTime();
    if (utc > 1700000000UL) {
      fijarHora(utc + cfg.offsetUTC);
      Serial.println(F("# hora obtenida de internet"));
    }
  }
}

// ---------------------------------------------------------------- setup / loop
void setup() {
  Serial.begin(115200);
  pinMode(PIN_RELE, OUTPUT);
  digitalWrite(PIN_RELE, RELE_ACTIVO_ALTO ? LOW : HIGH);    // apagado al arrancar
  matriz.begin();
  cargar();
  Serial.println(F("# IGRIS nodo LUCES"));
  conectarWiFi();
  aplicar();
}

void loop() {
  revisarWiFi();

  // UDP
  int len = udp.parsePacket();
  if (len > 0) {
    char buf[300];
    int n = udp.read(buf, sizeof(buf) - 1);
    if (n > 0) { buf[n] = 0; procesar(buf, true); }
  }

  // USB (Raspberry Pi)
  static char linea[300];
  static uint16_t nl = 0;
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\n' || c == '\r') { if (nl) { linea[nl] = 0; procesar(linea, false); nl = 0; } }
    else if (nl < sizeof(linea) - 1) linea[nl++] = c;
  }

  static uint32_t ultAplicar = 0, ultEstado = 0;
  if (millis() - ultAplicar > 1000) { ultAplicar = millis(); aplicar(); }
  if (millis() - ultEstado > 2000) { ultEstado = millis(); enviarEstado(); }
}
