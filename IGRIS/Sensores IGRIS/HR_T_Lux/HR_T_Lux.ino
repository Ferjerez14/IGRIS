#include <Wire.h>
#include <Adafruit_AHTX0.h>
#include <Adafruit_BMP280.h>
#include <Adafruit_VEML7700.h>
#include <Adafruit_SCD30.h>
#include <DHT.h>
#include <WiFi.h>
#include <HTTPClient.h>

// ===== Red IGRIS-CAMPO (la Raspberry Pi actúa como router/AP) =====
#define WIFI_SSID   "IGRIS-CAMPO"
#define WIFI_PASS   "igrisadmin"             // clave WPA2 del AP de la Raspberry
#define NODE_ID     "ambiente"               // nombre del nodo en el servidor
const IPAddress NODE_IP(192, 168, 50, 11);   // IP estática (rango libre .11-.99)
const IPAddress GATEWAY(192, 168, 50, 1);    // Raspberry Pi
const IPAddress SUBNET(255, 255, 255, 0);
const char *INGEST_URL = "http://192.168.50.1:8080/ingest?node=" NODE_ID; 

// Nuevos pines I2C solicitados
#define SDA_PIN 5
#define SCL_PIN 4

// Pin reasignado para el sensor DHT (para no chocar con SCL en el pin 4)
#define DHT_PIN 6
#define DHT_TYPE DHT22 // Cambia a DHT22 si tu sensor blanco es DHT22

#define SEALEVELPRESSURE_HPA (1013.25)

Adafruit_AHTX0 aht;
Adafruit_BMP280 bmp;
Adafruit_VEML7700 veml;
Adafruit_SCD30 scd;
DHT dht(DHT_PIN, DHT_TYPE);

bool ahtOk = false, bmpOk = false, vemlOk = false, scdOk = false;

// Diagnóstico: ¿el nodo ve la red IGRIS-CAMPO y con qué señal?
void diagnosticoWifi() {
  Serial.println("Buscando redes WiFi...");
  int n = WiFi.scanNetworks();
  bool visto = false;
  for (int i = 0; i < n; i++) {
    if (WiFi.SSID(i) == WIFI_SSID) {
      visto = true;
      Serial.printf("  %s visible: RSSI %d dBm, canal %d\n", WIFI_SSID, WiFi.RSSI(i), WiFi.channel(i));
    }
  }
  if (!visto) Serial.printf("  %s NO visible (%d redes encontradas)\n", WIFI_SSID, n);
  WiFi.scanDelete();
}

bool intentarWifi(uint32_t ms) {
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < ms) delay(250);
  return WiFi.status() == WL_CONNECTED;
}

void conectarWifi() {
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.onEvent([](WiFiEvent_t, WiFiEventInfo_t info) {
    Serial.printf("WiFi desconectado, motivo %u\n", info.wifi_sta_disconnected.reason);
  }, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
  diagnosticoWifi();
  WiFi.setAutoReconnect(true);
  WiFi.config(NODE_IP, GATEWAY, SUBNET, GATEWAY);
  if (!intentarWifi(15000)) {
    // Algunas placas pequeñas (p. ej. ESP32-C3 SuperMini) no se asocian a potencia máxima
    Serial.println("Reintentando con potencia TX reducida (8.5 dBm)");
    WiFi.disconnect();
    WiFi.setTxPower(WIFI_POWER_8_5dBm);
    intentarWifi(15000);
  }
  if (WiFi.status() == WL_CONNECTED)
    Serial.printf("WiFi OK: %s -> %s\n", WiFi.localIP().toString().c_str(), INGEST_URL);
  else
    Serial.println("WiFi sin conexion; se reintentara en segundo plano");
}

// Envía la trama a la Raspberry; también la deja en USB para depuración
void enviarTrama(const char *trama) {
  Serial.print(trama);
  if (WiFi.status() != WL_CONNECTED) return;
  HTTPClient http;
  http.setTimeout(2000);
  http.begin(INGEST_URL);
  http.addHeader("Content-Type", "text/plain");
  int code = http.POST((uint8_t *)trama, strlen(trama));
  if (code != 200) Serial.printf("POST fallo: %d\n", code);
  http.end();
}

void setup() {
  Serial.begin(115200);
  unsigned long t0 = millis();
  while (!Serial && (millis() - t0 < 3000));

  conectarWifi();

  // Inicializar I2C en SDA = 5, SCL = 4
  Wire.begin(SDA_PIN, SCL_PIN);
  dht.begin();

  // 1. AHT20
  if (aht.begin(&Wire)) ahtOk = true;

  // 2. BMP280
  if (bmp.begin(0x77, 0x58) || bmp.begin(0x76, 0x58)) {
    bmpOk = true;
    bmp.setSampling(Adafruit_BMP280::MODE_NORMAL,
                    Adafruit_BMP280::SAMPLING_X2,
                    Adafruit_BMP280::SAMPLING_X16,
                    Adafruit_BMP280::FILTER_X16,
                    Adafruit_BMP280::STANDBY_MS_500);
  }

  // 3. VEML7700
  if (veml.begin(&Wire)) {
    vemlOk = true;
    veml.setGain(VEML7700_GAIN_1);
    veml.setIntegrationTime(VEML7700_IT_100MS);
  }

  // 4. SCD-30
  if (scd.begin()) {
    scdOk = true;
  }
}

void loop() {
  // 1. AHT20
  float aht_t = 0.0, aht_h = 0.0;
  if (ahtOk) {
    sensors_event_t hum, temp;
    aht.getEvent(&hum, &temp);
    aht_t = temp.temperature;
    aht_h = hum.relative_humidity; // <- Corregido aquí
  }

  // 2. BMP280
  float bmp_t = 0.0, bmp_p = 0.0, bmp_alt = 0.0;
  if (bmpOk) {
    bmp_t   = bmp.readTemperature();
    bmp_p   = bmp.readPressure() / 100.0F;
    bmp_alt = bmp.readAltitude(SEALEVELPRESSURE_HPA);
  }

  // 3. VEML7700
  float veml_lux = 0.0;
  if (vemlOk) {
    veml_lux = veml.readLux();
  }

  // 4. SCD-30
  float scd_co2 = 0.0, scd_t = 0.0, scd_h = 0.0;
  if (scdOk && scd.dataReady()) {
    if (scd.read()) {
      scd_co2 = scd.CO2;
      scd_t   = scd.temperature;
      scd_h   = scd.relative_humidity;
    }
  }

  // 5. DHT
  float dht_t = dht.readTemperature();
  float dht_h = dht.readHumidity();
  if (isnan(dht_t)) dht_t = 0.0;
  if (isnan(dht_h)) dht_h = 0.0;

  // Trama por WiFi (y copia por USB):
  char trama[160];
  snprintf(trama, sizeof(trama), "$DATA,%.2f,%.2f,%.2f,%.2f,%.1f,%.1f,%.1f,%.2f,%.2f,%.2f,%.2f*\n",
                aht_t, aht_h, bmp_t, bmp_p, bmp_alt, veml_lux,
                scd_co2, scd_t, scd_h, dht_t, dht_h);
  enviarTrama(trama);

  delay(1500);
}