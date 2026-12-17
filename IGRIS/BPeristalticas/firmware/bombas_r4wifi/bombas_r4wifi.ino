/*
 * IGRIS - Bombas peristalticas (firmware)
 * ---------------------------------------------------------------------------
 * Placa : Arduino UNO R4 WiFi (RA4M1) + CNC Shield V3 + 2x DRV8825
 * Bombas: 2x JWPS01 con NEMA17 (200 pasos/vuelta), micropaso 1/16
 *         Bomba 1 = slot X (STEP D2, DIR D5)
 *         Bomba 2 = slot Y (STEP D3, DIR D6)
 *         EN comun = D8 (activo en LOW)
 *
 * Control por DOS canales con el MISMO parser:
 *   - WiFi: servidor HTTP (GET), respuesta JSON + cabecera CORS
 *   - USB Serial 115200: una linea por comando, ej. "/run?id=1&rate=10"
 *
 * Comandos:
 *   /run?id=N&rate=X          continuo en mL/min (negativo = reversa, 0 = detener)
 *   /dose?id=N&ml=X&rate=Y    dosis de X mL a Y mL/min (ml negativo = reversa)
 *   /stop?id=N  |  /stop      parada individual o general
 *   /status                   estado de ambas bombas
 *   /cal?id=N&mlv=X           fija mL por vuelta y lo guarda en EEPROM
 *   /info                     version, IP, RSSI, micropasos, calibracion
 *
 * Tiempo real:
 *   Los pasos NO se generan en loop(): un timer de hardware (GPT) dispara una
 *   interrupcion a TICK_HZ que llama a AccelStepper::runSpeed(). Asi, aunque
 *   WiFiS3 tarde milisegundos en cada comando (pasa por un puente serial al
 *   ESP32), o se este leyendo/enviando por Serial, los motores siguen
 *   recibiendo pasos. En loop() no hay delay().
 *   La rampa (continuo y dosis) se calcula en float una vez por ms; los pines
 *   STEP/DIR se escriben directo al registro del puerto.
 */

#include <Arduino.h>
#include <AccelStepper.h>
#include <EEPROM.h>
#include <WiFiS3.h>
#include "FspTimer.h"
#include "secrets.h"

// ============================================================================
// CONFIGURACION
// ============================================================================
#define FW_VERSION        "1.0.0"

// --- Mecanica ---
const int   PASOS_MOTOR   = 200;                    // NEMA17: 1.8 grados/paso
const int   MICROPASOS    = 16;                     // jumper solo en M2 = 1/16
const long  PASOS_VUELTA  = (long)PASOS_MOTOR * MICROPASOS;   // 3200

// mL por vuelta por defecto (se usa si la EEPROM no tiene calibracion valida).
// Calibrar con /cal o con el asistente de la app.
const float ML_POR_VUELTA_DEF = 0.50f;

// --- Pines CNC Shield V3 ---
const uint8_t PIN_STEP[2] = { 2, 3 };   // X, Y
const uint8_t PIN_DIR[2]  = { 5, 6 };   // X, Y
const uint8_t PIN_EN      = 8;          // comun, activo en LOW
const bool    INVERTIR_DIR[2] = { false, false };  // cambiar si una bomba gira al reves

// --- Generacion de pasos ---
// Tick del timer: el maximo de pasos/s por bomba es TICK_HZ/2 en la practica.
const uint32_t TICK_HZ        = 25000;   // 40 us por tick
const float    MAX_PASOS_S    = 8000.0f; // 150 rpm a 1/16 (limite seguro por bomba)
const float    ACELERACION    = 4000.0f; // pasos/s^2 (0 -> 8000 en 2 s)
const float    VEL_INICIO     = 200.0f;  // pasos/s con que arranca la rampa continua
const uint8_t  PULSO_MIN_US   = 2;       // DRV8825 pide >= 1.9 us
const uint8_t  PRIORIDAD_ISR  = 10;      // mas prioritaria que UART/USB (12)

// --- Seguridad ---
// Si una bomba esta en modo continuo y no llega NINGUN comando (por cualquier
// canal) durante HEARTBEAT_MS, se detiene. La app manda /status cada 500 ms.
// Poner 0 para desactivar.
const uint32_t HEARTBEAT_MS   = 5000;

