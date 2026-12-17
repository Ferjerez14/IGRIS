"""Constantes configurables de la app IGRIS - Bombas peristalticas."""

# Caudal maximo permitido en la interfaz (mL/min). La app usa el menor entre
# este valor y el que informa el firmware en /info (depende de la calibracion).
CAUDAL_MAX_MLMIN = 75.0

# Volumen maximo de una dosis (mL)
VOLUMEN_MAX_ML = 1000.0

# Polling de /status (tambien sirve de heartbeat para el firmware)
POLL_MS = 500

# Tiempos de espera de cada comando
TIMEOUT_SERIAL_S = 1.5
TIMEOUT_HTTP_S = 2.0

# Reconexion automatica: fallos seguidos que la disparan y periodo de reintento
FALLOS_PARA_RECONECTAR = 3
REINTENTO_MS = 2000

# Puerto HTTP del firmware
HTTP_PUERTO = 80

# Identificacion USB del Arduino UNO R4 WiFi (para autodeteccion)
R4_VID = 0x2341
R4_PIDS = (0x1002, 0x006D)

# Calibracion: valores por defecto del asistente
CAL_VUELTAS = 10
CAL_CAUDAL = 10.0
CAL_DENSIDAD = 1.000   # g/mL (agua)
