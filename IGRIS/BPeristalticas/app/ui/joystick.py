"""Joystick virtual: eje X = bomba 1, eje Y = bomba 2.

Arrastrar la perilla mueve las bombas en modo continuo con caudal
proporcional al desplazamiento. Al soltar vuelve al centro y se detienen.
"""

from __future__ import annotations

from PySide6.QtCore import QPointF, QRectF, Qt, QTimer, Signal
from PySide6.QtGui import QColor, QFont, QPainter, QPen
from PySide6.QtWidgets import (QDoubleSpinBox, QFrame, QHBoxLayout, QLabel,
                               QVBoxLayout, QWidget)

import config
from transport import cmd_run, cmd_stop
from ui import tema

ZONA_MUERTA = 0.08      # fraccion del recorrido que no mueve la bomba
PERIODO_MS = 120        # cada cuanto se envia un cambio de caudal como maximo


class PadJoystick(QWidget):
    """Pad cuadrado (ejes independientes). Emite x, y en [-1, 1]."""

    movido = Signal(float, float)
    soltado = Signal()

    def __init__(self):
        super().__init__()
        self.setMinimumSize(200, 200)
        self.x = self.y = 0.0
        self.activo = False
        self.setCursor(Qt.OpenHandCursor)

    def _area(self) -> QRectF:
        lado = min(self.width(), self.height()) - 20
        return QRectF((self.width() - lado) / 2, (self.height() - lado) / 2, lado, lado)

    def _valor(self, p: QPointF):
        a = self._area()
        x = (p.x() - a.center().x()) / (a.width() / 2)
        y = -(p.y() - a.center().y()) / (a.height() / 2)   # arriba = positivo
        self.x = max(-1.0, min(1.0, x))
        self.y = max(-1.0, min(1.0, y))
        self.update()
        self.movido.emit(self.x, self.y)

    def mousePressEvent(self, e):
        if self.isEnabled() and e.button() == Qt.LeftButton:
            self.activo = True
            self.setCursor(Qt.ClosedHandCursor)
            self._valor(e.position())

    def mouseMoveEvent(self, e):
        if self.activo:
            self._valor(e.position())

    def mouseReleaseEvent(self, e):
        if self.activo:
            self.soltar()

    def soltar(self):
        self.activo = False
        self.setCursor(Qt.OpenHandCursor)
        self.x = self.y = 0.0
        self.update()
        self.soltado.emit()

    def paintEvent(self, _):
        p = QPainter(self)
        p.setRenderHint(QPainter.Antialiasing)
        a = self._area()
        c = a.center()
        habil = self.isEnabled()
        p.setPen(QPen(QColor(tema.BORDE), 1.5))
        p.setBrush(QColor(tema.FONDO))
        p.drawRoundedRect(a, 14, 14)
        # Zona muerta y ejes
        zm = a.width() / 2 * ZONA_MUERTA
        p.setPen(Qt.NoPen)
        p.setBrush(QColor(tema.PANEL_2))
        p.drawRect(QRectF(c.x() - zm, a.top(), 2 * zm, a.height()))
        p.drawRect(QRectF(a.left(), c.y() - zm, a.width(), 2 * zm))
        p.setPen(QPen(QColor(tema.BORDE), 1, Qt.DashLine))
        p.drawLine(QPointF(a.left() + 8, c.y()), QPointF(a.right() - 8, c.y()))
        p.drawLine(QPointF(c.x(), a.top() + 8), QPointF(c.x(), a.bottom() - 8))
        # Etiquetas
        p.setPen(QColor(tema.TEXTO_2))
        p.setFont(QFont("Segoe UI", 8))
        m = 6
        p.drawText(QRectF(a.left() + m, c.y() + 4, 80, 16), Qt.AlignLeft, "B1 reversa")
        p.drawText(QRectF(a.right() - 80 - m, c.y() + 4, 80, 16), Qt.AlignRight, "B1 adelante")
        p.drawText(QRectF(c.x() + 6, a.top() + m, 90, 16), Qt.AlignLeft, "B2 adelante")
        p.drawText(QRectF(c.x() + 6, a.bottom() - 16 - m, 90, 16), Qt.AlignLeft, "B2 reversa")
        # Perilla
        r = a.width() / 2 - 20          # la perilla queda dentro del pad
        kx = c.x() + self.x * r
        ky = c.y() - self.y * r
        col = QColor(tema.TURQUESA if habil else tema.GRIS)
        if self.activo:
            p.setPen(QPen(QColor(col.red(), col.green(), col.blue(), 120), 2))
            p.drawLine(c, QPointF(kx, ky))
        p.setPen(QPen(col.lighter(130), 2))
        col.setAlpha(230 if self.activo else 160)
        p.setBrush(col)
        p.drawEllipse(QPointF(kx, ky), 18, 18)


