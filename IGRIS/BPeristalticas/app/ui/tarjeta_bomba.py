"""Tarjeta de control de una bomba (continuo + dosis + estado)."""

from __future__ import annotations

from PySide6.QtCore import Qt, Signal
from PySide6.QtWidgets import (QDoubleSpinBox, QFrame, QGridLayout, QGroupBox,
                               QHBoxLayout, QLabel, QProgressBar, QPushButton,
                               QVBoxLayout)

import config
from transport import cmd_dose, cmd_run, cmd_stop
from ui import tema


class Indicador(QLabel):
    """Pastilla de color con el modo de la bomba."""

    COLORES = {
        "detenida": tema.GRIS,
        "continuo": tema.TURQUESA,
        "reversa": tema.AMBAR,
        "dosis": tema.AZUL,
        "sin conexión": "#3a454e",
    }

    def __init__(self):
        super().__init__()
        self.setAlignment(Qt.AlignCenter)
        self.setMinimumWidth(120)
        self.fijar("sin conexión")

    def fijar(self, modo: str):
        c = self.COLORES.get(modo, tema.GRIS)
        self.setText(f"●  {modo.upper()}")
        self.setStyleSheet(
            f"background:{c}22; color:{c}; border:1px solid {c}; border-radius:11px;"
            f"padding:3px 10px; font-weight:700; font-size:9pt; letter-spacing:1px;")


def _spin(minimo, maximo, valor, decimales, sufijo):
    s = QDoubleSpinBox()
    s.setRange(minimo, maximo)
    s.setDecimals(decimales)
    s.setValue(valor)
    s.setSuffix(sufijo)
    s.setKeyboardTracking(False)
    s.setAlignment(Qt.AlignRight)
    s.setMinimumWidth(130)
    return s


