// =====================================================================
//  IGRIS - Configuración de la pantalla (ESP32-S3 2.8" ES3C28P)
//  Edita SOLO este archivo para adaptar red, horario y nombres.
//  La red (WIFI_SSID / WIFI_PASS / PUERTO_UDP) debe ser IGUAL en los
//  sketches IGRIS_Luces_R4 e IGRIS_Bombas_R4.
// =====================================================================
#pragma once

// ---------- Red WiFi ----------
// Por defecto usa la red IGRIS-CAMPO (punto de acceso de la Raspberry Pi),
// la misma que ya usan los sensores de ambiente y suelo.
// MODO_AP = 1 -> la pantalla CREA su propia red (sirve sin Raspberry; sin
//                internet la hora se ajusta a mano en "Sistema").
#define MODO_AP      0
#define WIFI_SSID    "IGRIS-CAMPO"
#define WIFI_PASS    "igrisadmin"
#define PUERTO_UDP   4210              // mismo puerto en todos los equipos

// IP fija dentro de IGRIS-CAMPO (rango libre .11-.99). Pon USAR_IP_FIJA 0 para DHCP.
#define USAR_IP_FIJA 1
#define IP_PANTALLA  192, 168, 50, 20
#define IP_GATEWAY   192, 168, 50, 1   // Raspberry Pi
#define IP_MASCARA   255, 255, 255, 0

// ---------- Hora ----------
// Zona horaria POSIX. Chile continental (cambia solo el horario de verano):
#define ZONA_HORARIA "<-04>4<-03>,M9.1.6/24,M4.1.6/24"
#define SERVIDOR_NTP  "192.168.50.1"   // la Raspberry (si corre chrony/ntp)
#define SERVIDOR_NTP2 "pool.ntp.org"   // internet, si la Raspberry lo comparte

// ---------- Pantalla ----------
#define ROTACION        1      // 1 = horizontal, conector USB a la derecha. Prueba 3 si sale al revés
#define INVERTIR_COLOR  true   // el panel IPS de esta placa necesita inversión
#define BRILLO_DEFECTO  200    // 10..255
#define BRILLO_REPOSO   25     // brillo tras inactividad (0 = no atenuar)
#define REPOSO_MS       120000 // 2 minutos sin tocar -> se atenúa

// ---------- Microbioma: nombres de las bombas peristálticas ----------
#define NUM_BOMBAS 3
static const char* NOMBRE_BOMBA[NUM_BOMBAS] = { "Bomba 1", "Bomba 2", "Bomba 3" };

// ---------- Fotoperiodo ----------
#define PASO_MINUTOS 15        // cada toque en +/- mueve la hora en 15 min
