"""Hilo de comunicacion: la UI nunca espera al puerto ni a la red.

ComWorker vive en un QThread. Recibe comandos por senales (cola de eventos de
Qt, se procesan en orden), hace el polling de /status y gestiona la
reconexion automatica. Todo lo que devuelve llega a la UI como senales.
"""

from __future__ import annotations

import time
from typing import Callable, Optional

from PySide6.QtCore import QObject, QThread, QTimer, Signal, Slot

import config
from transport import (CMD_INFO, CMD_STATUS, SerialTransport, Transport,
                       TransportError, autodetectar_r4)

# Estados de conexion
DESCONECTADO = "desconectado"
CONECTANDO = "conectando"
CONECTADO = "conectado"
RECONECTANDO = "reconectando"


class ComWorker(QObject):
    estado = Signal(str, str)               # estado, detalle
    respuesta = Signal(str, dict, float)    # comando, json, ms
    fallo = Signal(str, str)                # comando, mensaje
    evento = Signal(dict)                   # lineas no solicitadas del firmware
    info = Signal(dict)                     # respuesta de /info
    status = Signal(dict)                   # respuesta de /status

    def __init__(self):
        super().__init__()
        self._fabrica: Optional[Callable[[], Transport]] = None
        self._tr: Optional[Transport] = None
        self._auto_usb = False
        self._fallos = 0
        self._estado = DESCONECTADO
        self._poll: Optional[QTimer] = None
        self._reintento: Optional[QTimer] = None

    # Se ejecuta dentro del hilo (los QTimer deben crearse aqui)
    @Slot()
    def iniciar(self):
        self._poll = QTimer(self)
        self._poll.setInterval(config.POLL_MS)
        self._poll.timeout.connect(self._sondear)
        self._reintento = QTimer(self)
        self._reintento.setInterval(config.REINTENTO_MS)
        self._reintento.timeout.connect(self._reconectar)

    def _set_estado(self, e: str, detalle: str = ""):
        self._estado = e
        self.estado.emit(e, detalle)

    # ------------------------------------------------------------------ API
    @Slot(object, bool)
    def conectar(self, fabrica: Callable[[], Transport], auto_usb: bool = False):
        """fabrica() crea el transporte. auto_usb: re-detectar el puerto del R4."""
        self.desconectar()
        self._fabrica = fabrica
        self._auto_usb = auto_usb
        self._set_estado(CONECTANDO, "")
        if not self._abrir():
            self._set_estado(RECONECTANDO, "no responde, reintentando")
            self._reintento.start()

    @Slot()
    def desconectar(self):
        if self._poll:
            self._poll.stop()
        if self._reintento:
            self._reintento.stop()
        if self._tr:
            self._tr.cerrar()
        self._tr = None
        self._fabrica = None
        if self._estado != DESCONECTADO:
            self._set_estado(DESCONECTADO, "")

    @Slot(str)
    def enviar(self, cmd: str):
        self._ejecutar(cmd)

    @Slot(str)
    def probar(self, ip: str):
        """Prueba una IP sin cambiar la conexion actual (boton 'Probar')."""
        from transport import HttpTransport
        t = HttpTransport(ip)
        t0 = time.perf_counter()
        try:
            r = t.enviar(CMD_INFO)
            ms = (time.perf_counter() - t0) * 1000
            self.respuesta.emit(f"[prueba {ip}] {CMD_INFO}", r, ms)
        except TransportError as e:
            self.fallo.emit(f"[prueba {ip}] {CMD_INFO}", str(e))

    # ------------------------------------------------------------ interno
    def _abrir(self) -> bool:
        if self._fabrica is None:
            return False
        if self._tr:
            self._tr.cerrar()
            self._tr = None
        try:
            tr = self._fabrica()
            if self._auto_usb and isinstance(tr, SerialTransport):
                # El COM puede cambiar al reconectar el cable
                puerto = autodetectar_r4()
                if puerto:
                    tr.puerto = puerto
            tr.on_evento = self.evento.emit
            tr.abrir()
            self._tr = tr
            r = self._ejecutar(CMD_INFO, contar_fallo=False)
            if r is None:
                tr.cerrar()
                self._tr = None
                return False
        except TransportError as e:
            self.fallo.emit("conectar", str(e))
            return False
        self._fallos = 0
        self._reintento.stop()
        self._set_estado(CONECTADO, self._tr.descripcion)
        self._poll.start()
        return True

    def _reconectar(self):
        if self._abrir():
            self._reintento.stop()

    def _sondear(self):
        self._ejecutar(CMD_STATUS)

    def _ejecutar(self, cmd: str, contar_fallo: bool = True) -> Optional[dict]:
        if self._tr is None:
            self.fallo.emit(cmd, "sin conexion")
            return None
        t0 = time.perf_counter()
        try:
            r = self._tr.enviar(cmd)
        except TransportError as e:
            self.fallo.emit(cmd, str(e))
            if contar_fallo:
                self._fallos += 1
                if self._fallos >= config.FALLOS_PARA_RECONECTAR and self._estado == CONECTADO:
                    self._poll.stop()
                    self._tr.cerrar()
                    self._tr = None
                    self._set_estado(RECONECTANDO, str(e))
                    self._reintento.start()
            return None
        ms = (time.perf_counter() - t0) * 1000
        self._fallos = 0
        self.respuesta.emit(cmd, r, ms)
        if cmd.startswith(CMD_STATUS) and r.get("ok"):
            self.status.emit(r)
        elif cmd.startswith(CMD_INFO) and r.get("ok"):
            self.info.emit(r)
        return r


class Comunicacion(QObject):
    """Envoltorio que crea el hilo y expone senales para la UI."""

    _sig_conectar = Signal(object, bool)
    _sig_desconectar = Signal()
    _sig_enviar = Signal(str)
    _sig_probar = Signal(str)

    def __init__(self, parent=None):
        super().__init__(parent)
        self.hilo = QThread()
        self.hilo.setObjectName("comunicacion")
        self.worker = ComWorker()
        self.worker.moveToThread(self.hilo)
        self.hilo.started.connect(self.worker.iniciar)
        self._sig_conectar.connect(self.worker.conectar)
        self._sig_desconectar.connect(self.worker.desconectar)
        self._sig_enviar.connect(self.worker.enviar)
        self._sig_probar.connect(self.worker.probar)
        self.hilo.start()

    def conectar(self, fabrica, auto_usb=False):
        self._sig_conectar.emit(fabrica, auto_usb)

    def desconectar(self):
        self._sig_desconectar.emit()

    def enviar(self, cmd: str):
        self._sig_enviar.emit(cmd)

    def probar(self, ip: str):
        self._sig_probar.emit(ip)

    def cerrar(self):
        self._sig_desconectar.emit()
        self.hilo.quit()
        self.hilo.wait(3000)
