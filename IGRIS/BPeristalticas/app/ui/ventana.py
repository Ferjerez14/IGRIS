"""Ventana principal de IGRIS - Bombas peristalticas."""

from __future__ import annotations

import time
from pathlib import Path

from PySide6.QtCore import QEvent, QSettings, Qt
from PySide6.QtGui import QFont, QKeySequence, QPixmap, QShortcut, QTextCursor
from PySide6.QtWidgets import (QCheckBox, QComboBox, QFrame, QHBoxLayout,
                               QLabel, QLineEdit, QMainWindow, QPlainTextEdit,
                               QPushButton, QSplitter, QStackedWidget,
                               QVBoxLayout, QWidget)

import config
from comunicacion import (CONECTADO, CONECTANDO, DESCONECTADO, RECONECTANDO,
                          Comunicacion)
from transport import (HttpTransport, SerialTransport, cmd_stop,
                       listar_puertos)
from ui import tema
from ui.calibracion import AsistenteCalibracion
from ui.joystick import PanelJoystick
from ui.tarjeta_bomba import TarjetaBomba
from consola import AYUDA, ErrorConsola, Traductor

COLOR_ESTADO = {
    DESCONECTADO: tema.GRIS,
    CONECTANDO: tema.AMBAR,
    RECONECTANDO: tema.AMBAR,
    CONECTADO: tema.VERDE,
}


def logo_pixmap(ruta: Path, alto: int) -> QPixmap | None:
    if not ruta.exists():
        return None
    pm = QPixmap(str(ruta))
    if pm.isNull():
        return None
    return pm.scaledToHeight(alto, Qt.SmoothTransformation)


