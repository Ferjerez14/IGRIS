// =====================================================================
//  red.h - WiFi, hora y protocolo IGRIS (JSON sobre UDP, puerto 4210)
//
//  Los nodos (Arduino UNO R4 WiFi) son la "fuente de verdad": guardan su
//  configuración y siguen funcionando aunque la pantalla se apague.
//  La pantalla es un control remoto:
//    - escucha los "stat" que cada nodo difunde cada 2 s
//    - cuando el usuario cambia algo envía un "set" y lo reintenta hasta
//      que el "stat" del nodo confirma los nuevos valores
//    - cada 3 s difunde un "ping" con la hora local (sincroniza los relojes)
//  Ver README.md para el detalle de los mensajes.
// =====================================================================
#pragma once
#include <WiFi.h>
#include <WiFiUdp.h>
#include <ArduinoJson.h>
#include <time.h>
#include <sys/time.h>
#include <esp_sntp.h>
#include "config.h"

WiFiUDP udp;
const IPAddress DIFUSION(255, 255, 255, 255);
bool redibujar = true;               // alguna dato cambió -> repintar

// ---------------------------------------------------------------- estado
struct Nodo {
  bool visto = false;
  uint32_t ultimo = 0;
  IPAddress ip;
  int rssi = 0;
};
inline bool enLinea(const Nodo& n) { return n.visto && millis() - n.ultimo < 8000; }

// Luces de fotoperiodo
enum ModoLuz : uint8_t { MODO_AUTO = 0, MODO_ON = 1, MODO_OFF = 2 };
struct ConfigLuz { uint8_t modo = MODO_AUTO; uint16_t on = 6 * 60, off = 22 * 60; };
struct { Nodo n; ConfigLuz cfg; bool luz = false; bool horaOk = false; } luces;

// Bombas peristálticas (microbioma)
struct ConfigBombas { bool on[NUM_BOMBAS] = {}; uint8_t p[NUM_BOMBAS] = {}; };
struct { Nodo n; ConfigBombas cfg; float q[NUM_BOMBAS] = {}; } bombas;  // q = mL/min al 100 %

// Cambios del usuario que esperan confirmación del nodo
template <typename T> struct Pendiente {
  bool activo = false;
  uint32_t editado = 0, enviado = 0;
  T cfg;
};
Pendiente<ConfigLuz> lucesPend;
Pendiente<ConfigBombas> bombasPend;

// Sensores (los difunde la Raspberry u otro nodo, opcional)
struct {
  bool amb = false, suelo = false;
  uint32_t tAmb = 0, tSuelo = 0;
  float temp = NAN, hr = NAN, lux = NAN, co2 = NAN;
  float ph = NAN, ce = NAN, hum = NAN, tsuelo = NAN;
} sens;

// Aviso breve en pantalla
char aviso[48] = "";
uint32_t avisoHasta = 0;
void mostrarAviso(const char* s) {
  strlcpy(aviso, s, sizeof(aviso));
  avisoHasta = millis() + 3000;
  redibujar = true;
}

// Valores a mostrar: lo pendiente manda mientras se confirma
inline const ConfigLuz& cfgLuces() { return lucesPend.activo ? lucesPend.cfg : luces.cfg; }
inline const ConfigBombas& cfgBombas() { return bombasPend.activo ? bombasPend.cfg : bombas.cfg; }

// ---------------------------------------------------------------- hora
bool ntpActivo = false;        // la última hora vino por NTP

bool horaValida() { return time(nullptr) > 1700000000; }

// segundos desde 1970 contando la hora LOCAL como si fuera UTC (lo que usan los nodos)
int64_t epochLocal() {
  time_t t = time(nullptr);
  struct tm lt;
  localtime_r(&t, &lt);
  int y = lt.tm_year + 1900, m = lt.tm_mon + 1, d = lt.tm_mday;
  y -= m <= 2;                                   // días desde la época (algoritmo de H. Hinnant)
  int era = (y >= 0 ? y : y - 399) / 400;
  unsigned yoe = (unsigned)(y - era * 400);
  unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  int64_t dias = (int64_t)era * 146097 + (int64_t)doe - 719468;
  return dias * 86400 + lt.tm_hour * 3600 + lt.tm_min * 60 + lt.tm_sec;
}

int minutosAhora() {
  if (!horaValida()) return -1;
  time_t t = time(nullptr);
  struct tm lt;
  localtime_r(&t, &lt);
  return lt.tm_hour * 60 + lt.tm_min;
}