// --- WiFi ---
const uint32_t WIFI_REINTENTO_MS = 30000;  // reintento (solo con bombas detenidas)
const uint16_t HTTP_PUERTO       = 80;
const uint32_t HTTP_TIMEOUT_MS   = 1500;

// --- EEPROM ---
const uint32_t EE_MAGIA   = 0x49475231;    // "IGR1"
const int      EE_DIR     = 0;

// ============================================================================
// BOMBA: AccelStepper + correccion de cuantizacion
// ============================================================================
// AccelStepper::runSpeed() da un paso cuando han pasado >= _stepInterval us
// desde el ultimo. Como lo llamamos desde un tick fijo de 40 us, el intervalo
// real se redondearia hacia arriba al siguiente tick (hasta ~7% menos caudal).
// En modo continuo corregimos eso: despues de cada paso pedimos un intervalo
// que es un numero entero de ticks y acumulamos el error ("deuda") para que el
// promedio sea exactamente el caudal pedido.
enum Modo : uint8_t { DETENIDA = 0, CONTINUO = 1, DOSIS = 2 };

const float T_TICK_US = 1000000.0f / TICK_HZ;

// Escritura rapida de pines: digitalWrite() del R4 tarda ~1-2 us y
// AccelStepper lo llama 6 veces por paso. Usamos el registro PCNTR3 del puerto
// (16 bits bajos = poner en 1, 16 bits altos = poner en 0), que es atomico.
struct PinRapido {
  volatile uint32_t *pcntr3 = nullptr;
  uint32_t mascara = 0;
  void iniciar(uint8_t pinArduino) {
    pinMode(pinArduino, OUTPUT);
    digitalWrite(pinArduino, LOW);
    uint16_t bsp = digitalPinToBspPin(pinArduino);
    uint32_t base = R_PORT0_BASE + 0x20UL * (bsp >> 8);
    pcntr3 = (volatile uint32_t *)(base + 0x08);   // offset de PCNTR3
    mascara = 1UL << (bsp & 0xFF);
  }
  inline void alto() { *pcntr3 = mascara; }
  inline void bajo() { *pcntr3 = mascara << 16; }
};

// Espera activa precisa en ciclos de CPU (48 MHz -> 48 ciclos por us)
static inline void esperarCiclos(uint32_t ciclos) {
  uint32_t t0 = DWT->CYCCNT;
  while (DWT->CYCCNT - t0 < ciclos) {}
}

class Bomba : public AccelStepper {
public:
  Bomba(uint8_t pStep, uint8_t pDir) : AccelStepper(AccelStepper::DRIVER, pStep, pDir, false),
                                       pinStepN(pStep), pinDirN(pDir) {}

  volatile Modo modo = DETENIDA;
  volatile float velObjetivo = 0;   // pasos/s con signo pedidos
  volatile float velActual   = 0;   // pasos/s con signo (valor de la rampa)
  volatile bool  rampaLista  = false;  // true = velocidad estable en el objetivo
  float deuda = 0;                  // error acumulado de cuantizacion (us)
  float intervaloIdeal = 0;         // us por paso a velocidad objetivo
  bool  invertirDir = false;

  // Dosis: posicion final (en pasos, desde 0) y aviso de fin para loop()
  volatile long objetivoPos = 0;
  long  pasosDosis = 0;
  volatile bool dosisTerminada = false;
  // Pasos dados en modo continuo (para mL acumulados)
  volatile long pasosContinuo = 0;

  void iniciarPines(bool invertir) {
    invertirDir = invertir;
    pinStep.iniciar(pinStepN);
    pinDir.iniciar(pinDirN);
  }

