"""Traduce lo que se escribe en la consola a comandos del firmware.

Acepta:
  - Comandos nativos:  /run?id=1&rate=5   (la "/" inicial es opcional)
  - G-code basico (traducido en la app, el firmware no habla G-code):
      G1 X<mL> Y<mL> F<mL/min>   dosis: X = bomba 1, Y = bomba 2 (negativo = reversa)
      G0 ...                     igual que G1
      M3 X<mL/min> Y<mL/min>     continuo (negativo = reversa); M3 X0 detiene
      M5 | M0 | M112             parada general
  - Atajos: run 1 5 | dose 1 2.5 10 | stop [1] | status | info | cal 1 0.512
"""

from __future__ import annotations

import re

from transport import cmd_cal, cmd_dose, cmd_run, cmd_stop

AYUDA = """Comandos:
  /run?id=1&rate=5          continuo (nativo)      run 1 5      | run 2 -3
  /dose?id=1&ml=2&rate=10   dosis (nativo)         dose 1 2 10
  /stop  /stop?id=1         parada                 stop | stop 1
  /status  /info            estado / informacion   status | info
  /cal?id=1&mlv=0.5         calibracion            cal 1 0.5
G-code (lo traduce la app):
  G1 X2 Y1.5 F10   dosis 2 mL en B1 y 1.5 mL en B2 a 10 mL/min
  M3 X5 Y-3        continuo B1 a 5 y B2 a -3 mL/min (X0 detiene)
  M5 / M0 / M112   parada general"""


class ErrorConsola(ValueError):
    pass


def _f(s: str) -> float:
    try:
        return float(s.replace(",", "."))
    except ValueError:
        raise ErrorConsola(f"numero invalido: {s}") from None


def _palabras_gcode(linea: str) -> dict[str, float]:
    d = {}
    for letra, num in re.findall(r"([A-Z])\s*(-?[\d.,]+)", linea):
        d[letra] = _f(num)
    return d


class Traductor:
    def __init__(self):
        self.f_actual = 5.0   # ultimo F (mL/min) usado en G-code

    def traducir(self, texto: str) -> list[str]:
        """Devuelve la lista de comandos a enviar. Lanza ErrorConsola si no entiende."""
        t = texto.strip()
        if not t:
            return []
        t = t.split(";")[0].strip()          # comentarios G-code
        if not t:
            return []
        if t.startswith("/") or re.match(r"^(run|dose|stop|status|info|cal)\?", t, re.I):
            return [t if t.startswith("/") else "/" + t]

        partes = t.split()
        cab = partes[0].lower()
        try:
            if cab == "run" and len(partes) == 3:
                return [cmd_run(int(partes[1]), _f(partes[2]))]
            if cab == "dose" and len(partes) == 4:
                return [cmd_dose(int(partes[1]), _f(partes[2]), _f(partes[3]))]
            if cab == "stop":
                return [cmd_stop(int(partes[1]) if len(partes) > 1 else None)]
            if cab in ("status", "info") and len(partes) == 1:
                return ["/" + cab]
            if cab == "cal" and len(partes) == 3:
                return [cmd_cal(int(partes[1]), _f(partes[2]))]
        except ErrorConsola:
            raise
        except ValueError:
            raise ErrorConsola("parametros invalidos (el id es 1 o 2; escribe 'ayuda')") from None

        g = t.upper()
        m = re.match(r"^([GM])0*(\d+)\b", g)
        if m:
            codigo = m.group(1) + m.group(2)
            w = _palabras_gcode(g[m.end():])
            if codigo in ("M0", "M5", "M112"):
                return [cmd_stop()]
            if codigo in ("G0", "G1"):
                if "F" in w:
                    if w["F"] <= 0:
                        raise ErrorConsola("F debe ser > 0")
                    self.f_actual = w["F"]
                cmds = [cmd_dose(i, w[e], self.f_actual)
                        for i, e in ((1, "X"), (2, "Y")) if e in w and w[e] != 0]
                if not cmds:
                    raise ErrorConsola("G1 necesita X y/o Y distintos de 0 (mL)")
                return cmds
            if codigo == "M3":
                cmds = [cmd_run(i, w[e]) for i, e in ((1, "X"), (2, "Y")) if e in w]
                if not cmds:
                    raise ErrorConsola("M3 necesita X y/o Y (mL/min)")
                return cmds
            raise ErrorConsola(f"{codigo} no soportado (escribe 'ayuda')")
        raise ErrorConsola("no entiendo el comando (escribe 'ayuda')")