void ajustarHora(int deltaSeg) {          // ajuste manual desde "Sistema"
  struct timeval tv;
  time_t base = horaValida() ? time(nullptr) : 1735700400;   // 1-ene-2025 si no hay hora
  tv.tv_sec = base + deltaSeg;
  tv.tv_usec = 0;
  settimeofday(&tv, nullptr);
  ntpActivo = false;
  redibujar = true;
}

void textoHora(char* buf, size_t n, int minutos) {
  if (minutos < 0) strlcpy(buf, "--:--", n);
  else snprintf(buf, n, "%02d:%02d", (minutos / 60) % 24, minutos % 60);
}

// ---------------------------------------------------------------- WiFi
void iniciarWiFi() {
  WiFi.persistent(false);
#if MODO_AP
  WiFi.mode(WIFI_AP);
  WiFi.softAP(WIFI_SSID, WIFI_PASS);
  setenv("TZ", ZONA_HORARIA, 1);
  tzset();
#else
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
#if USAR_IP_FIJA
  WiFi.config(IPAddress(IP_PANTALLA), IPAddress(IP_GATEWAY), IPAddress(IP_MASCARA), IPAddress(IP_GATEWAY));
#endif
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  sntp_set_time_sync_notification_cb([](struct timeval*) { ntpActivo = true; });
  configTzTime(ZONA_HORARIA, SERVIDOR_NTP, SERVIDOR_NTP2);
#endif
  udp.begin(PUERTO_UDP);
}

bool wifiOk() {
#if MODO_AP
  return true;
#else
  return WiFi.status() == WL_CONNECTED;
#endif
}

IPAddress miIP() {
#if MODO_AP
  return WiFi.softAPIP();
#else
  return WiFi.localIP();
#endif
}

// ---------------------------------------------------------------- envío
void enviar(JsonDocument& doc, IPAddress ip) {
  char buf[256];
  size_t n = serializeJson(doc, buf, sizeof(buf));
  udp.beginPacket(ip, PUERTO_UDP);
  udp.write((const uint8_t*)buf, n);
  udp.endPacket();
  Serial.printf("[UDP>] %s %s\n", ip.toString().c_str(), buf);
}

void enviarPing(IPAddress ip) {
  JsonDocument d;
  d["t"] = "ping";
  d["n"] = "pantalla";
  if (horaValida()) {
    d["loc"] = epochLocal();
    d["utc"] = (int64_t)time(nullptr);
  }
  enviar(d, ip);
}

IPAddress destino(const Nodo& n) { return enLinea(n) ? n.ip : DIFUSION; }

void enviarLuces() {
  JsonDocument d;
  d["t"] = "set";
  d["n"] = "luces";
  d["modo"] = lucesPend.cfg.modo;
  d["on"] = lucesPend.cfg.on;
  d["off"] = lucesPend.cfg.off;
  enviar(d, destino(luces.n));
}

void enviarBombas() {
  JsonDocument d;
  d["t"] = "set";
  d["n"] = "bombas";
  JsonArray on = d["on"].to<JsonArray>();
  JsonArray p = d["p"].to<JsonArray>();
  for (int i = 0; i < NUM_BOMBAS; i++) { on.add(bombasPend.cfg.on[i] ? 1 : 0); p.add(bombasPend.cfg.p[i]); }
  enviar(d, destino(bombas.n));
}

// Llamar después de modificar lucesPend.cfg / bombasPend.cfg
void editarLuces(const ConfigLuz& c) {
  lucesPend.cfg = c;
  if (!lucesPend.activo) lucesPend.enviado = 0;
  lucesPend.activo = true;
  lucesPend.editado = millis();
  redibujar = true;
}
void editarBombas(const ConfigBombas& c) {
  bombasPend.cfg = c;
  if (!bombasPend.activo) bombasPend.enviado = 0;
  bombasPend.activo = true;
  bombasPend.editado = millis();
  redibujar = true;
}

bool igualLuces(const ConfigLuz& a, const ConfigLuz& b) { return a.modo == b.modo && a.on == b.on && a.off == b.off; }
bool igualBombas(const ConfigBombas& a, const ConfigBombas& b) {
  for (int i = 0; i < NUM_BOMBAS; i++) if (a.on[i] != b.on[i] || a.p[i] != b.p[i]) return false;
  return true;
}

