# IGRIS Control: pantalla táctil, luces de fotoperiodo y bombas de microbioma

```
                     Red WiFi "IGRIS-CAMPO"  (AP de la Raspberry, 192.168.50.x)
   ┌──────────────────────┐        UDP 4210, JSON         ┌─────────────────────────┐
   │ Pantalla ESP32-S3    │ ───── set / ping ───────────▶ │ UNO R4 WiFi  LUCES      │──▶ relé luces
   │ 2.8" táctil  (.20)   │ ◀──── stat (cada 2 s) ─────── │ (.21)                   │
   │                      │                               └───────────┬─────────────┘
   │                      │ ───── set / ping ───────────▶ ┌───────────┴─────────────┐
   │                      │ ◀──── stat ────────────────── │ UNO R4 WiFi  BOMBAS     │──▶ driver ─▶ 3 bombas
   └──────────────────────┘                               │ (.22)                   │
              ▲                                           └───────────┬─────────────┘
              │ stat ambiente / suelo (opcional)                      │ USB (mismo JSON)
              │                                                       ▼
        ┌─────┴───────────────────────────────────────────────────────────┐
        │ Raspberry Pi 192.168.50.1: AP + servidor :8080 + monitor_igris.py │
        └─────────────────────────────────────────────────────────────────┘
```

## Por qué este protocolo

- **WiFi + UDP con mensajes JSON** en la misma red `IGRIS-CAMPO` que ya usan tus sensores.
  La pantalla habla **directo** con cada Arduino, sin pasar por la Raspberry. Si la
  Raspberry se apaga, todo sigue funcionando (salvo el router: ver *Sin Raspberry*).
- **Los Arduino mandan.** Cada nodo guarda su configuración en EEPROM y la ejecuta solo.
  La pantalla funciona como control remoto: envía un cambio (`set`) y lo reintenta hasta
  que el `stat` del nodo lo confirma. Si se corta la luz o se reinicia la pantalla, no
  se pierde nada.
- **El mismo JSON por USB.** La Raspberry, conectada por USB a los R4, puede leer los
  estados y enviar órdenes con exactamente los mismos mensajes, sin usar la red.
- Se descartó **ESP-NOW**: el UNO R4 WiFi usa su ESP32-S3 interno solo como módem y
  ESP-NOW no está disponible desde el sketch. Si más adelante quieres un broker central,
  los mismos mensajes se pueden pasar a **MQTT** (Mosquitto en la Raspberry).

## Mensajes (UDP 4210, una línea JSON)

| De → a | Mensaje | Significado |
|---|---|---|
| Pantalla → todos | `{"t":"ping","n":"pantalla","loc":1765530720,"utc":1765541520}` | Cada 3 s. Da la hora local a los nodos y les indica la IP de la pantalla |
| Pantalla → luces | `{"t":"set","n":"luces","modo":0,"on":360,"off":1320}` | modo 0=AUTO 1=ON 2=OFF; horas en minutos (360 = 06:00) |
| Luces → todos | `{"t":"stat","n":"luces","modo":0,"on":360,"off":1320,"luz":1,"hv":1,"min":615,"rssi":-55}` | Cada 2 s y como respuesta a un `set` |
| Pantalla → bombas | `{"t":"set","n":"bombas","on":[1,0,1],"p":[45,70,20]}` | encendida/detenida y % de flujo por bomba |
| Bombas → todos | `{"t":"stat","n":"bombas","on":[1,0,1],"p":[45,70,20],"q":[120,120,120],"rssi":-60}` | `q` = mL/min al 100 % (calibración) |
| Cualquiera → bombas | `{"t":"cal","n":"bombas","i":0,"q":118.5}` | Calibra la bomba 1 |
| Raspberry → pantalla | `{"t":"stat","n":"ambiente","temp":26.3,"hr":68,"lux":18000,"co2":600}` | Opcional: datos en la página Sensores |
| Raspberry → pantalla | `{"t":"stat","n":"suelo","ph":6.4,"ce":1.2,"hum":24,"temp":21.5}` | Opcional |

## Carpetas

| Carpeta | Qué es |
|---|---|
| `IGRIS_Pantalla/` | Firmware de la pantalla ESP32-S3. **Configuración en `config.h`** |
| `IGRIS_Luces_R4/` | Arduino UNO R4 WiFi de luces. Configuración al inicio del `.ino` |
| `IGRIS_Bombas_R4/` | Arduino UNO R4 WiFi de bombas. Configuración al inicio del `.ino` |
| `libraries/` | TFT_eSPI (ya configurada para la ES3C28P) y ArduinoJson |
| `herramientas/generar_assets.py` | Regenera `assets.h` (logo, íconos y fuentes con tildes) |
| `herramientas/captura.py` | Guarda en PNG lo que muestra la pantalla, por USB |
| `herramientas/monitor_igris.py` | Monitor y control desde la Raspberry Pi |
| `herramientas/puente_suelo.py` | En la Raspberry (servicio `igris-puente-suelo`): cada 5 s envía a la pantalla la humedad promedio de los rizotrones leída de `igris-api` |