  // Se llama desde la ISR una vez por ms: rampa de aceleracion/frenado.
  // Solo usa float (la FPU del M4 es de simple precision; double seria lento).
  void actualizarRampa() {
    if (dosisTerminada) return;
    float objPedido = velObjetivo;
    float obj = objPedido;
    if (modo == DOSIS) {
      // Velocidad maxima que permite frenar justo en el objetivo: v = sqrt(2·a·d)
      long rest = labs(objetivoPos - currentPosition());
      float vFreno = sqrtf(2.0f * ACELERACION * (float)rest);
      if (vFreno < VEL_INICIO) vFreno = VEL_INICIO;
      if (vFreno < fabsf(obj)) obj = (obj > 0) ? vFreno : -vFreno;
    }
    float v = velActual;
    if (rampaLista && obj == objPedido) return;   // estable: el ajuste fino lo hace step()

    float dv = ACELERACION / 1000.0f;
    if (v == 0) v = (obj > 0 ? 1 : -1) * min(VEL_INICIO, fabsf(obj));
    else if (fabsf(obj - v) <= dv) v = obj;
    else v += (obj > v ? dv : -dv);
    velActual = v;
    if (v == objPedido) {
      rampaLista = true;
      deuda = 0;
    } else {
      rampaLista = false;
    }
    setSpeed(v);
  }

protected:
  // Reemplaza el step() de AccelStepper (modo DRIVER): un pulso en STEP con
  // DIR ya fijado. El sentido sale del signo de la velocidad actual.
  // AccelStepper::runSpeed() ya actualizo la posicion antes de llamar aqui.
  void step(long) override {
    bool adelante = (speed() > 0) != invertirDir;
    if (adelante != dirActual) {
      if (adelante) pinDir.alto(); else pinDir.bajo();
      dirActual = adelante;
      esperarCiclos(48);                         // DRV8825: DIR 650 ns antes de STEP
    }
    pinStep.alto();
    esperarCiclos(PULSO_MIN_US * 48 + 24);       // ancho de pulso >= 1.9 us
    pinStep.bajo();

    if (modo == CONTINUO) pasosContinuo++;
    if (modo == DOSIS && currentPosition() == objetivoPos) {
      // Ultimo paso de la dosis: se detiene aqui mismo (sin pasarse)
      setSpeed(0);
      velActual = 0;
      dosisTerminada = true;
      return;
    }
    if (rampaLista) programarSiguiente();
  }

private:
  uint8_t pinStepN, pinDirN;
  PinRapido pinStep, pinDir;
  bool dirActual = false;

  void programarSiguiente() {
    float ideal = intervaloIdeal + deuda;
    long k = lroundf(ideal / T_TICK_US);
    if (k < 1) k = 1;
    deuda = ideal - k * T_TICK_US;
    if (deuda > 2 * T_TICK_US) deuda = 2 * T_TICK_US;
    if (deuda < -2 * T_TICK_US) deuda = -2 * T_TICK_US;
    // Pedimos medio tick menos: asi el paso cae justo en el tick k aunque
    // micros() tenga unos us de variacion dentro de la interrupcion.
    float intervalo = k * T_TICK_US - T_TICK_US * 0.5f;
    setSpeed(velObjetivo >= 0 ? 1000000.0f / intervalo : -1000000.0f / intervalo);
  }
};

Bomba bombas[2] = { Bomba(PIN_STEP[0], PIN_DIR[0]), Bomba(PIN_STEP[1], PIN_DIR[1]) };

float mlPorVuelta[2] = { ML_POR_VUELTA_DEF, ML_POR_VUELTA_DEF };
float caudalObjetivo[2] = { 0, 0 };   // mL/min pedido (para /status)
float dosisMl[2] = { 0, 0 };          // mL totales de la dosis
// Como termino la ultima dosis: 0 = ninguna, 1 = completa, 2 = detenida a mitad
uint8_t finDosis[2] = { 0, 0 };

// ============================================================================
// INTERRUPCION DE PASOS
// ============================================================================
// Continuo y dosis usan el mismo mecanismo: AccelStepper::runSpeed() en cada
// tick + nuestra rampa cada 1 ms. (AccelStepper::run() calcula la rampa en
// double en cada paso; en el R4 eso satura la CPU con ambas bombas al maximo.)
FspTimer timerPasos;
volatile uint32_t isrCiclosMax = 0;   // carga de la ISR (ciclos de CPU)
volatile uint32_t isrTicks = 0;
volatile uint32_t isrLargos = 0;      // ticks en que la ISR supero el periodo
volatile uint64_t isrCiclosSuma = 0;  // para la carga promedio

void isrPasos(timer_callback_args_t *) {
  uint32_t c0 = DWT->CYCCNT;
  isrTicks++;
  bool tickRampa = (isrTicks % (TICK_HZ / 1000)) == 0;   // cada 1 ms

  for (int i = 0; i < 2; i++) {
    Bomba &b = bombas[i];
    if (b.modo != DETENIDA) {
      if (tickRampa) b.actualizarRampa();
      b.runSpeed();
    }
  }

  uint32_t c = DWT->CYCCNT - c0;
  if (c > isrCiclosMax) isrCiclosMax = c;
  isrCiclosSuma += c;
  if (c > SystemCoreClock / TICK_HZ) isrLargos++;
}

