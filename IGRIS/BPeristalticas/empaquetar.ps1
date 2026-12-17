# Empaqueta la app IGRIS como .exe de Windows (carpeta dist\IGRIS_Bombas\).
# Uso (desde la carpeta BPeristalticas):  powershell -ExecutionPolicy Bypass -File .\empaquetar.ps1
$ErrorActionPreference = "Stop"
Set-Location -Path $PSScriptRoot

# 1. Icono .ico a partir del logo (si existe)
$logo = "app\assets\igris_logo.png"
$ico  = "app\assets\igris.ico"
$argIcono = @()
if (Test-Path $logo) {
    python -c "import sys; from PySide6.QtGui import QImage; from PySide6.QtCore import Qt; im=QImage(sys.argv[1]); s=max(im.width(),im.height()); c=QImage(s,s,QImage.Format_ARGB32); c.fill(Qt.transparent); from PySide6.QtGui import QPainter; p=QPainter(c); p.drawImage((s-im.width())//2,(s-im.height())//2,im); p.end(); c.scaled(256,256,Qt.KeepAspectRatio,Qt.SmoothTransformation).save(sys.argv[2])" $logo $ico
    $argIcono = @("--icon", $ico)
}

# 2. PyInstaller
python -m PyInstaller --noconfirm --clean --windowed `
    --name "IGRIS_Bombas" `
    @argIcono `
    --add-data "app\assets;assets" `
    --paths "app" `
    "app\main.py"

Write-Host ""
Write-Host "Listo: dist\IGRIS_Bombas\IGRIS_Bombas.exe"
