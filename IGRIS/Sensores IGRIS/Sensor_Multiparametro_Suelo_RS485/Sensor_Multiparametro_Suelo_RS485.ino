#include <Arduino.h>
#include <WiFi.h>
#include <HTTPClient.h>

// Debe ir ANTES de cualquier función: el IDE de Arduino genera prototipos
// automáticos al inicio y necesita conocer el tipo Lectura.
struct Lectura {
  bool ok = false;
  float temperatura = 0, humedad = 0, ph = 0;
  uint16_t ec = 0, salinidad = 0, n = 0, p = 0, k = 0;
};

// ===== Red IGRIS-CAMPO (la Raspberry Pi actúa como router/AP) =====
#define WIFI_SSID   "IGRIS-CAMPO"
#define WIFI_PASS   "igrisadmin"             // clave WPA2 del AP de la Raspberry
#define NODE_ID     "suelo"                  // nombre del nodo en el servidor
const IPAddress NODE_IP(192, 168, 50, 12);   // IP estática (rango libre .11-.99)
const IPAddress GATEWAY(192, 168, 50, 1);    // Raspberry Pi
const IPAddress SUBNET(255, 255, 255, 0);
const char *INGEST_URL = "http://192.168.50.1:8080/ingest?node=" NODE_ID;

// ESP32-S3 + sensor de suelo multiparámetro (manual V2.2) por RS-485.
// Mapa de registros del manual (función 03, ID 2 por defecto, 9600 8N1):
//   0x0000 Temperatura (con signo, ÷10 °C)   0x0004 Nitrógeno (mg/kg)
//   0x0001 Humedad (÷10 %)                   0x0005 Fósforo (mg/kg)
//   0x0002 EC (µS/cm)                        0x0006 Potasio (mg/kg)
//   0x0003 Salinidad                         0x0007 pH (÷10)
static constexpr int RS485_RX_PIN = 15; // TXD del convertidor
static constexpr int RS485_TX_PIN = 16; // RXD del convertidor
static constexpr uint32_t USB_BAUD = 115200;
static constexpr uint32_t DEFAULT_SENSOR_BAUD = 9600;
static constexpr uint8_t DEFAULT_SENSOR_ID = 2;
static constexpr uint8_t DEFAULT_FUNCTION = 0x03;
static constexpr uint16_t DUMP_MAX_REG = 0x001F;  // volcado crudo para el laboratorio del panel
static constexpr uint8_t DUMP_BLOCK = 16;         // registros por consulta

// Salida de tramas: acumula lo impreso, lo copia a USB y lo envía por WiFi con enviar()
class NetOut : public Print {
 public:
  size_t write(uint8_t c) override { buf += (char)c; return Serial.write(c); }
  size_t write(const uint8_t *b, size_t n) override {
    buf.concat((const char *)b, n);
    return Serial.write(b, n);
  }
  void enviar() {
    if (buf.isEmpty()) return;
    if (WiFi.status() == WL_CONNECTED) {
      HTTPClient http;
      http.setTimeout(2000);
      http.begin(INGEST_URL);
      http.addHeader("Content-Type", "text/plain");
      const int code = http.POST(buf);
      if (code != 200) Serial.printf("POST fallo: %d\n", code);
      http.end();
    }
    buf = "";
  }
 private:
  String buf;
} Out;

void conectarWifi() {
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.setAutoReconnect(true);
  WiFi.config(NODE_IP, GATEWAY, SUBNET, GATEWAY);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  const uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 15000) delay(250);
  if (WiFi.status() == WL_CONNECTED)
    Serial.printf("WiFi OK: %s -> %s\n", WiFi.localIP().toString().c_str(), INGEST_URL);
  else
    Serial.println("WiFi sin conexion; se reintentara en segundo plano");
}

HardwareSerial SensorSerial(1);
uint32_t sensorBaud = DEFAULT_SENSOR_BAUD;
uint8_t sensorId = DEFAULT_SENSOR_ID;
uint8_t sensorFunction = DEFAULT_FUNCTION;
uint16_t detectedAddress = 0xFFFF;
bool sensorDetected = false;

uint16_t modbusCrc(const uint8_t *data, size_t length) {
  uint16_t crc = 0xFFFF;
  for (size_t i = 0; i < length; ++i) {
    crc ^= data[i];
    for (uint8_t bit = 0; bit < 8; ++bit)
      crc = (crc & 1) ? (crc >> 1) ^ 0xA001 : crc >> 1;
  }
  return crc;
}