void iniciarTimer() {
  uint8_t tipo = GPT_TIMER;
  int8_t canal = FspTimer::get_available_timer(tipo);
  if (canal < 0) {
    Serial.println(F("{\"ok\":false,\"error\":\"sin timer libre\"}"));
    return;
  }
  timerPasos.begin(TIMER_MODE_PERIODIC, tipo, canal, (float)TICK_HZ, 0.0f, isrPasos);
  timerPasos.setup_overflow_irq(PRIORIDAD_ISR);
  timerPasos.open();
  timerPasos.start();
}

// ============================================================================
// EEPROM
// ============================================================================
struct Calibracion {
  uint32_t magia;
  float mlv[2];
};

void cargarCalibracion() {
  Calibracion c;
  EEPROM.get(EE_DIR, c);
  if (c.magia == EE_MAGIA) {
    for (int i = 0; i < 2; i++)
      if (c.mlv[i] > 0.001f && c.mlv[i] < 100.0f) mlPorVuelta[i] = c.mlv[i];
  }
}

void guardarCalibracion() {
  Calibracion c = { EE_MAGIA, { mlPorVuelta[0], mlPorVuelta[1] } };
  EEPROM.put(EE_DIR, c);
}

// ============================================================================
// CONVERSIONES
// ============================================================================
float mlminAPasos(int i, float mlmin) {          // mL/min -> pasos/s
  return mlmin / mlPorVuelta[i] * PASOS_VUELTA / 60.0f;
}
float pasosAMlmin(int i, float pps) {            // pasos/s -> mL/min
  return pps * 60.0f / PASOS_VUELTA * mlPorVuelta[i];
}
float pasosAMl(int i, long pasos) {
  return (float)pasos / PASOS_VUELTA * mlPorVuelta[i];
}
float caudalMax(int i) {                          // mL/min maximo por bomba
  return pasosAMlmin(i, MAX_PASOS_S);
}

// ============================================================================
// CONTROL DE BOMBAS
// ============================================================================
uint32_t ultimoContacto = 0;   // ultimo comando recibido (heartbeat)

bool algunaActiva() {
  return bombas[0].modo != DETENIDA || bombas[1].modo != DETENIDA;
}

void habilitarDrivers(bool on) {
  digitalWrite(PIN_EN, on ? LOW : HIGH);
}

void detener(int i) {
  Bomba &b = bombas[i];
  if (b.modo == DOSIS) finDosis[i] = 2;   // cortada (si termino sola, supervisar pone 1)
  noInterrupts();
  b.modo = DETENIDA;
  b.setSpeed(0);
  b.setCurrentPosition(b.currentPosition());   // velocidad 0, sin objetivo
  b.velActual = 0;
  b.velObjetivo = 0;
  b.rampaLista = false;
  b.dosisTerminada = false;
  interrupts();
  caudalObjetivo[i] = 0;
  if (!algunaActiva()) habilitarDrivers(false);
}

// Devuelve "" si todo bien, o el mensaje de error
String iniciarContinuo(int i, float mlmin) {
  if (mlmin == 0) { detener(i); return ""; }
  float pps = mlminAPasos(i, mlmin);
  if (fabsf(pps) > MAX_PASOS_S)
    return "caudal fuera de rango (max " + String(caudalMax(i), 2) + " mL/min)";

  Bomba &b = bombas[i];
  habilitarDrivers(true);
  noInterrupts();
  bool cambiaSentido = (b.modo == CONTINUO) && ((b.velActual > 0) != (pps > 0));
  if (b.modo != CONTINUO || cambiaSentido) {
    // Desde detenida, dosis o cambio de sentido: arranca con rampa desde 0
    b.modo = DETENIDA;
    b.setCurrentPosition(0);
    b.velActual = 0;
    b.pasosContinuo = 0;
    b.dosisTerminada = false;
  }
  b.velObjetivo = pps;
  b.intervaloIdeal = 1000000.0f / fabsf(pps);
  b.rampaLista = false;    // la ISR rampea desde velActual hasta el objetivo
  b.modo = CONTINUO;
  interrupts();
  caudalObjetivo[i] = mlmin;
  return "";
}

