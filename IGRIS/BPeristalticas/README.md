# IGRIS · Bombas peristálticas

Este proyecto controla 2 bombas peristálticas JWPS01 (motores NEMA17) con un **Arduino UNO R4 WiFi**, un **CNC Shield V3** y 2 drivers **DRV8825** configurados a 1/16 de paso. Incluye:

- **Firmware** (`firmware/bombas_r4wifi/`), controlable por USB Serial y por WiFi (HTTP) con el mismo protocolo.
- **App de escritorio** (`app/`) en Python + PySide6, empaquetable como `.exe`.

```
BPeristalticas/
  referencia/                 bombas_r4wifi.ino original (no modificar)
  firmware/bombas_r4wifi/     bombas_r4wifi.ino, secrets.h.example (secrets.h va en .gitignore)
  app/                        main.py, transport.py, comunicacion.py, config.py, ui/, assets/
  requirements.txt
  empaquetar.ps1              genera dist\IGRIS_Bombas\IGRIS_Bombas.exe
```

## Hardware

| Señal | Pin R4 | Nota |
|---|---|---|
| Bomba 1 (slot X) STEP / DIR | D2 / D5 | |
| Bomba 2 (slot Y) STEP / DIR | D3 / D6 | |
| EN (común) | D8 | Activo en LOW. Se habilita solo con alguna bomba en marcha |

- Motores con 12 V en el borne del shield. El Arduino se alimenta por USB o VIN.
- Micropaso 1/16 (jumper solo en M2): `MICROPASOS = 16`, lo que da 3200 pasos por vuelta.

## Firmware

### Configuración (constantes al inicio de `bombas_r4wifi.ino`)

| Constante | Valor | Qué hace |
|---|---|---|
| `MICROPASOS` | 16 | Micropasos del driver |
| `ML_POR_VUELTA_DEF` | 0.50 | mL por vuelta si la EEPROM no tiene calibración |
| `MAX_PASOS_S` | 8000 | Velocidad máxima por bomba (150 rpm). Con 0.5 mL/vuelta equivale a 75 mL/min |
| `ACELERACION` | 4000 pasos/s² | Rampa de arranque y de frenado |
| `HEARTBEAT_MS` | 5000 | Detiene las bombas en modo continuo si no llega ningún comando en ese tiempo. `0` lo desactiva |
| `INVERTIR_DIR` | {false,false} | Invierte el sentido de giro de una bomba |
| `TICK_HZ` | 25000 | Frecuencia de la interrupción que genera los pasos |

### WiFi
Copia `secrets.h.example` como `secrets.h` y completa el SSID y la clave. Si dejas el SSID vacío, la placa funciona solo por USB. La IP fija por defecto es `192.168.50.23` en la red IGRIS-CAMPO; para usar DHCP, comenta `USAR_IP_FIJA`.

### Protocolo (idéntico por USB y por HTTP)

- **USB:** 115200 baudios, una línea por comando, con DTR activo (el puente USB del R4 lo necesita).
- **WiFi:** `GET http://IP/<comando>`. Responde JSON con la cabecera `Access-Control-Allow-Origin: *`.

| Comando | Acción |
|---|---|
| `/run?id=N&rate=X` | Modo continuo a X mL/min (negativo = reversa, 0 = detener) |
| `/dose?id=N&ml=X&rate=Y` | Dosifica X mL a Y mL/min, con rampa, y se detiene sola (ml negativo = reversa) |
| `/stop?id=N` · `/stop` | Parada de una bomba · parada general |
| `/status` | Modo, caudal, mL restantes, progreso y `fin_dosis` de cada bomba |
| `/cal?id=N&mlv=X` | Fija los mL por vuelta y los guarda en EEPROM |
| `/info` | Versión, WiFi, IP, RSSI, micropasos, calibración, caudal máximo y carga de la ISR. `/info?reset=1` reinicia las medidas de la ISR |

Ejemplo por USB: `/run?id=1&rate=10` → `{"ok":true,"cmd":"run","id":1,"rate":10.000}`

La placa también envía eventos sin que se los pidan: `{"evento":"inicio"...}`, `{"evento":"wifi"...}` y `{"evento":"heartbeat"...}`.

