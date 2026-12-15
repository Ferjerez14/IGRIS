/*
  =====================================================================
   IGRIS_Bombas_R4.ino  -  Nodo de bombas peristálticas (microbioma)
   Placa: Arduino UNO R4 WiFi
  =====================================================================
   - Controla 3 bombas peristálticas con PWM (0-100 % de flujo) a través
     de un driver de motor (TB6612FNG, L298N, DRV8871 o MOSFET IRLZ44N).
   - Recibe órdenes de la pantalla IGRIS por WiFi (UDP) y de la Raspberry
     Pi por USB: el MISMO JSON por ambas vías.
   - Informa su estado cada 2 s. La matriz LED muestra una barra por bomba.

   Mensajes (una línea JSON):
     recibe  {"t":"set","n":"bombas","on":[1,0,1],"p":[45,70,20]}
               on: bomba encendida (1) o detenida (0)   p: flujo en %
     recibe  {"t":"cal","n":"bombas","i":0,"q":118.5}
               calibra: mL/min que entrega la bomba i al 100 %
     envía   {"t":"stat","n":"bombas","on":[1,0,1],"p":[45,70,20],
              "q":[120,120,120],"rssi":-60}

   Calibración: pon la bomba al 100 % durante 1 minuto sobre una probeta,
   mide los mL y envía {"t":"cal","n":"bombas","i":0,"q":<mL medidos>}.

   Librerías: ArduinoJson (Gestor de librerías). El resto viene con la placa.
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
IPAddress IP_NODO(192, 168, 50, 22);
IPAddress IP_GATEWAY(192, 168, 50, 1);   // Raspberry Pi
IPAddress IP_MASCARA(255, 255, 255, 0);

#define NUM_BOMBAS 3
const uint8_t PIN_BOMBA[NUM_BOMBAS] = { 3, 5, 6 };      // a PWMA/ENA del driver (pines PWM)
// Pines de dirección del driver (IN1/IN2 o AIN1/AIN2). -1 = no usado (cableado fijo)
const int8_t PIN_IN1[NUM_BOMBAS] = { 2, 4, 8 };
const int8_t PIN_IN2[NUM_BOMBAS] = { -1, -1, -1 };
const float Q_DEFECTO = 100.0;        // mL/min al 100 % hasta calibrar
#define PWM_MINIMO 70                  // PWM mínimo (de 255) para que el motor gire
#define ARRANCAR_DETENIDAS true        // al encender el Arduino las bombas parten detenidas
#define SIN_CONTACTO_MS 0              // >0: detiene todo si no hay pantalla/Raspberry en ese tiempo
// =============================================================

struct Config {
  uint32_t magia;
  uint8_t on[NUM_BOMBAS];
  uint8_t p[NUM_BOMBAS];
  float q[NUM_BOMBAS];
};
const uint32_t MAGIA = 0x49474232;   // "IGB2"
Config cfg;

WiFiUDP udp;
ArduinoLEDMatrix matriz;
const IPAddress DIFUSION(255, 255, 255, 255);
IPAddress ipPantalla;
bool hayPantalla = false;
uint32_t ultimoContacto = 0;

// ---------------------------------------------------------------- EEPROM
void guardar() { EEPROM.put(0, cfg); }

void cargar() {
  EEPROM.get(0, cfg);
  bool ok = cfg.magia == MAGIA;
  for (int i = 0; ok && i < NUM_BOMBAS; i++) ok = cfg.p[i] <= 100 && cfg.q[i] > 0 && cfg.q[i] < 10000;
  if (!ok) {
    cfg.magia = MAGIA;
    for (int i = 0; i < NUM_BOMBAS; i++) { cfg.on[i] = 0; cfg.p[i] = 50; cfg.q[i] = Q_DEFECTO; }
    guardar();
  }
  if (ARRANCAR_DETENIDAS) for (int i = 0; i < NUM_BOMBAS; i++) cfg.on[i] = 0;
}

// ---------------------------------------------------------------- bombas
void dibujarMatriz() {
  uint8_t f[8][12] = {};
  for (int i = 0; i < NUM_BOMBAS && i < 3; i++) {
    int alto = cfg.on[i] ? max(1, (cfg.p[i] * 8 + 50) / 100) : 0;
    for (int y = 0; y < 8; y++)
      for (int x = i * 4; x < i * 4 + 3; x++) f[y][x] = (7 - y) < alto;
    if (!cfg.on[i]) f[7][i * 4 + 1] = 1;                 // punto = detenida
  }
  if (WiFi.status() != WL_CONNECTED) f[0][11] = 1;     // esquina = sin WiFi
  matriz.renderBitmap(f, 8, 12);
}

void aplicar() {
  for (int i = 0; i < NUM_BOMBAS; i++) {
    int pwm = 0;
    if (cfg.on[i] && cfg.p[i] > 0) pwm = map(cfg.p[i], 1, 100, PWM_MINIMO, 255);
    analogWrite(PIN_BOMBA[i], pwm);
  }
  dibujarMatriz();
}

// ---------------------------------------------------------------- mensajes
void enviarEstado() {
  JsonDocument d;
  d["t"] = "stat";
  d["n"] = "bombas";
  JsonArray on = d["on"].to<JsonArray>();
  JsonArray p = d["p"].to<JsonArray>();
  JsonArray q = d["q"].to<JsonArray>();
  for (int i = 0; i < NUM_BOMBAS; i++) { on.add(cfg.on[i]); p.add(cfg.p[i]); q.add(cfg.q[i]); }
  d["rssi"] = WiFi.RSSI();
  char buf[220];
  size_t n = serializeJson(d, buf, sizeof(buf));
  Serial.println(buf);
  if (WiFi.status() != WL_CONNECTED) return;
  udp.beginPacket(DIFUSION, PUERTO_UDP);
  udp.write((const uint8_t*)buf, n);
  udp.endPacket();
  if (hayPantalla) {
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
  ultimoContacto = millis();

  if (!strcmp(t, "ping")) {
    if (desdeRed && !strcmp(n, "pantalla")) { ipPantalla = udp.remoteIP(); hayPantalla = true; }
    return;
  }
  if (strcmp(n, "bombas")) { if (!strcmp(t, "get")) enviarEstado(); return; }

  if (!strcmp(t, "set")) {
    Config nueva = cfg;
    for (int i = 0; i < NUM_BOMBAS; i++) {
      if (!d["on"][i].isNull()) nueva.on[i] = d["on"][i].as<int>() ? 1 : 0;
      if (!d["p"][i].isNull()) nueva.p[i] = constrain(d["p"][i].as<int>(), 0, 100);
    }
    if (memcmp(&nueva, &cfg, sizeof(cfg))) { cfg = nueva; guardar(); }
    aplicar();
    enviarEstado();
  } else if (!strcmp(t, "cal")) {
    int i = d["i"] | -1;
    float q = d["q"] | 0.0f;
    if (i >= 0 && i < NUM_BOMBAS && q > 0 && q < 10000) { cfg.q[i] = q; guardar(); }
    enviarEstado();
  } else if (!strcmp(t, "get")) {
    enviarEstado();
  }
}

// ---------------------------------------------------------------- WiFi
void conectarWiFi() {
  if (WiFi.status() == WL_NO_MODULE) { Serial.println(F("# ERROR: modulo WiFi no responde")); return; }
  Serial.print(F("# conectando a ")); Serial.println(WIFI_SSID);
#if USAR_IP_FIJA
  WiFi.config(IP_NODO, IP_GATEWAY, IP_GATEWAY, IP_MASCARA);   // ip, dns, gateway, máscara
#endif
  WiFi.begin(WIFI_SSID, WIFI_PASS);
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
  if (ok != antes) dibujarMatriz();
  antes = ok;
}

// ---------------------------------------------------------------- setup / loop
void setup() {
  Serial.begin(115200);
  for (int i = 0; i < NUM_BOMBAS; i++) {
    pinMode(PIN_BOMBA[i], OUTPUT);
    analogWrite(PIN_BOMBA[i], 0);
    if (PIN_IN1[i] >= 0) { pinMode(PIN_IN1[i], OUTPUT); digitalWrite(PIN_IN1[i], HIGH); }
    if (PIN_IN2[i] >= 0) { pinMode(PIN_IN2[i], OUTPUT); digitalWrite(PIN_IN2[i], LOW); }
  }
  matriz.begin();
  cargar();
  aplicar();
  Serial.println(F("# IGRIS nodo BOMBAS"));
  conectarWiFi();
  ultimoContacto = millis();
}

void loop() {
  revisarWiFi();

  int len = udp.parsePacket();
  if (len > 0) {
    char buf[300];
    int n = udp.read(buf, sizeof(buf) - 1);
    if (n > 0) { buf[n] = 0; procesar(buf, true); }
  }

  static char linea[300];
  static uint16_t nl = 0;
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\n' || c == '\r') { if (nl) { linea[nl] = 0; procesar(linea, false); nl = 0; } }
    else if (nl < sizeof(linea) - 1) linea[nl++] = c;
  }

  // seguridad opcional: sin noticias de nadie -> detener
  if (SIN_CONTACTO_MS > 0 && millis() - ultimoContacto > SIN_CONTACTO_MS) {
    bool alguna = false;
    for (int i = 0; i < NUM_BOMBAS; i++) { alguna |= cfg.on[i]; cfg.on[i] = 0; }
    if (alguna) { Serial.println(F("# sin contacto: bombas detenidas")); aplicar(); }
    ultimoContacto = millis();
  }

  static uint32_t ultEstado = 0;
  if (millis() - ultEstado > 2000) { ultEstado = millis(); enviarEstado(); }
}