String iniciarDosis(int i, float ml, float mlmin) {
  if (ml == 0) return "ml debe ser distinto de 0";
  if (mlmin <= 0) return "rate debe ser > 0";
  float pps = mlminAPasos(i, mlmin);
  if (pps > MAX_PASOS_S)
    return "caudal fuera de rango (max " + String(caudalMax(i), 2) + " mL/min)";
  long pasos = lroundf(ml / mlPorVuelta[i] * PASOS_VUELTA);
  if (pasos == 0) return "volumen demasiado pequeno";

  Bomba &b = bombas[i];
  habilitarDrivers(true);
  noInterrupts();
  b.modo = DETENIDA;
  b.setCurrentPosition(0);
  b.objetivoPos = pasos;
  b.pasosDosis = pasos;
  b.dosisTerminada = false;
  b.velObjetivo = (pasos > 0) ? pps : -pps;
  b.intervaloIdeal = 1000000.0f / pps;
  b.velActual = 0;
  b.rampaLista = false;
  b.modo = DOSIS;
  interrupts();
  dosisMl[i] = ml;
  finDosis[i] = 0;
  caudalObjetivo[i] = mlmin * (ml > 0 ? 1 : -1);
  return "";
}

// Revisa fin de dosis y heartbeat (se llama desde loop)
void supervisar() {
  for (int i = 0; i < 2; i++) {
    Bomba &b = bombas[i];
    if (b.modo == DOSIS) {
      if (b.dosisTerminada) { detener(i); finDosis[i] = 1; }
    }
  }
  if (HEARTBEAT_MS > 0 && millis() - ultimoContacto > HEARTBEAT_MS) {
    for (int i = 0; i < 2; i++) {
      if (bombas[i].modo == CONTINUO) {
        detener(i);
        Serial.print(F("{\"evento\":\"heartbeat\",\"id\":"));
        Serial.print(i + 1);
        Serial.println(F(",\"msg\":\"sin comandos, bomba detenida\"}"));
      }
    }
  }
}

// ============================================================================
// WIFI
// ============================================================================
WiFiServer servidor(HTTP_PUERTO);
bool wifiConfigurado = false;
bool wifiConectado = false;
bool servidorIniciado = false;
uint32_t ultimoIntentoWifi = 0;
uint32_t ultimoChequeoWifi = 0;

void intentarWifi() {
  // WiFi.begin con timeout 0 manda la orden al modulo y vuelve al instante:
  // el ESP32 conecta en segundo plano y luego consultamos WiFi.status().
  ultimoIntentoWifi = millis();
#ifdef USAR_IP_FIJA
  WiFi.config(IPAddress(IP_FIJA), IPAddress(IP_DNS), IPAddress(IP_GATEWAY), IPAddress(IP_MASCARA));
#endif
  WiFi.setTimeout(0);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
}

void iniciarWifi() {
  wifiConfigurado = strlen(WIFI_SSID) > 0;
  if (!wifiConfigurado) return;
  if (WiFi.status() == WL_NO_MODULE) { wifiConfigurado = false; return; }
  intentarWifi();
}

void atenderWifi() {
  if (!wifiConfigurado) return;
  uint32_t ahora = millis();
  if (ahora - ultimoChequeoWifi >= 1000) {
    ultimoChequeoWifi = ahora;
    bool antes = wifiConectado;
    wifiConectado = (WiFi.status() == WL_CONNECTED);
    if (wifiConectado && WiFi.localIP() == IPAddress(0, 0, 0, 0)) wifiConectado = false;
    if (wifiConectado && !antes) {
      if (!servidorIniciado) { servidor.begin(); servidorIniciado = true; }
      Serial.print(F("{\"evento\":\"wifi\",\"estado\":\"conectado\",\"ip\":\""));
      Serial.print(WiFi.localIP());
      Serial.println(F("\"}"));
    } else if (!wifiConectado && antes) {
      Serial.println(F("{\"evento\":\"wifi\",\"estado\":\"desconectado\"}"));
    }
    // Reintento SOLO con las bombas detenidas
    if (!wifiConectado && !algunaActiva() && ahora - ultimoIntentoWifi >= WIFI_REINTENTO_MS)
      intentarWifi();
  }
}

