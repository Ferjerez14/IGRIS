# IGRIS: Plataforma de Monitoreo y Análisis agrobiológico

Sistema para invernadero que conecta sensores, una pantalla táctil y actuadores sobre la red
WiFi `IGRIS-CAMPO` (punto de acceso de una Raspberry Pi).

| Carpeta | Contenido |
|---|---|
| [`IGRIS/IGRIS_Control`](IGRIS/IGRIS_Control) | Pantalla táctil ESP32-S3 2.8" y nodos Arduino UNO R4 WiFi para **luces de fotoperiodo** y **bombas peristálticas** (microbioma). Ver su [README](IGRIS/IGRIS_Control/README.md) |
| [`IGRIS/BPeristalticas`](IGRIS/BPeristalticas) | **Bombas peristálticas paso a paso** (UNO R4 WiFi + CNC Shield V3 + 2x DRV8825): firmware con control por USB y WiFi, y app de escritorio IGRIS (PySide6) con joystick, consola y asistente de calibración. Ver su [README](IGRIS/BPeristalticas/README.md) |
| [`IGRIS/Sensores IGRIS`](IGRIS/Sensores%20IGRIS) | Sensores de ambiente (temperatura, HR, luz, CO2), sensor multiparámetro de suelo RS485 y calibración de humedad de suelo |

Los dispositivos se comunican con mensajes JSON por UDP (puerto 4210). Los sensores envían
sus lecturas al servidor de la Raspberry Pi (puerto 8080).