class Ventana(QMainWindow):
    def __init__(self, dir_assets: Path):
        super().__init__()
        self.setWindowTitle("IGRIS · Bombas peristálticas")
        self.resize(1380, 900)
        self.ajustes = QSettings("IGRIS", "BPeristalticas")
        self.com = Comunicacion(self)
        self.info: dict = {}
        self.asistente: AsistenteCalibracion | None = None
        self._ultimo_ok = 0.0

        central = QWidget()
        self.setCentralWidget(central)
        raiz = QVBoxLayout(central)
        raiz.setContentsMargins(16, 12, 16, 12)
        raiz.setSpacing(12)

        raiz.addWidget(self._cabecera(dir_assets))
        raiz.addWidget(self._barra_conexion())

        # Tarjetas + log (el log se puede achicar con el divisor)
        div = QSplitter(Qt.Vertical)
        arriba = QWidget()
        la = QVBoxLayout(arriba)
        la.setContentsMargins(0, 0, 0, 0)
        la.setSpacing(12)
        fila = QHBoxLayout()
        fila.setSpacing(12)
        self.tarjetas = [TarjetaBomba(1, "X"), TarjetaBomba(2, "Y")]
        self.joystick = PanelJoystick()
        self.joystick.comando.connect(self.enviar)
        for w in (self.tarjetas[0], self.joystick, self.tarjetas[1]):
            if isinstance(w, TarjetaBomba):
                w.comando.connect(self.enviar)
            fila.addWidget(w)
        la.addLayout(fila)
        la.addWidget(self._panel_calibracion())
        div.addWidget(arriba)
        div.addWidget(self._panel_log())
        div.setStretchFactor(0, 4)
        div.setStretchFactor(1, 1)
        div.setSizes([620, 230])
        raiz.addWidget(div, 1)

        # Senales de comunicacion
        w = self.com.worker
        w.estado.connect(self._on_estado)
        w.respuesta.connect(self._on_respuesta)
        w.fallo.connect(self._on_fallo)
        w.evento.connect(self._on_evento)
        w.info.connect(self._on_info)
        w.status.connect(self._on_status)

        # Atajo de emergencia: Esc
        QShortcut(QKeySequence(Qt.Key_Escape), self, activated=self.emergencia)

        self._cargar_ajustes()
        self._on_estado(DESCONECTADO, "")

    # ================================================================ UI
    def _cabecera(self, dir_assets: Path) -> QWidget:
        f = QFrame()
        f.setObjectName("panel")
        h = QHBoxLayout(f)
        h.setContentsMargins(16, 10, 16, 10)
        logo = QLabel()
        pm = logo_pixmap(dir_assets / "igris_logo.png", 64)
        if pm:
            logo.setPixmap(pm)
        else:
            # Placeholder hasta que se agregue app/assets/igris_logo.png
            logo.setText("IGRIS")
            logo.setStyleSheet(f"font-size:28pt; font-weight:800; letter-spacing:4px;"
                               f"color:{tema.TURQUESA};")
        h.addWidget(logo)
        h.addSpacing(10)
        tt = QVBoxLayout()
        t = QLabel("Bombas peristálticas")
        t.setObjectName("titulo")
        self.lbl_sub = QLabel("UNO R4 WiFi · CNC Shield V3 · 2x DRV8825")
        self.lbl_sub.setObjectName("subtitulo")
        tt.addWidget(t)
        tt.addWidget(self.lbl_sub)
        h.addLayout(tt)
        h.addStretch()
        self.btn_emergencia = QPushButton("⚠  PARADA DE EMERGENCIA")
        self.btn_emergencia.setObjectName("emergencia")
        self.btn_emergencia.setToolTip("Detiene ambas bombas (/stop). Atajo: Esc")
        self.btn_emergencia.setMinimumHeight(56)
        self.btn_emergencia.clicked.connect(self.emergencia)
        h.addWidget(self.btn_emergencia)
        return f

    def _barra_conexion(self) -> QWidget:
        f = QFrame()
        f.setObjectName("panel")
        h = QHBoxLayout(f)
        h.setContentsMargins(12, 8, 12, 8)
        h.addWidget(QLabel("Conexión"))
        self.cb_modo = QComboBox()
        self.cb_modo.addItems(["USB", "WiFi"])
        h.addWidget(self.cb_modo)

        # USB
        self.pila_modo = QStackedWidget()
        wu = QWidget()
        hu = QHBoxLayout(wu)
        hu.setContentsMargins(0, 0, 0, 0)
        self.cb_puerto = QComboBox()
        self.cb_puerto.setMinimumWidth(260)
        self.btn_refrescar = QPushButton("↻")
        self.btn_refrescar.setToolTip("Buscar puertos")
        self.btn_refrescar.setFixedWidth(40)
        hu.addWidget(self.cb_puerto)
        hu.addWidget(self.btn_refrescar)
        # WiFi
        ww = QWidget()
        hw = QHBoxLayout(ww)
        hw.setContentsMargins(0, 0, 0, 0)
        self.ed_ip = QLineEdit()
        self.ed_ip.setPlaceholderText("IP de la placa, ej. 192.168.50.23")
        self.ed_ip.setMinimumWidth(220)
        self.btn_probar = QPushButton("Probar")
        hw.addWidget(self.ed_ip)
        hw.addWidget(self.btn_probar)
        self.pila_modo.addWidget(wu)
        self.pila_modo.addWidget(ww)
        h.addWidget(self.pila_modo)

        self.btn_conectar = QPushButton("Conectar")
        self.btn_conectar.setObjectName("primario")
        self.btn_conectar.setMinimumWidth(120)
        h.addWidget(self.btn_conectar)
        h.addSpacing(12)
        self.lbl_led = QLabel("●")
        self.lbl_estado = QLabel("desconectado")
        h.addWidget(self.lbl_led)
        h.addWidget(self.lbl_estado)
        h.addStretch()
        self.lbl_info = QLabel("")
        self.lbl_info.setObjectName("tenue")
        h.addWidget(self.lbl_info)

        self.cb_modo.currentIndexChanged.connect(self.pila_modo.setCurrentIndex)
        self.btn_refrescar.clicked.connect(self._refrescar_puertos)
        self.btn_conectar.clicked.connect(self._conectar_desconectar)
        self.btn_probar.clicked.connect(self._probar_ip)
        self.ed_ip.returnPressed.connect(self._conectar_desconectar)
        self._refrescar_puertos()
        return f

    def _panel_calibracion(self) -> QWidget:
        f = QFrame()
        f.setObjectName("panel")
        h = QHBoxLayout(f)
        h.setContentsMargins(16, 10, 16, 10)
        t = QLabel("Calibración")
        t.setStyleSheet("font-weight:600;")
        h.addWidget(t)
        self.lbl_calib = QLabel("mL por vuelta: --")
        self.lbl_calib.setObjectName("tenue")
        h.addWidget(self.lbl_calib)
        h.addStretch()
        self.btn_asistente = QPushButton("Asistente de calibración...")
        self.btn_asistente.clicked.connect(self._abrir_asistente)
        h.addWidget(self.btn_asistente)
        return f

    def _panel_log(self) -> QWidget:
        f = QFrame()
        f.setObjectName("panel")
        v = QVBoxLayout(f)
        v.setContentsMargins(12, 8, 12, 10)
        h = QHBoxLayout()
        t = QLabel("Registro")
        t.setStyleSheet("font-weight:600;")
        h.addWidget(t)
        h.addStretch()
        self.chk_status = QCheckBox("mostrar /status")
        self.chk_status.setToolTip("El sondeo de /status (cada 500 ms) se oculta por defecto")
        h.addWidget(self.chk_status)
        b = QPushButton("Limpiar")
        b.clicked.connect(lambda: self.log.clear())
        h.addWidget(b)
        v.addLayout(h)
        self.log = QPlainTextEdit()
        self.log.setReadOnly(True)
        self.log.setMaximumBlockCount(3000)
        v.addWidget(self.log)
        # Consola: comandos nativos, atajos o G-code basico
        hc = QHBoxLayout()
        prompt = QLabel(">")
        prompt.setStyleSheet(f"color:{tema.TURQUESA}; font-family:{tema.MONO}; font-weight:700;")
        self.ed_consola = QLineEdit()
        self.ed_consola.setPlaceholderText(
            "Escribe un comando:  /run?id=1&rate=5   ·   dose 2 1.5 10   ·   G1 X2 F10   ·   "
            "M5   ·   ayuda")
        self.ed_consola.setStyleSheet(f"font-family:{tema.MONO};")
        self.ed_consola.returnPressed.connect(self._consola_enviar)
        self.ed_consola.installEventFilter(self)
        b_env = QPushButton("Enviar")
        b_env.clicked.connect(self._consola_enviar)
        hc.addWidget(prompt)
        hc.addWidget(self.ed_consola, 1)
        hc.addWidget(b_env)
        v.addLayout(hc)
        self.traductor = Traductor()
        self.historial: list[str] = []
        self.pos_hist = 0
        return f

    def _consola_enviar(self):
        texto = self.ed_consola.text().strip()
        if not texto:
            return
        if not self.historial or self.historial[-1] != texto:
            self.historial.append(texto)
        self.pos_hist = len(self.historial)
        self.ed_consola.clear()
        if texto.lower() in ("ayuda", "help", "?"):
            for l in AYUDA.splitlines():
                self._log(l, tema.TEXTO_2)
            return
        try:
            cmds = self.traductor.traducir(texto)
        except ErrorConsola as e:
            self._log(f"? {texto}: {e}", tema.ROJO)
            return
        if self.btn_conectar.text() == "Conectar":
            self._log("Sin conexión: conecta la placa primero.", tema.ROJO)
            return
        if len(cmds) > 1 or cmds[0] != texto:
            self._log(f"  {texto}  →  {'  '.join(cmds)}", tema.TEXTO_2)
        for c in cmds:
            self.enviar(c)

    def eventFilter(self, obj, ev):
        # Flechas arriba/abajo en la consola: historial de comandos
        if obj is getattr(self, "ed_consola", None) and ev.type() == QEvent.KeyPress \
                and ev.key() in (Qt.Key_Up, Qt.Key_Down) and self.historial:
            d = -1 if ev.key() == Qt.Key_Up else 1
            self.pos_hist = max(0, min(len(self.historial), self.pos_hist + d))
            self.ed_consola.setText(self.historial[self.pos_hist]
                                    if self.pos_hist < len(self.historial) else "")
            return True
        return super().eventFilter(obj, ev)

    # ========================================================= acciones
    def _refrescar_puertos(self):
        actual = self.cb_puerto.currentData()
        self.cb_puerto.clear()
        self.cb_puerto.addItem("Autodetectar R4", "auto")
        for dev, desc, es_r4 in listar_puertos():
            self.cb_puerto.addItem(f"{dev}  —  {desc}" + ("  ★" if es_r4 else ""), dev)
        i = self.cb_puerto.findData(actual or self.ajustes.value("puerto", "auto"))
        self.cb_puerto.setCurrentIndex(max(i, 0))

    def _conectar_desconectar(self):
        if self.btn_conectar.text() != "Conectar":
            self.com.desconectar()
            return
        if self.cb_modo.currentIndex() == 0:
            puerto = self.cb_puerto.currentData()
            auto = puerto == "auto"
            if auto:
                from transport import autodetectar_r4
                puerto = autodetectar_r4()
                if not puerto:
                    self._log("No se encontró ningún UNO R4 WiFi por USB.", tema.ROJO)
                    return
            self.com.conectar(lambda p=puerto: SerialTransport(p), auto)
            self.ajustes.setValue("puerto", self.cb_puerto.currentData())
        else:
            ip = self.ed_ip.text().strip()
            if not self._ip_valida(ip):
                self._log(f"IP inválida: '{ip}'", tema.ROJO)
                return
            self.com.conectar(lambda i=ip: HttpTransport(i), False)
            self.ajustes.setValue("ip", ip)
        self.ajustes.setValue("modo", self.cb_modo.currentIndex())

    @staticmethod
    def _ip_valida(ip: str) -> bool:
        partes = ip.split(".")
        return len(partes) == 4 and all(p.isdigit() and 0 <= int(p) <= 255 for p in partes)

    def _probar_ip(self):
        ip = self.ed_ip.text().strip()
        if not self._ip_valida(ip):
            self._log(f"IP inválida: '{ip}'", tema.ROJO)
            return
        self._log(f"Probando {ip} ...", tema.TEXTO_2)
        self.ajustes.setValue("ip", ip)
        self.com.probar(ip)

    def enviar(self, cmd: str):
        self.com.enviar(cmd)

    def emergencia(self):
        self._log("PARADA DE EMERGENCIA", tema.ROJO)
        self.com.enviar(cmd_stop())

    def _abrir_asistente(self):
        mlv = list(self.info.get("mlv", [0.5, 0.5]))
        cmax = list(self.info.get("caudal_max", [config.CAUDAL_MAX_MLMIN] * 2))
        cmax = [min(c, config.CAUDAL_MAX_MLMIN) for c in cmax]
        self.asistente = AsistenteCalibracion(self, mlv, cmax)
        self.asistente.comando.connect(self.enviar)
        self.asistente.finished.connect(self._cerrar_asistente)
        self.asistente.show()

    def _cerrar_asistente(self):
        if self.asistente and self.asistente._guardado:
            self.enviar("/info")   # refresca calibracion y caudales maximos
        self.asistente = None

    # ======================================================= senales
    def _on_estado(self, estado: str, detalle: str):
        c = COLOR_ESTADO.get(estado, tema.GRIS)
        self.lbl_led.setStyleSheet(f"color:{c}; font-size:14pt;")
        self.lbl_estado.setText(estado + (f"  ·  {detalle}" if detalle else ""))
        conectado = estado == CONECTADO
        for t in self.tarjetas:
            t.set_conectado(conectado)
        self.joystick.setEnabled(conectado)
        self.btn_asistente.setEnabled(conectado)
        activo = estado != DESCONECTADO
        self.btn_conectar.setText("Desconectar" if activo else "Conectar")
        self.cb_modo.setEnabled(not activo)
        self.pila_modo.setEnabled(not activo)
        if estado == DESCONECTADO:
            self.lbl_info.setText("")
        self._log(f"estado: {estado} {detalle}", c)

    def _on_info(self, r: dict):
        self.info = r
        wifi = r.get("wifi", "")
        ip = r.get("ip") or "-"
        rssi = f"{r.get('rssi')} dBm" if r.get("wifi") == "conectado" else ""
        self.lbl_info.setText(f"fw {r.get('fw')}  ·  WiFi {wifi}  {ip}  {rssi}  ·  "
                              f"1/{r.get('micropasos')} paso")
        mlv = r.get("mlv", [0, 0])
        cmax = r.get("caudal_max", [0, 0])
        for i, t in enumerate(self.tarjetas):
            t.set_limites(cmax[i], mlv[i])
        self.joystick.set_limites(cmax)
        self.lbl_calib.setText(f"mL por vuelta:  B1 = {mlv[0]:.5f}   ·   B2 = {mlv[1]:.5f}")
        if wifi == "conectado" and r.get("ip"):
            # Recordar la IP de la placa para usarla por WiFi
            self.ajustes.setValue("ip", r["ip"])
            if not self.ed_ip.text():
                self.ed_ip.setText(r["ip"])

    def _on_status(self, r: dict):
        for t, b in zip(self.tarjetas, r.get("bombas", [])):
            t.actualizar(b)
        if self.asistente:
            self.asistente.actualizar_status(r)

    def _on_respuesta(self, cmd: str, r: dict, ms: float):
        es_status = cmd.startswith("/status")
        if not es_status or self.chk_status.isChecked():
            color = tema.TEXTO if r.get("ok") else tema.ROJO
            self._log(f"> {cmd}", tema.TURQUESA)
            self._log(f"< {_compacto(r)}   ({ms:.0f} ms)", color)
        if self.asistente:
            self.asistente.respuesta(cmd, r)
        if cmd.startswith("[prueba"):
            ok = r.get("ok")
            self._log(f"Prueba WiFi: {'OK, la placa responde' if ok else 'respuesta con error'}",
                      tema.VERDE if ok else tema.ROJO)
        if cmd.startswith("/cal") and r.get("ok"):
            self.enviar("/info")

    def _on_fallo(self, cmd: str, msg: str):
        self._log(f"! {cmd}: {msg}", tema.ROJO)

    def _on_evento(self, d: dict):
        color = tema.AMBAR if d.get("evento") == "heartbeat" else tema.TEXTO_2
        self._log(f"* {_compacto(d)}", color)

    # ============================================================ util
    def _log(self, texto: str, color: str = tema.TEXTO):
        hora = time.strftime("%H:%M:%S")
        texto = texto.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")
        self.log.appendHtml(f'<span style="color:{tema.GRIS}">{hora}</span> '
                            f'<span style="color:{color}">{texto}</span>')
        self.log.moveCursor(QTextCursor.End)

    def _cargar_ajustes(self):
        self.ed_ip.setText(self.ajustes.value("ip", ""))
        self.cb_modo.setCurrentIndex(int(self.ajustes.value("modo", 0)))
        geo = self.ajustes.value("geometria")
        if geo is not None:
            self.restoreGeometry(geo)

    def closeEvent(self, e):
        self.ajustes.setValue("geometria", self.saveGeometry())
        self.com.cerrar()
        super().closeEvent(e)


def _compacto(d: dict) -> str:
    """JSON en una linea, acortado para el log."""
    import json
    s = json.dumps(d, ensure_ascii=False, separators=(",", ":"))
    return s if len(s) < 400 else s[:400] + "..."
