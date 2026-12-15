"""
generar_assets.py  -  IGRIS
Genera IGRIS_Pantalla/assets.h con:
  * Logo IGRIS (RGB565 + canal alfa) en dos tamaños
  * Íconos antialiasados (máscaras alfa de 8 bits, se colorean en la pantalla)
  * Fuentes suaves (formato .vlw de TFT_eSPI) con tildes y ñ

Uso:  python generar_assets.py
Requiere: Pillow  (pip install pillow)
"""
import math
import os
import struct
from PIL import Image, ImageChops, ImageDraw, ImageFont

AQUI = os.path.dirname(os.path.abspath(__file__))
SALIDA = os.path.join(AQUI, "..", "IGRIS_Pantalla", "assets.h")
LOGO = os.path.join(AQUI, "logo_igris.png")
FUENTE = "C:/Windows/Fonts/bahnschrift.ttf"   # tipografía similar a la del logo
SS = 4                                         # sobre-muestreo para antialiasing

out = []


def c_bytes(nombre, data, tipo="uint8_t"):
    out.append(f"static const {tipo} {nombre}[{len(data)}] PROGMEM = {{")
    for i in range(0, len(data), 24):
        out.append("  " + ",".join(f"0x{b:02X}" for b in data[i:i + 24]) + ",")
    out.append("};")


def c_words(nombre, data):
    out.append(f"static const uint16_t {nombre}[{len(data)}] PROGMEM = {{")
    for i in range(0, len(data), 16):
        out.append("  " + ",".join(f"0x{w:04X}" for w in data[i:i + 16]) + ",")
    out.append("};")


def rgb565(r, g, b):
    return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)


# ---------------------------------------------------------------- logo
def logo(nombre, alto):
    im = Image.open(LOGO).convert("RGBA")
    bbox = im.getbbox()
    im = im.crop(bbox)
    ancho = round(im.width * alto / im.height)
    # premultiplicar para no generar bordes oscuros al reducir
    im = im.convert("RGBa").resize((ancho, alto), Image.LANCZOS).convert("RGBA")
    px = im.load()
    col, alf = [], []
    for y in range(alto):
        for x in range(ancho):
            r, g, b, a = px[x, y]
            col.append(rgb565(r, g, b))
            alf.append(a)
    out.append(f"// Logo IGRIS {ancho}x{alto}")
    out.append(f"#define {nombre.upper()}_W {ancho}\n#define {nombre.upper()}_H {alto}")
    c_words(nombre + "_rgb", col)
    c_bytes(nombre + "_a", alf)


# ---------------------------------------------------------------- íconos
def lienzo(n):
    im = Image.new("L", (n * SS, n * SS), 0)
    return im, ImageDraw.Draw(im), n * SS


def capsula(d, cx, cy, largo, grosor, ang, fill=255):
    """Rectángulo de puntas redondas rotado (forma de bacteria)."""
    dx, dy = math.cos(ang) * (largo - grosor) / 2, math.sin(ang) * (largo - grosor) / 2
    d.line([(cx - dx, cy - dy), (cx + dx, cy + dy)], fill=fill, width=int(grosor))
    r = grosor / 2
    for sx in (-1, 1):
        d.ellipse([cx + sx * dx - r, cy + sx * dy - r, cx + sx * dx + r, cy + sx * dy + r], fill=fill)


def hoja(img, cx, cy, largo, ancho, ang):
    capa = Image.new("L", img.size, 0)
    d = ImageDraw.Draw(capa)
    d.ellipse([cx - largo / 2, cy - ancho / 2, cx + largo / 2, cy + ancho / 2], fill=255)
    capa = capa.rotate(-math.degrees(ang), center=(cx, cy), resample=Image.BICUBIC)
    return ImageChops.lighter(img, capa)


def ic_sol(n):
    im, d, S = lienzo(n)
    c = S / 2
    d.ellipse([c - S * .21, c - S * .21, c + S * .21, c + S * .21], fill=255)
    for k in range(8):
        a = k * math.pi / 4
        d.line([(c + math.cos(a) * S * .32, c + math.sin(a) * S * .32),
                (c + math.cos(a) * S * .45, c + math.sin(a) * S * .45)], fill=255, width=int(S * .085))
    return im


def ic_luna(n):
    im, d, S = lienzo(n)
    d.ellipse([S * .12, S * .12, S * .84, S * .84], fill=255)
    d.ellipse([S * .34, S * .02, S * 1.02, S * .70], fill=0)
    return im


def ic_bacteria(n):
    im, d, S = lienzo(n)
    capsula(d, S * .40, S * .40, S * .66, S * .30, math.radians(-35))
    for (x, y) in ((.26, .50), (.40, .40), (.54, .30)):
        d.ellipse([S * x - S * .045, S * y - S * .045, S * x + S * .045, S * y + S * .045], fill=0)
    d.ellipse([S * .58, S * .58, S * .96, S * .96], fill=255)           # coco (bacteria redonda)
    d.ellipse([S * .70, S * .70, S * .78, S * .78], fill=0)
    d.ellipse([S * .08, S * .74, S * .26, S * .92], fill=255)           # coco pequeño
    return im