### Tiempo real
- Los pasos los genera una **interrupción de timer (GPT) a 25 kHz** que llama a `AccelStepper::runSpeed()`. En el `loop()` no hay `delay()`. Aunque el WiFiS3 tarde milisegundos en cada operación (pasa por el puente serial al ESP32), los motores no pierden pasos.
- **La rampa de aceleración y frenado es propia** y se calcula una vez por ms con `float`. No se usa `AccelStepper::run()` porque calcula en `double` en cada paso, y en el R4 eso saturaba la CPU con ambas bombas al máximo.
- **Corrección de cuantización:** el intervalo entre pasos se ajusta tick a tick con acumulación de error, para que el caudal promedio sea exacto aunque el tick sea de 40 µs.
- **Pines rápidos:** STEP y DIR se escriben directo al registro del puerto (`digitalWrite` del R4 es lento). El pulso STEP dura ≥ 2 µs y DIR se fija ≥ 1 µs antes del pulso (el DRV8825 pide ≥ 650 ns).
- **Reintento WiFi:** no bloquea (`WiFi.setTimeout(0)`) y solo se hace con las bombas detenidas.

Medido en la placa con ambas bombas a 8000 pasos/s: **la ISR ocupa ~30 % de la CPU** y `/status` responde por USB en ~60 ms.

### Compilar y cargar (arduino-cli, Windows)
```powershell
$cli = "C:\Program Files\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe"
& $cli core install arduino:renesas_uno
& $cli lib install AccelStepper
& $cli board list                                   # buscar el COM del UNO R4 WiFi
cd "C:\Users\ferje\Proyectos\Proyecto IGRIS\IGRIS\BPeristalticas\firmware"
& $cli compile --fqbn arduino:renesas_uno:unor4wifi bombas_r4wifi
& $cli upload  -p COM19 --fqbn arduino:renesas_uno:unor4wifi bombas_r4wifi
```

## App de control

```powershell
cd "C:\Users\ferje\Proyectos\Proyecto IGRIS\IGRIS\BPeristalticas"
pip install -r requirements.txt
python app\main.py
```

- **Conexión:**
  - **USB:** elige un puerto o "Autodetectar R4" (detecta la placa por su VID/PID USB).
  - **WiFi:** escribe la IP y usa "Probar". La app recuerda la última IP y el último puerto.
  - Un indicador muestra el estado y la app **reconecta sola** tras 3 fallos seguidos.
- **Comunicación en un QThread:** la interfaz nunca se congela. La app consulta `/status` cada 500 ms, y ese sondeo también sirve de heartbeat.
- **Tarjeta por bomba:**
  - estado con color: detenida, continuo, reversa o dosis;
  - modo continuo con botones Adelante / Reversa / Detener;
  - dosis con barra de progreso en tiempo real.
- **PARADA DE EMERGENCIA** siempre visible, también con la tecla **Esc**. Envía `/stop`.
- **Joystick** entre las dos tarjetas: el eje horizontal controla la bomba 1 y el vertical la bomba 2. El caudal es proporcional al desplazamiento, con zona muerta en el centro, y "Caudal máx" fija el caudal en el borde. Al soltar la perilla, ambas bombas se detienen.
- **Consola** bajo el registro. Acepta tres tipos de comando:
  - **Nativos:** `/run?id=1&rate=5`.
  - **Atajos:** `run 1 5`, `dose 2 1.5 10`, `stop`, `cal 1 0.5`.
  - **G-code básico:** `G1 X2 Y1.5 F10` dosifica mL en X = bomba 1 e Y = bomba 2; `M3 X5 Y-3` activa el modo continuo; `M5`/`M0`/`M112` detienen todo.

  Las flechas ↑/↓ recorren el historial y `ayuda` muestra la lista. El firmware no habla G-code: la app lo traduce.
- **Asistente de calibración:**
  1. Elige la bomba y el número de vueltas N.
  2. La bomba dosifica exactamente N vueltas.
  3. Ingresas la masa en gramos y la densidad.
  4. La app calcula `mL/vuelta = masa / densidad / N` y lo envía con `/cal`, que lo guarda en EEPROM.
- **Registro** de comandos y respuestas. El sondeo de `/status` está oculto por defecto.
- **Límites** en `app/config.py`: `CAUDAL_MAX_MLMIN`, `VOLUMEN_MAX_ML`, `POLL_MS`, timeouts, etc. El caudal máximo efectivo es el menor entre `CAUDAL_MAX_MLMIN` y el que informa el firmware.
- **Logo:** `app/assets/igris_logo.png`. Si no existe, la app muestra el texto "IGRIS". También se usa como ícono de la ventana y del `.exe`.

### Empaquetar (.exe)
```powershell
powershell -ExecutionPolicy Bypass -File .\empaquetar.ps1
# -> dist\IGRIS_Bombas\IGRIS_Bombas.exe   (copia la carpeta completa)
```