// Resulta true ante respuesta normal válida o excepción Modbus válida.
bool transact(uint8_t id, uint8_t function, uint16_t address, uint16_t &value,
              bool &hasValue, bool &exception) {
  while (SensorSerial.available()) SensorSerial.read();
  uint8_t request[8] = {
    id, function, static_cast<uint8_t>(address >> 8), static_cast<uint8_t>(address),
    0, 1, 0, 0
  };
  const uint16_t crc = modbusCrc(request, 6);
  request[6] = crc & 0xFF;
  request[7] = crc >> 8;
  SensorSerial.write(request, sizeof(request));
  SensorSerial.flush();

  uint8_t response[16];
  size_t length = 0;
  const uint32_t started = millis();
  while (millis() - started < 90 && length < sizeof(response)) {
    while (SensorSerial.available() && length < sizeof(response))
      response[length++] = SensorSerial.read();
    delay(1);
  }
  hasValue = false;
  exception = false;
  if (length < 5 || response[0] != id) return false;
  const uint16_t receivedCrc = response[length - 2] | (response[length - 1] << 8);
  if (receivedCrc != modbusCrc(response, length - 2)) return false;
  if (response[1] == static_cast<uint8_t>(function | 0x80) && length == 5) {
    exception = true;
    return true;
  }
  if (response[1] != function || length != 7 || response[2] != 2) return false;
  value = (static_cast<uint16_t>(response[3]) << 8) | response[4];
  hasValue = true;
  return true;
}

bool probeAt(uint8_t id, uint8_t function, uint16_t address) {
  uint16_t value = 0;
  bool hasValue = false, exception = false;
  if (!transact(id, function, address, value, hasValue, exception)) return false;
  sensorId = id;
  sensorFunction = function;
  detectedAddress = address;
  sensorDetected = true;
  return true;
}

// Barrido de respaldo por si cambiaste ID o baudios del sensor
void discoverSensor() {
  const uint16_t addresses[] = {0x0000, 0x0001, 0x0006, 0x0007, 0x0012};
  const uint32_t bauds[] = {9600, 4800, 19200, 2400, 38400};
  const uint8_t functions[] = {0x03, 0x04};

  for (uint8_t b = 0; b < sizeof(bauds) / sizeof(bauds[0]); ++b) {
    sensorBaud = bauds[b];
    SensorSerial.begin(sensorBaud, SERIAL_8N1, RS485_RX_PIN, RS485_TX_PIN);
    delay(30);
    for (uint8_t f = 0; f < 2; ++f) {
      for (uint8_t id = 1; id <= 10; ++id) {
        for (uint8_t a = 0; a < sizeof(addresses) / sizeof(addresses[0]); ++a) {
          if (probeAt(id, functions[f], addresses[a])) return;
        }
      }
    }
  }
  sensorBaud = DEFAULT_SENSOR_BAUD;
  sensorId = DEFAULT_SENSOR_ID;
  sensorFunction = DEFAULT_FUNCTION;
  SensorSerial.begin(sensorBaud, SERIAL_8N1, RS485_RX_PIN, RS485_TX_PIN);
}

// Lee 'cant' registros seguidos desde 'inicio'; false si no hay respuesta válida
bool leerBloque(uint16_t inicio, uint8_t cant, uint16_t *out) {
  while (SensorSerial.available()) SensorSerial.read();
  uint8_t req[8] = {sensorId, sensorFunction, static_cast<uint8_t>(inicio >> 8),
                    static_cast<uint8_t>(inicio), 0, cant, 0, 0};
  const uint16_t c = modbusCrc(req, 6);
  req[6] = c & 0xFF;
  req[7] = c >> 8;
  SensorSerial.write(req, 8);
  SensorSerial.flush();

  const size_t esperado = 5 + 2 * cant;
  uint8_t resp[5 + 2 * DUMP_BLOCK];
  size_t n = 0;
  const uint32_t t0 = millis();
  while (millis() - t0 < 150 && n < esperado) {
    while (SensorSerial.available() && n < esperado) resp[n++] = SensorSerial.read();
    delay(1);
  }
  if (n != esperado || resp[0] != sensorId || resp[1] != sensorFunction || resp[2] != 2 * cant)
    return false;
  if ((resp[n - 2] | (resp[n - 1] << 8)) != modbusCrc(resp, n - 2)) return false;
  for (uint8_t i = 0; i < cant; i++) out[i] = (resp[3 + 2 * i] << 8) | resp[4 + 2 * i];
  return true;
}