## Compilar y subir

**Con el script** (PowerShell, usa el arduino-cli que trae el Arduino IDE):
```powershell
.\compilar.ps1 pantalla COM12
.\compilar.ps1 luces COM5      # el puerto que tenga cada R4
.\compilar.ps1 bombas COM6
```

**Con el Arduino IDE:** copia `libraries\TFT_eSPI` y `libraries\ArduinoJson` a la carpeta
`libraries` de tu sketchbook (hoy es `C:\ESP32-S3-Touch-LCD-3.5-Demo\Arduino\libraries`;
ahí todavía no hay TFT_eSPI) y elige:
- Pantalla: *ESP32S3 Dev Module*, Flash 16MB, PSRAM **OPI PSRAM**, Partition *16M Flash (3MB APP/9.9MB FATFS)*, USB CDC On Boot **Enabled**.
- Nodos: *Arduino UNO R4 WiFi* (paquete *Arduino UNO R4 Boards*).

## Cableado

**Luces (UNO R4 WiFi):** módulo de relé en **D7** (VCC 5V, GND). Muchos módulos se activan
con LOW: en ese caso pon `RELE_ACTIVO_ALTO false`. Para 220 V usa un relé o SSR del amperaje
adecuado y una caja cerrada.

**Bombas (UNO R4 WiFi), ejemplo con TB6612FNG** (2 canales por chip; la 3.ª bomba usa un
segundo TB6612, un DRV8871 o un MOSFET):

| Bomba | PWM (velocidad) | IN1 (dirección) | IN2 |
|---|---|---|---|
| 1 | D3 → PWMA | D2 → AIN1 | AIN2 a GND |
| 2 | D5 → PWMB | D4 → BIN1 | BIN2 a GND |
| 3 | D6 → PWM 2.º driver | D8 → IN1 | IN2 a GND |

Pon STBY del TB6612 a 5V, VM a la fuente de las bombas (12 V típico) y une las **GND**
de la fuente y del Arduino. Con un MOSFET de nivel lógico basta el pin PWM (pon `-1` en
`PIN_IN1`) y un diodo en paralelo con el motor.

Ajusta `PWM_MINIMO` si la bomba zumba pero no gira con porcentajes bajos. Calibra cada
bomba: al 100 % durante 1 min sobre una probeta, y envía por el monitor serie del R4
`{"t":"cal","n":"bombas","i":0,"q":<mL medidos>}`. La pantalla mostrará los mL/min reales.

## Uso de la pantalla

- **Inicio:** 4 tarjetas: Fotoperiodo, Microbioma, Sensores y Sistema. Toca una para entrar.
- **Fotoperiodo:** el dial de 24 h muestra en amarillo el periodo de luz y con un punto la
  hora actual. Elige AUTO / ON / OFF y ajusta encendido y apagado en pasos de 15 min
  (mantén apretado para avanzar rápido).
- **Microbioma:** interruptor y deslizador (0-100 %) por bomba, botones −/+ para ajuste
  fino y **DETENER TODO**.
- **Sistema:** estado de la red y de los nodos, ajuste manual de hora (si no hay NTP) y brillo.
- Tras 2 min sin tocar, la pantalla se atenúa; el primer toque solo la despierta.

## Hora

La pantalla obtiene la hora por NTP (primero de la Raspberry 192.168.50.1, luego de
internet) con la zona horaria de Chile continental y su horario de verano, y la reparte a
los nodos cada 3 s. Si la Raspberry no tiene NTP, instala `chrony` o ajusta la hora a mano en
*Sistema*. El nodo de luces sin hora deja las luces **apagadas** en modo AUTO (ON/OFF fijo
funciona igual) y la pantalla avisa "El nodo aún no tiene hora".

## Sin Raspberry

Pon `MODO_AP 1` en `config.h`: la pantalla crea la red `IGRIS-CAMPO` y los nodos se conectan
a ella. En ese caso usa `USAR_IP_FIJA 0` en los nodos o cambia sus IP a `192.168.4.x`.

## Pruebas sin los Arduino

Con la pantalla conectada por USB, en el monitor serie (115200) escribe:
- `demo`: simula ambos nodos y los sensores, para probar la interfaz completa
- `tap X Y`: simula un toque
- `cap`: envía una captura. Para guardarla: `python herramientas\captura.py COM12 pantalla.png`