// ============================================================================
// PARSER COMUN (HTTP y Serial)
// ============================================================================
// Busca "clave=valor" en la query. Devuelve true si existe.
bool paramStr(const String &q, const char *clave, String &out) {
  String k = String(clave) + "=";
  int p = 0;
  while (p < (int)q.length()) {
    int fin = q.indexOf('&', p);
    if (fin < 0) fin = q.length();
    if (q.substring(p, p + k.length()) == k) {
      out = q.substring(p + k.length(), fin);
      return true;
    }
    p = fin + 1;
  }
  return false;
}

bool esNumero(const String &s) {
  if (s.length() == 0) return false;
  char *fin;
  strtod(s.c_str(), &fin);
  return *fin == '\0';
}

bool paramNum(const String &q, const char *clave, float &out) {
  String s;
  if (!paramStr(q, clave, s) || !esNumero(s)) return false;
  out = s.toFloat();
  return isfinite(out);
}

String jsonError(const String &msg) {
  String m = msg;
  m.replace("\"", "'");
  return "{\"ok\":false,\"error\":\"" + m + "\"}";
}

const char *nombreModo(Modo m) {
  return m == CONTINUO ? "continuo" : (m == DOSIS ? "dosis" : "detenida");
}

String jsonBomba(int i) {
  Bomba &b = bombas[i];
  noInterrupts();
  Modo m = b.modo;
  // speed() lleva la correccion de cuantizacion; velActual es la velocidad
  // promedio real (rampa incluida).
  float v = b.velActual;
  long dtg = (m == DOSIS) ? b.objetivoPos - b.currentPosition() : 0;
  long total = b.pasosDosis;
  long pc = b.pasosContinuo;
  interrupts();

  float mlRest = 0, progreso = 0, mlHecho = 0;
  if (m == DOSIS && total != 0) {
    mlRest = fabsf(pasosAMl(i, dtg));
    progreso = 1.0f - fabsf((float)dtg / total);
    mlHecho = fabsf(pasosAMl(i, total - dtg));
  } else if (m == CONTINUO) {
    mlHecho = pasosAMl(i, pc);
  }
  if (m == DETENIDA) v = 0;

  String s = "{\"id\":" + String(i + 1);
  s += ",\"modo\":\"" + String(nombreModo(m)) + "\"";
  s += ",\"caudal\":" + String(pasosAMlmin(i, v), 3);         // real, con signo
  s += ",\"objetivo\":" + String(caudalObjetivo[i], 3);       // pedido
  s += ",\"ml_total\":" + String(m == DOSIS ? fabsf(dosisMl[i]) : 0.0f, 3);
  s += ",\"ml_rest\":" + String(mlRest, 3);
  s += ",\"ml_hecho\":" + String(mlHecho, 3);
  s += ",\"progreso\":" + String(progreso, 3);
  s += ",\"pps\":" + String(v, 1);
  s += ",\"fin_dosis\":\"" + String(finDosis[i] == 1 ? "completa" : (finDosis[i] == 2 ? "detenida" : "")) + "\"";
  s += "}";
  return s;
}

String jsonStatus() {
  String s = "{\"ok\":true,\"t\":" + String(millis());
  s += ",\"bombas\":[" + jsonBomba(0) + "," + jsonBomba(1) + "]";
  s += ",\"drivers\":" + String(algunaActiva() ? "true" : "false");
  s += ",\"wifi\":" + String(wifiConectado ? "true" : "false");
  s += "}";
  return s;
}

