"""
puente_suelo.py - lleva la humedad de suelo de los rizotrones a la pantalla IGRIS

Cada INTERVALO segundos consulta la API de ingesta (igris-api, 127.0.0.1:8000),
calcula el promedio de humedad de todos los rizotrones y lo envía a la pantalla
por UDP con el mismo mensaje que documenta README.md:

    {"t":"stat","n":"suelo","hum":57.3,"nr":4}

Promedio: primero la media de cada rizotrón (sus sensores con calidad "ok",
como en el dashboard) y luego la media entre rizotrones, para que todos pesen
lo mismo aunque a uno le falle un sensor. Solo se usan rizotrones con lecturas
de los últimos MAX_EDAD segundos; si no hay ninguno no se envía nada y la
pantalla muestra cuánto hace desde el último dato.

Los campos ph, ce y temp no se envían todavía (sensores no conectados), por lo
que la pantalla los muestra como "--".

Uso:  python3 puente_suelo.py            (corre en bucle)
      python3 puente_suelo.py --una-vez  (envía una vez y muestra el mensaje)
Sin dependencias externas (solo Python 3).
"""
import json
import os
import socket
import sys
import time
import urllib.request
from datetime import datetime, timezone

API = os.environ.get("IGRIS_API", "http://127.0.0.1:8000/api/v1/rhizotrons")
PANTALLA = (os.environ.get("IGRIS_PANTALLA_IP", "192.168.50.20"), 4210)
INTERVALO = float(os.environ.get("IGRIS_PUENTE_INTERVALO", "5"))
MAX_EDAD = float(os.environ.get("IGRIS_PUENTE_MAX_EDAD", "600"))   # 10 min


def promedio_humedad():
    with urllib.request.urlopen(API, timeout=5) as r:
        tarjetas = json.load(r)
    ahora = datetime.now(timezone.utc)
    medias = []
    for t in tarjetas:
        if t.get("humidity_mean") is None or not t.get("last_ts"):
            continue
        ts = datetime.fromisoformat(t["last_ts"].replace("Z", "+00:00"))
        if ts.tzinfo is None:
            ts = ts.replace(tzinfo=timezone.utc)
        if (ahora - ts).total_seconds() > MAX_EDAD:
            continue
        medias.append(t["humidity_mean"])
    if not medias:
        return None, 0
    return sum(medias) / len(medias), len(medias)


def main():
    una_vez = "--una-vez" in sys.argv
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    ultimo_error = None
    while True:
        try:
            hum, n = promedio_humedad()
            if hum is not None:
                msg = json.dumps({"t": "stat", "n": "suelo", "hum": round(hum, 1), "nr": n},
                                 separators=(",", ":"))
                s.sendto(msg.encode(), PANTALLA)
                if una_vez:
                    print(f"{PANTALLA[0]}:{PANTALLA[1]} <- {msg}")
            elif una_vez:
                print("sin lecturas recientes de humedad; no se envía nada")
            ultimo_error = None
        except Exception as e:                       # API caída, red, etc.: reintentar
            if str(e) != ultimo_error:
                print(f"error: {e}", file=sys.stderr, flush=True)
                ultimo_error = str(e)
        if una_vez:
            return
        time.sleep(INTERVALO)


if __name__ == "__main__":
    main()
