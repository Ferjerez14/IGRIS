"""
monitor_igris.py - escucha y controla la red IGRIS desde la Raspberry Pi (o un PC)

Escuchar todo lo que circula (estados de luces, bombas y pings de la pantalla):
    python3 monitor_igris.py

Enviar órdenes:
    python3 monitor_igris.py luces AUTO 06:00 22:00
    python3 monitor_igris.py luces ON
    python3 monitor_igris.py bombas 1:45 2:70 3:off        (bomba:porcentaje u off)
    python3 monitor_igris.py hora                           (difunde la hora local a los nodos)
    python3 monitor_igris.py sensores ambiente temp=26.3 hr=68 lux=18000 co2=600
    python3 monitor_igris.py sensores suelo ph=6.4 ce=1.2 hum=24 temp=21.5

La opción "sensores" sirve para mostrar en la pantalla los datos que tus
sensores ya envían al servidor de la Raspberry (puerto 8080): llama a
enviar() desde ese servidor cada vez que llegue una lectura.
Sin dependencias externas (solo Python 3).
"""
import json
import socket
import sys
import time
import calendar

PUERTO = 4210
# Difusión a la red IGRIS-CAMPO (192.168.50.x). Se usa la dirección de la subred y no
# 255.255.255.255 para que salga por el WiFi aunque la Pi también tenga cable/internet.
DIFUSION = ("192.168.50.255", PUERTO)


def socket_udp():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    return s


def enviar(msg, destino=DIFUSION):
    s = socket_udp()
    s.sendto(json.dumps(msg, separators=(",", ":")).encode(), destino)
    s.close()
    print(">>", msg)


def minutos(hhmm):
    h, m = hhmm.split(":")
    return int(h) * 60 + int(m)


def escuchar():
    s = socket_udp()
    s.bind(("", PUERTO))
    print(f"Escuchando UDP {PUERTO} (Ctrl+C para salir)")
    while True:
        datos, (ip, _) = s.recvfrom(1024)
        try:
            m = json.loads(datos)
        except ValueError:
            continue
        hora = time.strftime("%H:%M:%S")
        if m.get("t") == "stat" and m.get("n") == "luces":
            modo = ["AUTO", "ON", "OFF"][m.get("modo", 0)]
            print(f"{hora} {ip:15} LUCES  {modo:4} {m['on']//60:02}:{m['on']%60:02}-"
                  f"{m['off']//60:02}:{m['off']%60:02}  luz={'SI' if m.get('luz') else 'no'}"
                  f"  hora={'ok' if m.get('hv') else 'SIN HORA'}  {m.get('rssi')} dBm")
        elif m.get("t") == "stat" and m.get("n") == "bombas":
            b = "  ".join(f"B{i+1}={'%d%%' % p if on else 'off'}"
                          for i, (on, p) in enumerate(zip(m["on"], m["p"])))
            print(f"{hora} {ip:15} BOMBAS {b}  {m.get('rssi')} dBm")
        else:
            print(f"{hora} {ip:15} {datos.decode(errors='replace')}")


def main(a):
    if not a:
        return escuchar()
    if a[0] == "luces":
        modo = {"AUTO": 0, "ON": 1, "OFF": 2}[a[1].upper()]
        msg = {"t": "set", "n": "luces", "modo": modo}
        if len(a) >= 4:
            msg["on"], msg["off"] = minutos(a[2]), minutos(a[3])
        enviar(msg)
    elif a[0] == "bombas":
        on, p = [None] * 3, [None] * 3
        for arg in a[1:]:
            i, v = arg.split(":")
            i = int(i) - 1
            if v.lower() == "off":
                on[i] = 0
            else:
                on[i], p[i] = 1, int(v)
        # los valores no indicados (None) el nodo los deja como están
        enviar({"t": "set", "n": "bombas", "on": on, "p": p})
    elif a[0] == "hora":
        utc = int(time.time())
        loc = calendar.timegm(time.localtime(utc))
        enviar({"t": "ping", "n": "raspberry", "loc": loc, "utc": utc})
    elif a[0] == "sensores":
        msg = {"t": "stat", "n": a[1]}
        for kv in a[2:]:
            k, v = kv.split("=")
            msg[k] = float(v)
        enviar(msg)
    else:
        print(__doc__)


if __name__ == "__main__":
    main(sys.argv[1:])
