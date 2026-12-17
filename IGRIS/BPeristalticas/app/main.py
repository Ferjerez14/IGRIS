"""IGRIS - Control de bombas peristalticas (punto de entrada).

Ejecutar:  python app/main.py
"""

from __future__ import annotations

import sys
from pathlib import Path

# Permite importar los modulos de app/ tanto en desarrollo como empaquetado
BASE = Path(getattr(sys, "_MEIPASS", Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parent))

from PySide6.QtGui import QIcon  # noqa: E402
from PySide6.QtWidgets import QApplication  # noqa: E402

from ui import tema  # noqa: E402
from ui.ventana import Ventana  # noqa: E402

DIR_ASSETS = BASE / "assets"


def main() -> int:
    if sys.platform == "win32":
        # Para que Windows muestre el icono propio en la barra de tareas
        import ctypes
        ctypes.windll.shell32.SetCurrentProcessExplicitAppUserModelID("IGRIS.BPeristalticas")
    app = QApplication(sys.argv)
    app.setApplicationName("IGRIS Bombas")
    app.setOrganizationName("IGRIS")
    app.setStyle("Fusion")
    app.setStyleSheet(tema.ESTILO)
    logo = DIR_ASSETS / "igris_logo.png"
    if logo.exists():
        app.setWindowIcon(QIcon(str(logo)))
    v = Ventana(DIR_ASSETS)
    v.show()
    return app.exec()


if __name__ == "__main__":
    sys.exit(main())