def ic_planta(n):
    im, d, S = lienzo(n)
    d.line([(S * .48, S * .95), (S * .48, S * .38)], fill=255, width=int(S * .07))
    im = hoja(im, S * .30, S * .40, S * .40, S * .20, math.radians(-30))
    im = hoja(im, S * .68, S * .28, S * .44, S * .22, math.radians(-150))
    d = ImageDraw.Draw(im)
    d.ellipse([S * .58, S * .56, S * .90, S * .88], fill=255)          # tomate
    d.ellipse([S * .66, S * .62, S * .72, S * .68], fill=0)            # brillo
    return im


def ic_suelo(n):
    im, d, S = lienzo(n)
    d.line([(S * .50, S * .50), (S * .50, S * .24)], fill=255, width=int(S * .06))
    im = hoja(im, S * .36, S * .22, S * .28, S * .14, math.radians(-25))
    im = hoja(im, S * .64, S * .22, S * .28, S * .14, math.radians(25))
    d = ImageDraw.Draw(im)
    for k, y in enumerate((.56, .68)):
        pts = [(S * x / 40, S * y + math.sin(x / 40 * math.pi * 3 + k) * S * .025) for x in range(2, 39)]
        d.line(pts, fill=255, width=int(S * .06), joint="curve")
    for (x, y) in ((.15, .84), (.35, .90), (.55, .82), (.75, .90), (.90, .82), (.25, .78), (.65, .96)):
        d.ellipse([S * x - S * .035, S * y - S * .035, S * x + S * .035, S * y + S * .035], fill=255)
    return im


def ic_ambiente(n):
    im, d, S = lienzo(n)
    sx, sy = S * .64, S * .34
    d.ellipse([sx - S * .15, sy - S * .15, sx + S * .15, sy + S * .15], fill=255)
    for k in range(7):
        a = math.radians(-200 + k * 36)
        d.line([(sx + math.cos(a) * S * .22, sy + math.sin(a) * S * .22),
                (sx + math.cos(a) * S * .31, sy + math.sin(a) * S * .31)], fill=255, width=int(S * .06))
    nube = [(.30, .62, .19), (.52, .54, .22), (.72, .66, .15)]
    m = S * .06   # contorno para separar la nube del sol
    for (x, y, r) in nube:
        d.ellipse([S * x - S * r - m, S * y - S * r - m, S * x + S * r + m, S * y + S * r + m], fill=0)
    d.rectangle([S * .12 - m, S * .62, S * .86 + m, S * .82 + m], fill=0)
    for (x, y, r) in nube:
        d.ellipse([S * x - S * r, S * y - S * r, S * x + S * r, S * y + S * r], fill=255)
    d.rounded_rectangle([S * .11, S * .60, S * .87, S * .81], radius=S * .1, fill=255)
    return im


def ic_engranaje(n):
    im, d, S = lienzo(n)
    c = S / 2
    for k in range(8):
        a = k * math.pi / 4
        capa = Image.new("L", im.size, 0)
        dc = ImageDraw.Draw(capa)
        dc.rectangle([c - S * .08, c - S * .47, c + S * .08, c], fill=255)
        capa = capa.rotate(math.degrees(a), center=(c, c), resample=Image.BICUBIC)
        im = ImageChops.lighter(im, capa)
    d = ImageDraw.Draw(im)
    d.ellipse([c - S * .34, c - S * .34, c + S * .34, c + S * .34], fill=255)
    d.ellipse([c - S * .14, c - S * .14, c + S * .14, c + S * .14], fill=0)
    return im


def ic_termometro(n):
    im, d, S = lienzo(n)
    d.rounded_rectangle([S * .36, S * .06, S * .60, S * .70], radius=S * .12, fill=255)
    d.ellipse([S * .28, S * .58, S * .68, S * .96], fill=255)
    d.rounded_rectangle([S * .43, S * .14, S * .53, S * .66], radius=S * .05, fill=0)
    d.ellipse([S * .37, S * .67, S * .59, S * .89], fill=0)
    d.rectangle([S * .45, S * .40, S * .51, S * .74], fill=255)
    d.ellipse([S * .40, S * .70, S * .56, S * .86], fill=255)
    return im


def ic_gota(n):
    im, d, S = lienzo(n)
    d.ellipse([S * .22, S * .38, S * .78, S * .94], fill=255)
    d.polygon([(S * .5, S * .04), (S * .245, S * .58), (S * .755, S * .58)], fill=255)
    return im


def ic_atras(n):
    im, d, S = lienzo(n)
    w = int(S * .16)
    d.line([(S * .66, S * .14), (S * .30, S * .50), (S * .66, S * .86)], fill=255, width=w, joint="curve")
    for (x, y) in ((.66, .14), (.30, .50), (.66, .86)):
        d.ellipse([S * x - w / 2, S * y - w / 2, S * x + w / 2, S * y + w / 2], fill=255)
    return im


