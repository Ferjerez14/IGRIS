"""Asistente de calibracion: N vueltas -> masa medida -> mL por vuelta -> /cal."""

from __future__ import annotations

from PySide6.QtCore import Qt, Signal
from PySide6.QtWidgets import (QComboBox, QDialog, QDoubleSpinBox, QFormLayout,
                               QHBoxLayout, QLabel, QProgressBar, QPushButton,
                               QSpinBox, QStackedWidget, QVBoxLayout, QWidget)

import config
from transport import cmd_cal, cmd_dose, cmd_stop


class AsistenteCalibracion(QDialog):
    """Paso 1: elegir bomba, vueltas y caudal.  Paso 2: dosis en curso.
    Paso 3: ingresar la masa medida y guardar."""

    comando = Signal(str)

    def __init__(self, parent, mlv_actual: list[float], caudal_max: list[float]):
        super().__init__(parent)
        self.setWindowTitle("Asistente de calibración")
        self.setMinimumWidth(460)
        self.mlv_actual = mlv_actual
        self.caudal_max = caudal_max
        self._esperando = False   # dosis enviada, aun no vemos modo "dosis"
        self._en_curso = False
        self._guardado = False

        lay = QVBoxLayout(self)
        self.pila = QStackedWidget()
        lay.addWidget(self.pila)

        # ---- Paso 1 ----
        p1 = QWidget()
        f1 = QFormLayout(p1)
        intro = QLabel(
            "1. Pon un recipiente sobre una balanza y tárala.\n"
            "2. Llena la manguera de la bomba con el liquido (purga).\n"
            "3. La bomba girará exactamente N vueltas; luego pesa lo dispensado.")
        intro.setWordWrap(True)
        f1.addRow(intro)
        self.cb_bomba = QComboBox()
        self.cb_bomba.addItems(["Bomba 1 (slot X)", "Bomba 2 (slot Y)"])
        self.sp_vueltas = QSpinBox()
        self.sp_vueltas.setRange(1, 200)
        self.sp_vueltas.setValue(config.CAL_VUELTAS)
        self.sp_vueltas.setSuffix(" vueltas")
        self.sp_caudal = QDoubleSpinBox()
        self.sp_caudal.setRange(0.1, max(caudal_max))
        self.sp_caudal.setValue(min(config.CAL_CAUDAL, max(caudal_max)))
        self.sp_caudal.setSuffix(" mL/min")
        self.lbl_est = QLabel()
        self.lbl_est.setObjectName("tenue")
        f1.addRow("Bomba", self.cb_bomba)
        f1.addRow("Vueltas", self.sp_vueltas)
        f1.addRow("Caudal", self.sp_caudal)
        f1.addRow("", self.lbl_est)
        self.btn_iniciar = QPushButton("Iniciar dosis de calibración")
        self.btn_iniciar.setObjectName("primario")
        f1.addRow(self.btn_iniciar)
        self.pila.addWidget(p1)

        # ---- Paso 2 ----
        p2 = QWidget()
        l2 = QVBoxLayout(p2)
        self.lbl_p2 = QLabel("Dosificando...")
        self.barra = QProgressBar()
        self.barra.setRange(0, 1000)
        self.btn_cancelar = QPushButton("Cancelar (detener bomba)")
        l2.addWidget(self.lbl_p2)
        l2.addWidget(self.barra)
        l2.addWidget(self.btn_cancelar)
        l2.addStretch()
        self.pila.addWidget(p2)

        # ---- Paso 3 ----
        p3 = QWidget()
        f3 = QFormLayout(p3)
        self.lbl_p3 = QLabel("Dosis completa. Pesa el líquido dispensado:")
        self.lbl_p3.setWordWrap(True)
        f3.addRow(self.lbl_p3)
        self.sp_masa = QDoubleSpinBox()
        self.sp_masa.setRange(0.001, 10000)
        self.sp_masa.setDecimals(3)
        self.sp_masa.setSuffix(" g")
        self.sp_dens = QDoubleSpinBox()
        self.sp_dens.setRange(0.5, 2.0)
        self.sp_dens.setDecimals(3)
        self.sp_dens.setValue(config.CAL_DENSIDAD)
        self.sp_dens.setSuffix(" g/mL")
        self.lbl_res = QLabel()
        self.lbl_res.setStyleSheet("font-size:12pt; font-weight:600;")
        f3.addRow("Masa medida", self.sp_masa)
        f3.addRow("Densidad", self.sp_dens)
        f3.addRow("Resultado", self.lbl_res)
        h = QHBoxLayout()
        self.btn_repetir = QPushButton("Repetir")
        self.btn_guardar = QPushButton("Guardar en la placa")
        self.btn_guardar.setObjectName("primario")
        h.addWidget(self.btn_repetir)
        h.addWidget(self.btn_guardar)
        f3.addRow(h)
        self.lbl_ok = QLabel()
        self.lbl_ok.setWordWrap(True)
        f3.addRow(self.lbl_ok)
        self.pila.addWidget(p3)

        self.cb_bomba.currentIndexChanged.connect(self._estimar)
        self.sp_vueltas.valueChanged.connect(self._estimar)
        self.sp_caudal.valueChanged.connect(self._estimar)
        self.sp_masa.valueChanged.connect(self._calcular)
        self.sp_dens.valueChanged.connect(self._calcular)
        self.btn_iniciar.clicked.connect(self._iniciar)
        self.btn_cancelar.clicked.connect(self._cancelar)
        self.btn_repetir.clicked.connect(lambda: self.pila.setCurrentIndex(0))
        self.btn_guardar.clicked.connect(self._guardar)
        self._estimar()

    # ------------------------------------------------------------------
    @property
    def idx(self) -> int:
        return self.cb_bomba.currentIndex()

    def _estimar(self):
        ml = self.sp_vueltas.value() * self.mlv_actual[self.idx]
        q = self.sp_caudal.value()
        self.lbl_est.setText(f"~{ml:.2f} mL con la calibración actual, ~{ml / q * 60:.0f} s")

    def _mlv(self) -> float:
        return self.sp_masa.value() / self.sp_dens.value() / self.sp_vueltas.value()

    def _calcular(self):
        self.lbl_res.setText(f"{self._mlv():.5f} mL/vuelta   (antes {self.mlv_actual[self.idx]:.5f})")

    def _iniciar(self):
        # mL = N * mlv_actual -> el firmware lo convierte a N*3200 pasos exactos
        ml = self.sp_vueltas.value() * self.mlv_actual[self.idx]
        self._esperando = True
        self._en_curso = False
        self.barra.setValue(0)
        self.lbl_p2.setText(f"Bomba {self.idx + 1}: girando {self.sp_vueltas.value()} vueltas...")
        self.pila.setCurrentIndex(1)
        self.comando.emit(cmd_dose(self.idx + 1, ml, self.sp_caudal.value()))

    def _cancelar(self):
        self.comando.emit(cmd_stop(self.idx + 1))
        self._esperando = self._en_curso = False
        self.pila.setCurrentIndex(0)

    def _guardar(self):
        mlv = self._mlv()
        if not 0.001 <= mlv <= 100:
            self.lbl_ok.setText("Valor fuera de rango (0.001 a 100 mL/vuelta).")
            return
        self.comando.emit(cmd_cal(self.idx + 1, mlv))
        self.lbl_ok.setText("Enviado. Esperando confirmación de la placa...")

    # ------------------------------------------------------------ entradas
    def actualizar_status(self, st: dict):
        """Recibe cada /status para seguir el progreso de la dosis."""
        if self.pila.currentIndex() != 1:
            return
        b = st["bombas"][self.idx]
        if b["modo"] == "dosis":
            self._esperando = False
            self._en_curso = True
            self.barra.setValue(int(b["progreso"] * 1000))
        elif self._en_curso and b["modo"] == "detenida":
            self._en_curso = False
            if b.get("fin_dosis") == "completa":
                self.barra.setValue(1000)
                self._calcular()
                self.lbl_ok.setText("")
                self.pila.setCurrentIndex(2)
            else:
                self.lbl_p2.setText("La dosis se detuvo antes de terminar. Vuelve a intentarlo.")
                self.pila.setCurrentIndex(0)

    def respuesta(self, cmd: str, r: dict):
        if cmd.startswith("/cal") and self.pila.currentIndex() == 2:
            if r.get("ok"):
                self.mlv_actual[self.idx] = r["mlv"]
                self._guardado = True
                self.lbl_ok.setText(
                    f"✔ Guardado en EEPROM: {r['mlv']:.5f} mL/vuelta "
                    f"(caudal max {r['caudal_max']:.1f} mL/min).")
            else:
                self.lbl_ok.setText(f"Error: {r.get('error')}")
        elif cmd.startswith("/dose") and self.pila.currentIndex() == 1 and not r.get("ok"):
            self.lbl_p2.setText(f"Error: {r.get('error')}")
            self.pila.setCurrentIndex(0)

    def closeEvent(self, e):
        if self._en_curso or self._esperando:
            self.comando.emit(cmd_stop(self.idx + 1))
        super().closeEvent(e)