class PanelJoystick(QFrame):
    comando = Signal(str)

    def __init__(self):
        super().__init__()
        self.setObjectName("panel")
        self.setMinimumWidth(250)
        self.setMaximumWidth(300)
        self.caudal_max = [config.CAUDAL_MAX_MLMIN] * 2
        self.objetivo = [0.0, 0.0]    # caudal deseado por el joystick
        self.enviado = [0.0, 0.0]     # ultimo caudal enviado

        v = QVBoxLayout(self)
        v.setContentsMargins(14, 12, 14, 14)
        t = QLabel("Joystick")
        t.setStyleSheet("font-size:14pt; font-weight:600;")
        v.addWidget(t)
        ayuda = QLabel("Arrastra la perilla: horizontal = bomba 1, vertical = bomba 2. "
                       "Al soltar se detienen.")
        ayuda.setObjectName("tenue")
        ayuda.setWordWrap(True)
        v.addWidget(ayuda)
        self.pad = PadJoystick()
        v.addWidget(self.pad, 1)
        h = QHBoxLayout()
        h.addWidget(QLabel("Caudal máx"))
        self.sp_vmax = QDoubleSpinBox()
        self.sp_vmax.setRange(0.1, config.CAUDAL_MAX_MLMIN)
        self.sp_vmax.setValue(10.0)
        self.sp_vmax.setSuffix(" mL/min")
        self.sp_vmax.setAlignment(Qt.AlignRight)
        self.sp_vmax.setToolTip("Caudal con la perilla en el borde")
        h.addWidget(self.sp_vmax, 1)
        v.addLayout(h)
        self.lbl = QLabel("B1  0.00   ·   B2  0.00   mL/min")
        self.lbl.setStyleSheet(f"font-family:{tema.MONO}; color:{tema.TEXTO_2};")
        self.lbl.setAlignment(Qt.AlignCenter)
        v.addWidget(self.lbl)

        self.pad.movido.connect(self._movido)
        self.pad.soltado.connect(self._soltado)
        # Envio limitado: como maximo un cambio cada PERIODO_MS
        self.timer = QTimer(self)
        self.timer.setInterval(PERIODO_MS)
        self.timer.timeout.connect(self._enviar_cambios)

    def set_limites(self, caudal_max: list[float]):
        self.caudal_max = [min(config.CAUDAL_MAX_MLMIN, c) for c in caudal_max]
        self.sp_vmax.setMaximum(min(self.caudal_max))

    def setEnabled(self, ok: bool):
        if not ok and self.pad.activo:
            self.pad.soltar()
        super().setEnabled(ok)

    @staticmethod
    def _curva(u: float) -> float:
        """Zona muerta + respuesta progresiva (mas fino cerca del centro)."""
        if abs(u) < ZONA_MUERTA:
            return 0.0
        s = (abs(u) - ZONA_MUERTA) / (1 - ZONA_MUERTA)
        return (s * s) * (1 if u > 0 else -1)

    def _movido(self, x: float, y: float):
        vmax = self.sp_vmax.value()
        self.objetivo = [round(self._curva(x) * vmax, 2), round(self._curva(y) * vmax, 2)]
        self.lbl.setText(f"B1 {self.objetivo[0]:+6.2f}   ·   B2 {self.objetivo[1]:+6.2f}   mL/min")
        if not self.timer.isActive():
            self._enviar_cambios()
            self.timer.start()

    def _enviar_cambios(self):
        umbral = max(0.02 * self.sp_vmax.value(), 0.01)
        for i in range(2):
            q, ant = self.objetivo[i], self.enviado[i]
            if q == ant:
                continue
            if q == 0:
                self.comando.emit(cmd_stop(i + 1))
            elif abs(q - ant) >= umbral or (q > 0) != (ant > 0) or ant == 0:
                self.comando.emit(cmd_run(i + 1, q))
            else:
                continue
            self.enviado[i] = q

    def _soltado(self):
        self.timer.stop()
        self.objetivo = [0.0, 0.0]
        self.lbl.setText("B1  0.00   ·   B2  0.00   mL/min")
        for i in range(2):
            if self.enviado[i] != 0:
                self.comando.emit(cmd_stop(i + 1))
            self.enviado[i] = 0.0