// Reintento de cambios pendientes hasta que el nodo los confirme
template <typename T, typename F>
void gestionarPendiente(Pendiente<T>& pend, const Nodo& n, F enviarFn, const char* nombre) {
  if (!pend.activo) return;
  uint32_t ahora = millis();
  if (ahora - pend.editado < 250) return;                 // espera a que el dedo se suelte
  if (ahora - pend.editado > 12000) {                     // sin confirmación
    pend.activo = false;
    char s[48];
    snprintf(s, sizeof(s), "Sin respuesta del nodo %s", nombre);
    mostrarAviso(s);
    return;
  }
  if (pend.enviado == 0 || ahora - pend.enviado > 800) {
    enviarFn();
    pend.enviado = ahora;
  }
}

// ---------------------------------------------------------------- recepción
float leerNum(JsonVariantConst v) { return v.isNull() ? NAN : v.as<float>(); }

void procesarStat(JsonDocument& d, IPAddress ip) {
  const char* n = d["n"] | "";
  Nodo* nodo = nullptr;
  if (!strcmp(n, "luces")) {
    nodo = &luces.n;
    luces.cfg.modo = d["modo"] | 0;
    luces.cfg.on = d["on"] | 0;
    luces.cfg.off = d["off"] | 0;
    luces.luz = d["luz"].as<bool>();
    luces.horaOk = d["hv"].as<bool>();
    if (lucesPend.activo && igualLuces(lucesPend.cfg, luces.cfg)) lucesPend.activo = false;
    if (!luces.horaOk && horaValida()) enviarPing(ip);     // el nodo no sabe la hora: dársela
  } else if (!strcmp(n, "bombas")) {
    nodo = &bombas.n;
    for (int i = 0; i < NUM_BOMBAS; i++) {
      bombas.cfg.on[i] = d["on"][i].as<bool>();
      bombas.cfg.p[i] = d["p"][i] | 0;
      bombas.q[i] = d["q"][i] | 0.0f;
    }
    if (bombasPend.activo && igualBombas(bombasPend.cfg, bombas.cfg)) bombasPend.activo = false;
  } else if (!strcmp(n, "ambiente")) {
    sens.amb = true; sens.tAmb = millis();
    sens.temp = leerNum(d["temp"]); sens.hr = leerNum(d["hr"]);
    sens.lux = leerNum(d["lux"]);   sens.co2 = leerNum(d["co2"]);
  } else if (!strcmp(n, "suelo")) {
    sens.suelo = true; sens.tSuelo = millis();
    sens.ph = leerNum(d["ph"]);   sens.ce = leerNum(d["ce"]);
    sens.hum = leerNum(d["hum"]); sens.tsuelo = leerNum(d["temp"]);
  }
  if (nodo) {
    bool antes = enLinea(*nodo);
    nodo->visto = true;
    nodo->ultimo = millis();
    nodo->ip = ip;
    nodo->rssi = d["rssi"] | 0;
    if (!antes) Serial.printf("[RED] nodo %s en línea (%s)\n", n, ip.toString().c_str());
  }
  redibujar = true;
}

void atenderRed() {
  int len;
  while ((len = udp.parsePacket()) > 0) {
    char buf[384];
    int n = udp.read(buf, sizeof(buf) - 1);
    if (n <= 0) continue;
    buf[n] = 0;
    IPAddress ip = udp.remoteIP();
    if (ip == miIP()) continue;                      // nuestro propio broadcast
    JsonDocument d;
    if (deserializeJson(d, buf)) continue;
    const char* t = d["t"] | "";
    if (!strcmp(t, "stat")) procesarStat(d, ip);
  }

  static uint32_t ultPing = 0;
  if (wifiOk() && millis() - ultPing > 3000) {
    ultPing = millis();
    enviarPing(DIFUSION);
  }
  gestionarPendiente(lucesPend, luces.n, enviarLuces, "luces");
  gestionarPendiente(bombasPend, bombas.n, enviarBombas, "bombas");

  // detectar nodos que se caen para refrescar los indicadores
  static bool lucesAntes = false, bombasAntes = false;
  if (enLinea(luces.n) != lucesAntes) { lucesAntes = !lucesAntes; redibujar = true; }
  if (enLinea(bombas.n) != bombasAntes) { bombasAntes = !bombasAntes; redibujar = true; }
}