def ic_wifi(n):
    im, d, S = lienzo(n)
    cx, cy = S * .5, S * .86
    for r in (.30, .55, .80):
        d.arc([cx - S * r, cy - S * r, cx + S * r, cy + S * r], 225, 315, fill=255, width=int(S * .12))
    d.ellipse([cx - S * .09, cy - S * .09, cx + S * .09, cy + S * .09], fill=255)
    return im


def ic_check(n):
    im, d, S = lienzo(n)
    d.line([(S * .15, S * .52), (S * .40, S * .76), (S * .86, S * .24)], fill=255, width=int(S * .16), joint="curve")
    return im


def icono(nombre, fn, n):
    im = fn(n).resize((n, n), Image.LANCZOS)
    out.append(f"#define {nombre.upper()}_N {n}")
    c_bytes(nombre, list(im.tobytes()))


# ---------------------------------------------------------------- fuentes .vlw
CHARS = [c for c in range(0x21, 0x7F)] + [
    0xA1, 0xB0, 0xB2, 0xB3, 0xB5, 0xB7, 0xBF, 0xC1, 0xC9, 0xCD, 0xD1, 0xD3, 0xDA, 0xDC,
    0xE1, 0xE9, 0xED, 0xF1, 0xF3, 0xFA, 0xFC, 0x2013]


def fuente(nombre, px, variante, chars=CHARS):
    f = ImageFont.truetype(FUENTE, px)
    f.set_variation_by_name(variante)
    glifos = []
    for cp in sorted(chars):
        ch = chr(cp)
        x0, y0, x1, y1 = f.getbbox(ch, anchor="ls")
        w, h = max(1, x1 - x0), max(1, y1 - y0)
        im = Image.new("L", (w, h), 0)
        ImageDraw.Draw(im).text((-x0, -y0), ch, font=f, fill=255, anchor="ls")
        glifos.append((cp, h, w, round(f.getlength(ch)), -y0, x0, im.tobytes()))
    asc = -f.getbbox("d", anchor="ls")[1]
    desc = f.getbbox("p", anchor="ls")[3]
    data = struct.pack(">6i", len(glifos), 11, px, 0, asc, desc)
    for (cp, h, w, adv, dy, dx, _) in glifos:
        data += struct.pack(">7i", cp, h, w, adv, dy, dx, 0)
    for g in glifos:
        data += g[6]
    nm = b"Bahnschrift"
    data += bytes([len(nm)]) + nm + b"\0" + bytes([len(nm)]) + nm + b"\0" + b"\x01"
    out.append(f"// Fuente {variante} {px}px ({len(glifos)} glifos)")
    c_bytes(nombre, data)


# ---------------------------------------------------------------- main
out.append("// ARCHIVO GENERADO por herramientas/generar_assets.py - no editar a mano")
out.append("#pragma once\n#include <Arduino.h>\n")
logo("logo_grande", 112)
logo("logo_mini", 26)

for nombre, fn, n in [
    ("ic_sol32", ic_sol, 32), ("ic_luna32", ic_luna, 32), ("ic_bacteria32", ic_bacteria, 32),
    ("ic_ambiente32", ic_ambiente, 32), ("ic_engranaje32", ic_engranaje, 32),
    ("ic_planta30", ic_planta, 30), ("ic_bacteria30", ic_bacteria, 30),
    ("ic_suelo30", ic_suelo, 30), ("ic_ambiente30", ic_ambiente, 30),
    ("ic_termo20", ic_termometro, 20), ("ic_gota20", ic_gota, 20), ("ic_sol20", ic_sol, 20),
    ("ic_suelo20", ic_suelo, 20),
    ("ic_atras18", ic_atras, 18), ("ic_wifi16", ic_wifi, 16), ("ic_check14", ic_check, 14),
]:
    icono(nombre, fn, n)

fuente("f_peq", 12, "Regular")
fuente("f_texto", 15, "Regular")
fuente("f_negrita", 16, "SemiBold")
fuente("f_titulo", 19, "SemiBold SemiCondensed")
fuente("f_grande", 30, "SemiBold", [c for c in range(0x20 + 1, 0x7F)] + [0xB0])

with open(SALIDA, "w", encoding="utf-8") as fh:
    fh.write("\n".join(out) + "\n")
print("OK ->", os.path.normpath(SALIDA), f"({os.path.getsize(SALIDA) // 1024} KB de texto)")

# Vista previa de los íconos para revisarlos en el PC
prev = Image.new("RGB", (16 * 40, 50), (14, 58, 56))
for i, fn in enumerate([ic_sol, ic_luna, ic_bacteria, ic_ambiente, ic_engranaje, ic_planta, ic_suelo,
                        ic_termometro, ic_gota, ic_atras, ic_wifi, ic_check]):
    m = fn(32).resize((32, 32), Image.LANCZOS)
    prev.paste((255, 255, 255), (8 + i * 40, 9), m)
prev.save(os.path.join(AQUI, "vista_previa_iconos.png"))
