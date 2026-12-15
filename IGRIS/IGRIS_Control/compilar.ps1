# compilar.ps1 - compila (y opcionalmente sube) los sketches IGRIS con arduino-cli
#
#   .\compilar.ps1 pantalla            # solo compila
#   .\compilar.ps1 pantalla COM12      # compila y sube
#   .\compilar.ps1 luces COM5
#   .\compilar.ps1 bombas COM6
#
# Usa las librerías de .\libraries (TFT_eSPI ya configurada para la placa ES3C28P).
param(
  [Parameter(Mandatory = $true)][ValidateSet("pantalla", "luces", "bombas")][string]$que,
  [string]$puerto
)
$cli = "C:\Program Files\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe"
$aqui = $PSScriptRoot
$sketch = @{ pantalla = "IGRIS_Pantalla"; luces = "IGRIS_Luces_R4"; bombas = "IGRIS_Bombas_R4" }[$que]
$fqbn = @{
  pantalla = "esp32:esp32:esp32s3:CDCOnBoot=cdc,PSRAM=opi,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,USBMode=hwcdc"
  luces    = "arduino:renesas_uno:unor4wifi"
  bombas   = "arduino:renesas_uno:unor4wifi"
}[$que]
$build = Join-Path $env:TEMP "igris_$que"

& $cli compile -b $fqbn --libraries (Join-Path $aqui "libraries") --build-path $build (Join-Path $aqui $sketch)
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
if ($puerto) {
  & $cli upload -p $puerto -b $fqbn --build-path $build (Join-Path $aqui $sketch)
}