// Lee los 8 registros de medición y los convierte a unidades reales
Lectura leerSensor() {
  Lectura l;
  uint16_t r[8];
  if (!leerBloque(0x0000, 8, r)) return l;
  l.temperatura = static_cast<int16_t>(r[0]) / 10.0f;  // con signo (complemento a 2)
  l.humedad = r[1] / 10.0f;
  l.ec = r[2];
  l.salinidad = r[3];
  l.n = r[4];
  l.p = r[5];
  l.k = r[6];
  l.ph = r[7] / 10.0f;
  l.ok = true;
  return l;
}

void emitDiscoveryJson() {
  Out.print("{\"type\":\"diagnostic\",\"detected\":");
  Out.print(sensorDetected ? "true" : "false");
  Out.print(",\"slaveId\":"); Out.print(sensorId);
  Out.print(",\"baud\":"); Out.print(sensorBaud);
  Out.print(",\"function\":"); Out.print(sensorFunction);
  Out.print(",\"probeAddress\":");
  if (detectedAddress == 0xFFFF) Out.print("null"); else Out.print(detectedAddress);
  Out.println("}");
}

// Volcado crudo de 0x0000..DUMP_MAX_REG; lo usa el laboratorio de registros del panel
void emitRegisterDump() {
  Out.print("{\"type\":\"registers\",\"slaveId\":"); Out.print(sensorId);
  Out.print(",\"baud\":"); Out.print(sensorBaud);
  Out.print(",\"function\":"); Out.print(sensorFunction);
  for (uint16_t ini = 0; ini <= DUMP_MAX_REG; ini += DUMP_BLOCK) {
    uint16_t v[DUMP_BLOCK];
    const bool ok = leerBloque(ini, DUMP_BLOCK, v);
    for (uint8_t i = 0; i < DUMP_BLOCK; i++) {
      Out.printf(",\"r%04X\":", ini + i);
      if (ok) Out.print(v[i]); else Out.print("null");
    }
  }
  Out.println("}");
}

void emitSensorJson(const Lectura &l) {
  Out.print("{\"type\":\"soil\",\"time\":"); Out.print(millis());
  Out.print(",\"ok\":"); Out.print(l.ok ? "true" : "false");
  Out.print(",\"detected\":"); Out.print(sensorDetected ? "true" : "false");
  Out.print(",\"slaveId\":"); Out.print(sensorId);
  Out.print(",\"baud\":"); Out.print(sensorBaud);
  Out.print(",\"function\":"); Out.print(sensorFunction);
  Out.print(",\"probeAddress\":");
  if (detectedAddress == 0xFFFF) Out.print("null"); else Out.print(detectedAddress);
  Out.print(",\"mapKnown\":true");
  if (l.ok) {
    Out.print(",\"temperature\":"); Out.print(l.temperatura, 1);
    Out.print(",\"moisture\":"); Out.print(l.humedad, 1);
    Out.print(",\"ec\":"); Out.print(l.ec);
    Out.print(",\"salinity\":"); Out.print(l.salinidad);
    Out.print(",\"nitrogen\":"); Out.print(l.n);
    Out.print(",\"phosphorus\":"); Out.print(l.p);
    Out.print(",\"potassium\":"); Out.print(l.k);
    Out.print(",\"ph\":"); Out.print(l.ph, 1);
  } else {
    Out.print(",\"temperature\":null,\"moisture\":null,\"ec\":null,\"salinity\":null");
    Out.print(",\"nitrogen\":null,\"phosphorus\":null,\"potassium\":null,\"ph\":null");
  }
  Out.println("}");
}

void setup() {
  Serial.begin(USB_BAUD);
  SensorSerial.begin(DEFAULT_SENSOR_BAUD, SERIAL_8N1, RS485_RX_PIN, RS485_TX_PIN);
  conectarWifi();
  // Prueba rápida con los valores de fábrica del manual (ID 2, 9600); si falla, barrido
  if (!probeAt(DEFAULT_SENSOR_ID, 0x03, 0x0000) && !probeAt(DEFAULT_SENSOR_ID, 0x04, 0x0000)) {
    Out.println("{\"type\":\"status\",\"message\":\"Buscando sensor Modbus RTU; el barrido puede tardar hasta 90 segundos\"}");
    Out.enviar();
    discoverSensor();
  }
  emitDiscoveryJson();
  Out.enviar();
}

void loop() {
  const Lectura l = leerSensor();
  emitSensorJson(l);
  if (sensorDetected) emitRegisterDump();
  Out.enviar();
  delay(1000);
}