String jsonInfo() {
  String ip = wifiConectado ? WiFi.localIP().toString() : String("");
  long rssi = wifiConectado ? WiFi.RSSI() : 0;
  noInterrupts();
  uint32_t ciclos = isrCiclosMax;
  uint64_t suma = isrCiclosSuma;
  uint32_t ticks = isrTicks, largos = isrLargos;
  interrupts();
  float cargaProm = ticks ? (float)suma / ticks / (SystemCoreClock / TICK_HZ) * 100.0f : 0;
  float isrUs = ciclos / (float)(SystemCoreClock / 1000000);
  String s = "{\"ok\":true,\"fw\":\"" FW_VERSION "\"";
  s += ",\"placa\":\"UNO R4 WiFi\"";
  s += ",\"wifi\":\"" + String(!wifiConfigurado ? "sin_config" : (wifiConectado ? "conectado" : "desconectado")) + "\"";
  s += ",\"ssid\":\"" + String(WIFI_SSID) + "\"";
  s += ",\"ip\":\"" + ip + "\"";
  s += ",\"rssi\":" + String(rssi);
  s += ",\"micropasos\":" + String(MICROPASOS);
  s += ",\"pasos_vuelta\":" + String(PASOS_VUELTA);
  s += ",\"mlv\":[" + String(mlPorVuelta[0], 5) + "," + String(mlPorVuelta[1], 5) + "]";
  s += ",\"caudal_max\":[" + String(caudalMax(0), 2) + "," + String(caudalMax(1), 2) + "]";
  s += ",\"max_pasos_s\":" + String(MAX_PASOS_S, 0);
  s += ",\"aceleracion\":" + String(ACELERACION, 0);
  s += ",\"heartbeat_ms\":" + String(HEARTBEAT_MS);
  s += ",\"tick_hz\":" + String(TICK_HZ);
  s += ",\"isr_us_max\":" + String(isrUs, 2);
  s += ",\"isr_carga_prom_pct\":" + String(cargaProm, 1);
  s += ",\"isr_ticks_largos\":" + String(largos);
  s += "}";
  return s;
}

// Lee id=1|2 y lo convierte a indice 0|1. Devuelve -1 si falta o es invalido.
int leerId(const String &q, String &err) {
  float id;
  if (!paramNum(q, "id", id)) { err = "falta id"; return -1; }
  if (id != 1 && id != 2) { err = "id debe ser 1 o 2"; return -1; }
  return (int)id - 1;
}

// Procesa una ruta tipo "/run?id=1&rate=10" y devuelve la respuesta JSON.
String procesarComando(String linea) {
  linea.trim();
  // Acepta tambien "GET /ruta HTTP/1.1"
  if (linea.startsWith("GET ")) linea = linea.substring(4);
  int sp = linea.indexOf(' ');
  if (sp >= 0) linea = linea.substring(0, sp);
  if (!linea.startsWith("/")) linea = "/" + linea;

  String ruta = linea, q = "";
  int qi = linea.indexOf('?');
  if (qi >= 0) { ruta = linea.substring(0, qi); q = linea.substring(qi + 1); }
  ruta.toLowerCase();

  ultimoContacto = millis();   // cualquier comando cuenta como heartbeat
  String err;

  if (ruta == "/status") return jsonStatus();
  if (ruta == "/info") {
    String r = jsonInfo();
    String x;
    if (paramStr(q, "reset", x)) {   // /info?reset=1 reinicia las medidas de la ISR
      noInterrupts();
      isrCiclosMax = 0; isrCiclosSuma = 0; isrTicks = 0; isrLargos = 0;
      interrupts();
    }
    return r;
  }

  if (ruta == "/stop") {
    String s;
    if (!paramStr(q, "id", s)) {
      detener(0); detener(1);
      return "{\"ok\":true,\"cmd\":\"stop\",\"id\":0}";
    }
    int i = leerId(q, err);
    if (i < 0) return jsonError(err);
    detener(i);
    return "{\"ok\":true,\"cmd\":\"stop\",\"id\":" + String(i + 1) + "}";
  }

  if (ruta == "/run") {
    int i = leerId(q, err);
    if (i < 0) return jsonError(err);
    float rate;
    if (!paramNum(q, "rate", rate)) return jsonError("falta rate (mL/min)");
    err = iniciarContinuo(i, rate);
    if (err.length()) return jsonError(err);
    return "{\"ok\":true,\"cmd\":\"run\",\"id\":" + String(i + 1) + ",\"rate\":" + String(rate, 3) + "}";
  }

  if (ruta == "/dose") {
    int i = leerId(q, err);
    if (i < 0) return jsonError(err);
    float ml, rate;
    if (!paramNum(q, "ml", ml)) return jsonError("falta ml");
    if (!paramNum(q, "rate", rate)) return jsonError("falta rate (mL/min)");
    err = iniciarDosis(i, ml, rate);
    if (err.length()) return jsonError(err);
    return "{\"ok\":true,\"cmd\":\"dose\",\"id\":" + String(i + 1) + ",\"ml\":" + String(ml, 3) +
           ",\"rate\":" + String(rate, 3) + "}";
  }

  if (ruta == "/cal") {
    int i = leerId(q, err);
    if (i < 0) return jsonError(err);
    float mlv;
    if (!paramNum(q, "mlv", mlv)) return jsonError("falta mlv (mL por vuelta)");
    if (mlv < 0.001f || mlv > 100.0f) return jsonError("mlv fuera de rango (0.001 a 100)");
    if (bombas[i].modo != DETENIDA) return jsonError("detener la bomba antes de calibrar");
    mlPorVuelta[i] = mlv;
    guardarCalibracion();
    return "{\"ok\":true,\"cmd\":\"cal\",\"id\":" + String(i + 1) + ",\"mlv\":" + String(mlv, 5) +
           ",\"caudal_max\":" + String(caudalMax(i), 2) + "}";
  }

  return jsonError("comando desconocido: " + ruta);
}

