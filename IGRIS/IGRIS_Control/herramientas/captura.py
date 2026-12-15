"""
captura.py - pide a la pantalla IGRIS lo que está mostrando y lo guarda como PNG.
También permite enviar comandos (demo, tap X Y) antes de capturar.

Uso:
  python captura.py COM12 salida.png                 # captura simple
  python captura.py COM12 salida.png demo "tap 80 80" # envía comandos y luego captura
  python captura.py COM12 --log 10                    # solo muestra el monitor serie 10 s
Requiere: pip install pyserial pillow
"""
import sys
import time

import serial
from PIL import Image

W, H = 320, 240


def leer_hasta(ser, marca, timeout=5):
    buf = b""
    t0 = time.time()
    while marca not in buf:
        if time.time() - t0 > timeout:
            raise TimeoutError(f"no llegó {marca!r}; recibido: {buf[-300:]!r}")
        buf += ser.read(ser.in_waiting or 1)
    return buf


def main():
    puerto = sys.argv[1]
    ser = serial.Serial()
    ser.port, ser.baudrate, ser.timeout = puerto, 115200, 0.2
    ser.dtr = False          # evita reiniciar la placa al abrir el puerto
    ser.rts = False
    ser.open()
    time.sleep(0.3)
    if sys.argv[2] == "--log":
        fin = time.time() + float(sys.argv[3] if len(sys.argv) > 3 else 10)
        while time.time() < fin:
            d = ser.read(ser.in_waiting or 1)
            if d:
                sys.stdout.write(d.decode("utf-8", "replace"))
        return
    salida = sys.argv[2]
    for cmd in sys.argv[3:]:
        if cmd.startswith("espera"):
            time.sleep(float(cmd.split()[1]))
            continue
        ser.write((cmd + "\n").encode())
        time.sleep(1.2)
    ser.reset_input_buffer()
    ser.write(b"cap\n")
    leer_hasta(ser, b"IGRISCAP\n")
    datos = b""
    t0 = time.time()
    while len(datos) < W * H * 2 and time.time() - t0 < 10:
        datos += ser.read(W * H * 2 - len(datos))
    if len(datos) < W * H * 2:
        raise RuntimeError(f"captura incompleta ({len(datos)} bytes)")
    img = Image.new("RGB", (W, H))
    px = img.load()
    for i in range(W * H):
        # el lienzo guarda los píxeles RGB565 con los bytes intercambiados
        v = (datos[2 * i] << 8) | datos[2 * i + 1]
        r, g, b = (v >> 11) & 31, (v >> 5) & 63, v & 31
        px[i % W, i // W] = (r * 255 // 31, g * 255 // 63, b * 255 // 31)
    img.save(salida)
    print("captura guardada en", salida)


if __name__ == "__main__":
    main()
