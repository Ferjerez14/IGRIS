"""Tema oscuro IGRIS (colores tomados del logo: verde -> turquesa -> azul)."""

FONDO = "#0d1216"
PANEL = "#141b21"
PANEL_2 = "#1a232a"
BORDE = "#26323c"
TEXTO = "#dde6eb"
TEXTO_2 = "#8a9aa6"
VERDE = "#6fbf4a"
TURQUESA = "#22a99c"
AZUL = "#2f80d0"
AMBAR = "#e0a030"
ROJO = "#e0453a"
GRIS = "#5d6b75"

MONO = "Cascadia Mono, Consolas, monospace"

ESTILO = f"""
QWidget {{
    background: {FONDO};
    color: {TEXTO};
    font-family: "Segoe UI";
    font-size: 10pt;
}}
QFrame#panel, QGroupBox {{
    background: {PANEL};
    border: 1px solid {BORDE};
    border-radius: 8px;
}}
QGroupBox {{
    margin-top: 14px;
    padding: 10px 8px 8px 8px;
    font-weight: 600;
}}
QGroupBox::title {{
    subcontrol-origin: margin;
    left: 10px;
    padding: 0 4px;
    color: {TEXTO_2};
    background: transparent;
}}
QLabel {{ background: transparent; }}
QLabel#titulo {{ font-size: 17pt; font-weight: 600; letter-spacing: 1px; }}
QLabel#subtitulo {{ color: {TEXTO_2}; font-size: 9pt; }}
QLabel#lectura {{ font-family: {MONO}; font-size: 22pt; font-weight: 600; }}
QLabel#unidad {{ color: {TEXTO_2}; font-size: 9pt; }}
QLabel#tenue {{ color: {TEXTO_2}; }}

QPushButton {{
    background: {PANEL_2};
    border: 1px solid {BORDE};
    border-radius: 6px;
    padding: 7px 14px;
}}
QPushButton:hover {{ border-color: {TURQUESA}; }}
QPushButton:pressed {{ background: {BORDE}; }}
QPushButton:disabled {{ color: {GRIS}; border-color: {PANEL_2}; }}
QPushButton#primario {{ background: {TURQUESA}; border-color: {TURQUESA}; color: #04110f; font-weight: 600; }}
QPushButton#primario:hover {{ background: #2bc0b2; }}
QPushButton#primario:disabled {{ background: {PANEL_2}; color: {GRIS}; border-color: {PANEL_2}; }}
QPushButton#emergencia {{
    background: {ROJO};
    border: 2px solid #ff7a70;
    color: white;
    font-size: 13pt;
    font-weight: 700;
    letter-spacing: 1px;
    border-radius: 10px;
    padding: 10px 22px;
}}
QPushButton#emergencia:hover {{ background: #f05248; }}
QPushButton#emergencia:pressed {{ background: #b8342b; }}

QLineEdit, QComboBox, QDoubleSpinBox, QSpinBox {{
    background: {FONDO};
    border: 1px solid {BORDE};
    border-radius: 5px;
    padding: 5px 7px;
    selection-background-color: {TURQUESA};
}}
QLineEdit:focus, QComboBox:focus, QDoubleSpinBox:focus, QSpinBox:focus {{ border-color: {TURQUESA}; }}
QComboBox QAbstractItemView {{ background: {PANEL}; border: 1px solid {BORDE}; }}

QProgressBar {{
    background: {FONDO};
    border: 1px solid {BORDE};
    border-radius: 5px;
    text-align: center;
    height: 20px;
    font-family: {MONO};
}}
QProgressBar::chunk {{ background: {AZUL}; border-radius: 4px; }}

QPlainTextEdit {{
    background: #090d10;
    border: 1px solid {BORDE};
    border-radius: 6px;
    font-family: {MONO};
    font-size: 9pt;
}}
QCheckBox {{ background: transparent; color: {TEXTO_2}; }}
QSplitter::handle {{ background: {FONDO}; }}
QToolTip {{ background: {PANEL_2}; color: {TEXTO}; border: 1px solid {BORDE}; }}
"""