// ============================================================================
// CANAL SERIAL
// ============================================================================
String bufSerial;

void atenderSerial() {
  // Lectura no bloqueante: solo lo que ya esta en el buffer
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\n' || c == '\r') {
      if (bufSerial.length()) {
        Serial.println(procesarComando(bufSerial));
        bufSerial = "";
      }
    } else if (bufSerial.length() < 200) {
      bufSerial += c;
    }
  }
}

// ============================================================================
// CANAL HTTP
// ============================================================================
void atenderHttp() {
  if (!wifiConectado || !servidorIniciado) return;
  WiFiClient cli = servidor.available();
  if (!cli) return;

  // Primera linea: "GET /ruta?query HTTP/1.1"
  String primera;
  uint32_t t0 = millis();
  bool lineaCompleta = false;
  while (cli.connected() && millis() - t0 < HTTP_TIMEOUT_MS) {
    if (cli.available()) {
      char c = cli.read();
      if (c == '\n') { lineaCompleta = true; break; }
      if (c != '\r' && primera.length() < 250) primera += c;
    }
  }
  // Descarta cabeceras hasta la linea vacia (o timeout corto)
  bool lineaVacia = true;   // true si la linea actual aun no tiene caracteres
  t0 = millis();
  while (lineaCompleta && cli.connected() && millis() - t0 < 300) {
    if (cli.available()) {
      char c = cli.read();
      if (c == '\n') {
        if (lineaVacia) break;   // "\r\n\r\n": fin de cabeceras
        lineaVacia = true;
      } else if (c != '\r') {
        lineaVacia = false;
      }
    }
  }

  String resp;
  const char *cors = "Access-Control-Allow-Origin: *\r\n"
                     "Access-Control-Allow-Methods: GET, OPTIONS\r\n"
                     "Access-Control-Allow-Headers: *\r\n";
  if (primera.startsWith("OPTIONS")) {
    resp = String("HTTP/1.1 204 No Content\r\n") + cors + "Connection: close\r\n\r\n";
  } else if (primera.startsWith("GET ")) {
    String cuerpo = procesarComando(primera);
    resp = String("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n") + cors +
           "Cache-Control: no-store\r\nConnection: close\r\nContent-Length: " +
           String(cuerpo.length()) + "\r\n\r\n" + cuerpo;
  } else {
    String cuerpo = jsonError("solo GET");
    resp = String("HTTP/1.1 400 Bad Request\r\nContent-Type: application/json\r\n") + cors +
           "Connection: close\r\n\r\n" + cuerpo;
  }
  cli.print(resp);   // un solo envio: cada escritura es un comando al ESP32
  cli.stop();
}

// ============================================================================
// SETUP / LOOP
// ============================================================================
void setup() {
  pinMode(PIN_EN, OUTPUT);
  habilitarDrivers(false);

  Serial.begin(115200);

  // Contador de ciclos (lo usan la espera del pulso y la medicion de la ISR)
  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
  DWT->CYCCNT = 0;
  DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;

  cargarCalibracion();
  for (int i = 0; i < 2; i++) {
    bombas[i].iniciarPines(INVERTIR_DIR[i]);
    bombas[i].setMaxSpeed(MAX_PASOS_S);
    bombas[i].setAcceleration(ACELERACION);
  }

  iniciarTimer();
  ultimoContacto = millis();

  Serial.println(F("{\"evento\":\"inicio\",\"fw\":\"" FW_VERSION "\",\"msg\":\"IGRIS bombas listas\"}"));
  iniciarWifi();
}

void loop() {
  atenderSerial();
  atenderHttp();
  atenderSerial();
  supervisar();
  atenderWifi();
}
