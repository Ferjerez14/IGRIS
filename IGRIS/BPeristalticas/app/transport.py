"""Capa de transporte: el mismo protocolo por USB (Serial) o WiFi (HTTP).

El firmware acepta la misma ruta por ambos medios, por ejemplo
"/run?id=1&rate=10", y responde una linea JSON. La interfaz solo usa
Transport.enviar(cmd) -> dict y no sabe por donde viaja el comando.
"""

from __future__ import annotations

import json
import threading
import time
import urllib.error
import urllib.request
from abc import ABC, abstractmethod
from typing import Callable, Optional

import serial
from serial.tools import list_ports

import config


class TransportError(Exception):
    """Fallo de comunicacion (puerto cerrado, timeout, respuesta invalida)."""


# ---------------------------------------------------------------------------
# Constructores de comandos (iguales para USB y WiFi)
# ---------------------------------------------------------------------------
def _num(x: float) -> str:
    return f"{x:.4f}".rstrip("0").rstrip(".") or "0"


def cmd_run(id_bomba: int, caudal: float) -> str:
    return f"/run?id={id_bomba}&rate={_num(caudal)}"


def cmd_dose(id_bomba: int, ml: float, caudal: float) -> str:
    return f"/dose?id={id_bomba}&ml={_num(ml)}&rate={_num(caudal)}"


def cmd_stop(id_bomba: Optional[int] = None) -> str:
    return "/stop" if id_bomba is None else f"/stop?id={id_bomba}"


def cmd_cal(id_bomba: int, mlv: float) -> str:
    return f"/cal?id={id_bomba}&mlv={mlv:.5f}"


CMD_STATUS = "/status"
CMD_INFO = "/info"


# ---------------------------------------------------------------------------
# Clase base
# ---------------------------------------------------------------------------
class Transport(ABC):
    """Interfaz comun. enviar() es bloqueante: llamarlo desde un hilo aparte."""

    #: callback opcional para lineas no solicitadas (eventos del firmware)
    on_evento: Optional[Callable[[dict], None]] = None

    @abstractmethod
    def abrir(self) -> None: ...

    @abstractmethod
    def cerrar(self) -> None: ...

    @abstractmethod
    def enviar(self, cmd: str) -> dict: ...

    @property
    @abstractmethod
    def descripcion(self) -> str: ...


# ---------------------------------------------------------------------------
# USB / Serial
# ---------------------------------------------------------------------------
class SerialTransport(Transport):
    def __init__(self, puerto: str, baudios: int = 115200,
                 timeout: float = config.TIMEOUT_SERIAL_S):
        self.puerto = puerto
        self.baudios = baudios
        self.timeout = timeout
        self._ser: Optional[serial.Serial] = None
        self._buf = b""
        self._lock = threading.Lock()

    @property
    def descripcion(self) -> str:
        return f"USB {self.puerto}"

    def abrir(self) -> None:
        try:
            s = serial.Serial()
            s.port = self.puerto
            s.baudrate = self.baudios
            s.timeout = 0.02
            # El puente USB del UNO R4 WiFi solo entrega datos con DTR activo
            s.dtr = True
            s.rts = True
            s.open()
        except (serial.SerialException, OSError) as e:
            raise TransportError(f"No se pudo abrir {self.puerto}: {e}") from e
        self._ser = s
        self._buf = b""
        s.reset_input_buffer()

    def cerrar(self) -> None:
        if self._ser is not None:
            try:
                self._ser.close()
            except Exception:
                pass
        self._ser = None

    def _leer_lineas(self) -> list[bytes]:
        """Lee lo disponible y devuelve las lineas completas."""
        assert self._ser is not None
        n = self._ser.in_waiting
        self._buf += self._ser.read(n if n else 1)
        *lineas, self._buf = self._buf.split(b"\n")
        return [l.strip() for l in lineas if l.strip()]

    def _despachar_evento(self, linea: bytes) -> None:
        if self.on_evento is None:
            return
        try:
            d = json.loads(linea)
        except ValueError:
            d = {"evento": "texto", "msg": linea.decode(errors="replace")}
        self.on_evento(d)

    def enviar(self, cmd: str) -> dict:
        with self._lock:
            if self._ser is None or not self._ser.is_open:
                raise TransportError("Puerto cerrado")
            try:
                # Eventos que llegaron entre comandos
                if self._ser.in_waiting:
                    for l in self._leer_lineas():
                        self._despachar_evento(l)
                self._ser.write((cmd + "\n").encode())
                limite = time.monotonic() + self.timeout
                while time.monotonic() < limite:
                    for l in self._leer_lineas():
                        if l.startswith(b'{"ok"'):
                            try:
                                return json.loads(l)
                            except ValueError as e:
                                raise TransportError(f"JSON invalido: {l[:80]!r}") from e
                        self._despachar_evento(l)
            except (serial.SerialException, OSError) as e:
                raise TransportError(f"Error de puerto: {e}") from e
            raise TransportError(f"Sin respuesta a {cmd}")


# ---------------------------------------------------------------------------
# WiFi / HTTP
# ---------------------------------------------------------------------------
class HttpTransport(Transport):
    def __init__(self, ip: str, puerto: int = config.HTTP_PUERTO,
                 timeout: float = config.TIMEOUT_HTTP_S):
        self.ip = ip.strip()
        self.puerto = puerto
        self.timeout = timeout
        # Sin proxies del sistema: la placa esta en la red local
        self._opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))

    @property
    def descripcion(self) -> str:
        return f"WiFi {self.ip}"

    def abrir(self) -> None:
        if not self.ip:
            raise TransportError("IP vacia")

    def cerrar(self) -> None:
        pass

    def enviar(self, cmd: str) -> dict:
        url = f"http://{self.ip}:{self.puerto}{cmd}"
        try:
            with self._opener.open(url, timeout=self.timeout) as r:
                cuerpo = r.read()
        except urllib.error.HTTPError as e:
            cuerpo = e.read()   # el firmware responde JSON tambien en 400
        except (urllib.error.URLError, OSError, TimeoutError) as e:
            raise TransportError(f"Sin conexion con {self.ip}: {e}") from e
        try:
            return json.loads(cuerpo)
        except ValueError as e:
            raise TransportError(f"Respuesta invalida de {self.ip}") from e


# ---------------------------------------------------------------------------
# Puertos
# ---------------------------------------------------------------------------
def listar_puertos() -> list[tuple[str, str, bool]]:
    """[(puerto, descripcion, es_r4)] ordenado con el R4 primero."""
    res = []
    for p in list_ports.comports():
        es_r4 = p.vid == config.R4_VID and p.pid in config.R4_PIDS
        desc = "Arduino UNO R4 WiFi" if es_r4 else (p.description or p.device)
        res.append((p.device, desc, es_r4))
    res.sort(key=lambda t: (not t[2], t[0]))
    return res


def autodetectar_r4() -> Optional[str]:
    for dev, _, es_r4 in listar_puertos():
        if es_r4:
            return dev
    return None
