/*
 * IGRIS - Nodo de humedad de suelo (4 cajas / 8 sensores)
 * Placa: ESP32-S3-WROOM-1 N16R8
 *
 * Arduino IDE: "USB CDC On Boot" = Disabled y usar el puerto USB marcado "UART".
 * Monitor serie a 115200. La calibración se hace desde el dashboard HTML.
 *
 * Salida (una línea JSON cada 500 ms):
 *   {"t":123,"s":[{"raw":2310,"mv":1862,"cal":false,"pct":null}, ...]}
 * Comandos (desde el dashboard):
 *   G                          -> envía la calibración guardada
 *   C <i> <n> <pct0> <mv0> ... -> calibra el sensor i (0-7) con n puntos
 *   B <i|*>                    -> borra la calibración
 */

#include <WiFi.h>         // Solo para IPAddress (el WiFi aún NO se usa)
#include <Preferences.h>  // Memoria no volátil (NVS)

// ===== Red IGRIS-CAMPO (la Raspberry Pi actúa como router/AP) =====
// REFERENCIA FUTURA: por ahora no se usa, se modificará más adelante.
#define WIFI_SSID   "IGRIS-CAMPO"
#define WIFI_PASS   "igrisadmin"             // clave WPA2 del AP de la Raspberry
#define NODE_ID     "suelo"                  // nombre del nodo en el servidor
const IPAddress NODE_IP(192, 168, 50, 12);   // IP estática (rango libre .11-.99)
const IPAddress GATEWAY(192, 168, 50, 1);    // Raspberry Pi
const IPAddress SUBNET(255, 255, 255, 0);
const char *INGEST_URL = "http://192.168.50.1:8080/ingest?node=" NODE_ID;

// ===== Sensores =====
const int N_SENSORES = 8;
// Orden: caja 1 (sup, inf), caja 2 (sup, inf), caja 3 (sup, inf), caja 4 (sup, inf)
const int PINES[N_SENSORES] = {1, 2, 4, 5, 6, 7, 8, 9};
const int MAX_PUNTOS = 8;                 // Puntos máximos de calibración por sensor
const int MUESTRAS = 32;                  // Muestras promediadas por lectura
const unsigned long PERIODO_MS = 500;     // Cada cuánto se envía una lectura

// ===== Calibración: n puntos (pct, mV) por sensor; n < 2 = NO CALIBRADO =====
struct Cal { uint8_t n; float p[MAX_PUNTOS]; float mv[MAX_PUNTOS]; };
Cal cal[N_SENSORES];
Preferences prefs;
float mvProm[N_SENSORES];
int rawProm[N_SENSORES];
unsigned long ultimo = 0;

String nombreSensor(int i) { return "C" + String(i / 2 + 1) + ((i % 2 == 0) ? "S" : "I"); }
bool estaCalibrado(int i) { return cal[i].n >= 2; }

void guardarCal() { prefs.putBytes("cal2", cal, sizeof(cal)); }
void cargarCal() {
  memset(cal, 0, sizeof(cal));
  if (prefs.getBytesLength("cal2") == sizeof(cal)) prefs.getBytes("cal2", cal, sizeof(cal));
}

// ---------- Lectura promediada ----------
void leerSensor(int i) {
  long sumaRaw = 0, sumaMv = 0;
  for (int m = 0; m < MUESTRAS; m++) {
    sumaRaw += analogRead(PINES[i]);
    sumaMv += analogReadMilliVolts(PINES[i]);
    delayMicroseconds(100);
  }
  rawProm[i] = sumaRaw / MUESTRAS;
  mvProm[i] = (float)sumaMv / MUESTRAS;
}

// ---------- Validación: pct estrictamente creciente y mV monótono ----------
bool calValida(const Cal &c) {
  if (c.n < 2 || c.n > MAX_PUNTOS) return false;
  bool cre = c.mv[c.n - 1] > c.mv[0];
  for (int k = 0; k < c.n - 1; k++) {
    if (c.p[k + 1] <= c.p[k]) return false;
    if (cre ? (c.mv[k + 1] <= c.mv[k]) : (c.mv[k + 1] >= c.mv[k])) return false;
  }
  return true;
}

// ---------- mV -> % por interpolación lineal entre puntos ----------
float aPorcentaje(int i, float mv) {
  const Cal &c = cal[i];
  int n = c.n;
  bool cre = c.mv[n - 1] > c.mv[0];
  if (cre ? (mv <= c.mv[0]) : (mv >= c.mv[0])) return c.p[0];          // fuera de rango: satura
  if (cre ? (mv >= c.mv[n - 1]) : (mv <= c.mv[n - 1])) return c.p[n - 1];
  for (int k = 0; k < n - 1; k++) {
    float a = c.mv[k], b = c.mv[k + 1];
    if (cre ? (mv >= a && mv <= b) : (mv <= a && mv >= b))
      return c.p[k] + (mv - a) / (b - a) * (c.p[k + 1] - c.p[k]);
  }
  return c.p[n - 1];
}