class TarjetaBomba(QFrame):
    comando = Signal(str)

    def __init__(self, id_bomba: int, slot: str):
        super().__init__()
        self.id = id_bomba
        self.setObjectName("panel")
        self.caudal_max = config.CAUDAL_MAX_MLMIN
        self.mlv = None

        lay = QVBoxLayout(self)
        lay.setContentsMargins(16, 14, 16, 16)
        lay.setSpacing(10)

        # --- Cabecera ---
        cab = QHBoxLayout()
        t = QLabel(f"Bomba {id_bomba}")
        t.setStyleSheet("font-size:14pt; font-weight:600;")
        s = QLabel(f"slot {slot}")
        s.setObjectName("tenue")
        self.indicador = Indicador()
        cab.addWidget(t)
        cab.addWidget(s)
        cab.addStretch()
        cab.addWidget(self.indicador)
        lay.addLayout(cab)

        # --- Lectura ---
        lect = QGridLayout()
        self.lbl_caudal = QLabel("--")
        self.lbl_caudal.setObjectName("lectura")
        u1 = QLabel("mL/min  caudal actual")
        u1.setObjectName("unidad")
        self.lbl_acum = QLabel("--")
        self.lbl_acum.setObjectName("lectura")
        self.lbl_acum.setStyleSheet("font-size:15pt;")
        u2 = QLabel("mL  bombeados")
        u2.setObjectName("unidad")
        lect.addWidget(self.lbl_caudal, 0, 0)
        lect.addWidget(self.lbl_acum, 0, 1, Qt.AlignRight | Qt.AlignBottom)
        lect.addWidget(u1, 1, 0)
        lect.addWidget(u2, 1, 1, Qt.AlignRight)
        lay.addLayout(lect)
        self.lbl_cal = QLabel("calibración: --")
        self.lbl_cal.setObjectName("tenue")
        lay.addWidget(self.lbl_cal)

        # --- Continuo ---
        gc = QGroupBox("Continuo")
        lc = QGridLayout(gc)
        self.sp_caudal = _spin(0.01, self.caudal_max, 5.0, 2, " mL/min")
        self.btn_adelante = QPushButton("▶  Adelante")
        self.btn_reversa = QPushButton("◀  Reversa")
        self.btn_detener = QPushButton("■  Detener")
        self.btn_adelante.setObjectName("primario")
        lc.addWidget(QLabel("Caudal"), 0, 0)
        lc.addWidget(self.sp_caudal, 0, 1, 1, 2)
        lc.addWidget(self.btn_adelante, 1, 0)
        lc.addWidget(self.btn_reversa, 1, 1)
        lc.addWidget(self.btn_detener, 1, 2)
        lay.addWidget(gc)

        # --- Dosis ---
        gd = QGroupBox("Dosis")
        ld = QGridLayout(gd)
        self.sp_vol = _spin(0.01, config.VOLUMEN_MAX_ML, 1.0, 2, " mL")
        self.sp_caudal_d = _spin(0.01, self.caudal_max, 5.0, 2, " mL/min")
        self.btn_dosis = QPushButton("Dosificar")
        self.btn_dosis.setObjectName("primario")
        self.barra = QProgressBar()
        self.barra.setRange(0, 1000)
        self.barra.setValue(0)
        self.barra.setFormat("--")
        self.lbl_rest = QLabel("")
        self.lbl_rest.setObjectName("tenue")
        ld.addWidget(QLabel("Volumen"), 0, 0)
        ld.addWidget(self.sp_vol, 0, 1)
        ld.addWidget(QLabel("Caudal"), 1, 0)
        ld.addWidget(self.sp_caudal_d, 1, 1)
        ld.addWidget(self.btn_dosis, 0, 2, 2, 1)
        ld.addWidget(self.barra, 2, 0, 1, 3)
        ld.addWidget(self.lbl_rest, 3, 0, 1, 3)
        ld.setColumnStretch(1, 1)
        self.btn_dosis.setMinimumHeight(64)
        lay.addWidget(gd)
        lay.addStretch()

        self.btn_adelante.clicked.connect(lambda: self._run(+1))
        self.btn_reversa.clicked.connect(lambda: self._run(-1))
        self.btn_detener.clicked.connect(lambda: self.comando.emit(cmd_stop(self.id)))
        self.btn_dosis.clicked.connect(self._dosis)

        self.set_conectado(False)

    # ------------------------------------------------------------ acciones
    def _run(self, signo: int):
        q = self.sp_caudal.value()
        if not 0 < q <= self.caudal_max:
            return
        self.comando.emit(cmd_run(self.id, signo * q))

    def _dosis(self):
        v, q = self.sp_vol.value(), self.sp_caudal_d.value()
        if v <= 0 or not 0 < q <= self.caudal_max:
            return
        self.comando.emit(cmd_dose(self.id, v, q))

    # ------------------------------------------------------- actualizacion
    def set_conectado(self, ok: bool):
        for w in (self.btn_adelante, self.btn_reversa, self.btn_detener, self.btn_dosis,
                  self.sp_caudal, self.sp_vol, self.sp_caudal_d):
            w.setEnabled(ok)
        if not ok:
            self.indicador.fijar("sin conexión")
            self.lbl_caudal.setText("--")
            self.lbl_acum.setText("--")

    def set_limites(self, caudal_max_fw: float, mlv: float):
        """Caudal maximo = el menor entre la constante de la app y el firmware."""
        self.caudal_max = min(config.CAUDAL_MAX_MLMIN, caudal_max_fw)
        self.mlv = mlv
        for s in (self.sp_caudal, self.sp_caudal_d):
            s.setMaximum(self.caudal_max)
            s.setToolTip(f"Máximo {self.caudal_max:.2f} mL/min")
        self.lbl_cal.setText(f"calibración: {mlv:.4f} mL/vuelta  ·  max {self.caudal_max:.1f} mL/min")

    def actualizar(self, b: dict):
        modo = b.get("modo", "detenida")
        caudal = float(b.get("caudal", 0))
        etiqueta = "reversa" if (modo == "continuo" and caudal < 0) else modo
        self.indicador.fijar(etiqueta)
        self.lbl_caudal.setText(f"{caudal:+.2f}" if modo != "detenida" else "0.00")
        self.lbl_acum.setText(f"{b.get('ml_hecho', 0):.2f}" if modo != "detenida" else "--")
        if modo == "dosis":
            tot = float(b.get("ml_total", 0))
            rest = float(b.get("ml_rest", 0))
            p = float(b.get("progreso", 0))
            self.barra.setValue(int(p * 1000))
            self.barra.setFormat(f"{tot - rest:.2f} / {tot:.2f} mL  ({p * 100:.0f}%)")
            seg = rest / abs(caudal) * 60 if caudal else 0
            self.lbl_rest.setText(f"restan {rest:.2f} mL  ·  ~{seg:.0f} s")
            self._en_dosis = True
        elif getattr(self, "_en_dosis", False):
            # Termino (o se detuvo) la dosis
            self._en_dosis = False
            if b.get("fin_dosis") == "completa":
                self.barra.setValue(1000)
                self.barra.setFormat("completada")
                self.lbl_rest.setText("dosis finalizada")
            else:
                self.lbl_rest.setText("dosis detenida antes de terminar")