// ---------- Salida JSON ----------
void enviarLectura() {
  Serial.printf("{\"t\":%lu,\"s\":[", millis());
  for (int i = 0; i < N_SENSORES; i++) {
    leerSensor(i);
    if (i) Serial.print(',');
    Serial.printf("{\"raw\":%d,\"mv\":%.0f,\"cal\":%s,\"pct\":", rawProm[i], mvProm[i], estaCalibrado(i) ? "true" : "false");
    if (estaCalibrado(i)) Serial.printf("%.1f}", aPorcentaje(i, mvProm[i]));
    else Serial.print("null}");
  }
  Serial.println("]}");
}

void enviarCal() {
  Serial.print("{\"cal\":[");
  for (int i = 0; i < N_SENSORES; i++) {
    if (i) Serial.print(',');
    Serial.print('[');
    for (int k = 0; k < cal[i].n; k++) {
      if (k) Serial.print(',');
      Serial.printf("[%.2f,%.0f]", cal[i].p[k], cal[i].mv[k]);
    }
    Serial.print(']');
  }
  Serial.println("]}");
}

void evento(const char *tipo, const char *msg) { Serial.printf("{\"ev\":\"%s\",\"msg\":\"%s\"}\n", tipo, msg); }

// ---------- Comandos ----------
char *sig(char **sv) { return strtok_r(NULL, " \r\n", sv); }

void procesar(char *linea) {
  char *sv;
  char *t = strtok_r(linea, " \r\n", &sv);
  if (!t) return;

  if (t[0] == 'G') { enviarCal(); return; }

  if (t[0] == 'B') {
    char *a = sig(&sv);
    if (!a) { evento("err", "falta el sensor"); return; }
    if (a[0] == '*') memset(cal, 0, sizeof(cal));
    else {
      int i = atoi(a);
      if (i < 0 || i >= N_SENSORES) { evento("err", "sensor invalido"); return; }
      memset(&cal[i], 0, sizeof(Cal));
    }
    guardarCal();
    evento("ok", "calibracion borrada");
    enviarCal();
    return;
  }

  if (t[0] == 'C') {
    char *a = sig(&sv), *b = sig(&sv);
    if (!a || !b) { evento("err", "faltan datos"); return; }
    int i = atoi(a), n = atoi(b);
    if (i < 0 || i >= N_SENSORES || n < 2 || n > MAX_PUNTOS) { evento("err", "sensor o n invalido"); return; }
    Cal c;
    memset(&c, 0, sizeof(c));
    c.n = n;
    for (int k = 0; k < n; k++) {
      char *p = sig(&sv), *m = sig(&sv);
      if (!p || !m) { evento("err", "faltan puntos"); return; }
      c.p[k] = atof(p);
      c.mv[k] = atof(m);
    }
    if (!calValida(c)) { evento("err", "puntos invalidos: % creciente y mV monotono"); return; }
    cal[i] = c;
    guardarCal();
    evento("ok", "calibracion guardada");
    enviarCal();
    return;
  }
  evento("err", "comando desconocido");
}

// ---------- Setup / loop ----------
void setup() {
  Serial.begin(115200);
  delay(500);
  analogReadResolution(12);       // 0-4095
  analogSetAttenuation(ADC_11db); // Rango ~0-3,1 V
  for (int i = 0; i < N_SENSORES; i++) pinMode(PINES[i], INPUT);

  prefs.begin("calsuelo", false);
  cargarCal();

  Serial.println("\nIGRIS nodo " NODE_ID " listo. Estado de calibracion:");
  for (int i = 0; i < N_SENSORES; i++) {
    if (estaCalibrado(i)) Serial.printf("  %s (GPIO%d): calibrado con %d puntos\n", nombreSensor(i).c_str(), PINES[i], cal[i].n);
    else Serial.printf("  %s (GPIO%d): NO CALIBRADO AUN\n", nombreSensor(i).c_str(), PINES[i]);
  }
}

void loop() {
  if (Serial.available()) {
    char buf[200];
    String linea = Serial.readStringUntil('\n');
    linea.toCharArray(buf, sizeof(buf));
    procesar(buf);
  }
  if (millis() - ultimo >= PERIODO_MS) {
    ultimo = millis();
    enviarLectura();
  }
}
