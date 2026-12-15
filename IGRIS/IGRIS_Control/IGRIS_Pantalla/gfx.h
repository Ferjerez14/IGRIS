// =====================================================================
//  gfx.h - utilidades de dibujo sobre el lienzo (sprite 320x240 en PSRAM)
// =====================================================================
#pragma once
#include <TFT_eSPI.h>
#include "assets.h"

extern TFT_eSPI tft;
extern TFT_eSprite lienzo;

#define ANCHO 320
#define ALTO  240

constexpr uint16_t RGB(uint8_t r, uint8_t g, uint8_t b) {
  return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
}

// ---------- Paleta inspirada en la portada IGRIS ----------
const uint16_t C_BLANCO     = RGB(255, 255, 255);
const uint16_t C_HEADER     = RGB(10, 44, 44);
const uint16_t C_FONDO_IZQ  = RGB(20, 66, 46);     // verde bosque
const uint16_t C_FONDO_DER  = RGB(9, 50, 74);      // azul petróleo
const uint16_t C_TARJETA    = RGB(255, 255, 255);  // se mezcla con el fondo (vidrio)
const uint16_t C_BORDE      = RGB(70, 130, 120);
const uint16_t C_TEXTO      = RGB(240, 248, 244);
const uint16_t C_TEXTO_2    = RGB(160, 196, 188);
const uint16_t C_VERDE      = RGB(110, 190, 74);   // hoja del logo
const uint16_t C_TEAL       = RGB(28, 160, 140);
const uint16_t C_AZUL       = RGB(22, 110, 175);
const uint16_t C_AMARILLO   = RGB(255, 200, 50);
const uint16_t C_ROJO       = RGB(220, 70, 60);
const uint16_t C_GRIS       = RGB(90, 110, 110);
const uint16_t C_PISTA      = RGB(20, 40, 44);     // fondo de barras / dial
const uint16_t C_TEAL_OSC   = RGB(14, 90, 90);     // texto sobre blanco (splash)

// ---------- Fuentes ----------
static const uint8_t* fuenteActual = nullptr;
inline void usarFuente(const uint8_t* f) {
  if (f != fuenteActual) { lienzo.loadFont(f); fuenteActual = f; }
}

// Texto con fondo transparente (fg == bg activa el mezclado con el lienzo)
inline void texto(const char* s, int x, int y, uint16_t col, const uint8_t* f, uint8_t datum = TL_DATUM) {
  usarFuente(f);
  lienzo.setTextColor(col, col);
  lienzo.setTextDatum(datum);
  lienzo.drawString(s, x, y);
}
inline int anchoTexto(const char* s, const uint8_t* f) { usarFuente(f); return lienzo.textWidth(s); }

// ---------- Mezcla de colores ----------
inline uint16_t mezclar(uint16_t a, uint16_t b, uint8_t alfa) {  // alfa 255 = a
  return lienzo.alphaBlend(alfa, a, b);
}
inline uint16_t colorFondo(int x) {                                // degradado horizontal
  return mezclar(C_FONDO_DER, C_FONDO_IZQ, (uint8_t)(x * 255 / ANCHO));
}

// ---------- Íconos (máscara alfa de 8 bits coloreada) ----------
void icono(const uint8_t* m, int n, int x0, int y0, uint16_t col) {
  for (int y = 0; y < n; y++)
    for (int x = 0; x < n; x++) {
      uint8_t a = pgm_read_byte(m + y * n + x);
      if (!a) continue;
      int px = x0 + x, py = y0 + y;
      if (a > 250) lienzo.drawPixel(px, py, col);
      else lienzo.drawPixel(px, py, mezclar(col, lienzo.readPixel(px, py), a));
    }
}

// ---------- Imagen RGB565 + alfa (logo) ----------
void imagenAlfa(const uint16_t* rgb, const uint8_t* alf, int w, int h, int x0, int y0) {
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++) {
      uint8_t a = pgm_read_byte(alf + y * w + x);
      if (!a) continue;
      uint16_t c = pgm_read_word(rgb + y * w + x);
      int px = x0 + x, py = y0 + y;
      lienzo.drawPixel(px, py, a > 250 ? c : mezclar(c, lienzo.readPixel(px, py), a));
    }
}

// ---------- Fondos y tarjetas ----------
void fondoDegradado(int y0 = 0, int h = ALTO) {
  lienzo.fillRectHGradient(0, y0, ANCHO, h, C_FONDO_IZQ, C_FONDO_DER);
}

// Tarjeta "vidrio": blanco translúcido sobre el degradado, borde suave
void tarjeta(int x, int y, int w, int h, uint8_t opacidad = 28, bool presionada = false) {
  if (presionada) opacidad += 45;
  uint16_t c = mezclar(C_TARJETA, colorFondo(x + w / 2), opacidad);
  lienzo.fillSmoothRoundRect(x, y, w, h, 9, c);
  lienzo.drawSmoothRoundRect(x, y, 9, 8, w, h, mezclar(C_BORDE, c, 90));
}

// Botón redondeado sólido con texto centrado
void boton(int x, int y, int w, int h, const char* s, uint16_t fondo, uint16_t col,
           bool presionado = false, const uint8_t* f = f_negrita) {
  uint16_t c = presionado ? mezclar(C_BLANCO, fondo, 70) : fondo;
  lienzo.fillSmoothRoundRect(x, y, w, h, h / 2 < 8 ? h / 2 : 8, c);
  texto(s, x + w / 2, y + h / 2 + 1, col, f, MC_DATUM);
}

// Barra con degradado verde -> azul (como la marca)
void barraMarca(int x, int y, int w, int h, float frac, uint16_t pista = C_PISTA) {
  int r = h / 2;
  lienzo.fillSmoothRoundRect(x, y, w, h, r, pista);
  int lleno = constrain((int)(w * frac), 0, w);
  if (lleno >= h) {
    lienzo.fillSmoothRoundRect(x, y, lleno, h, r, C_VERDE);
    if (lleno > h) lienzo.fillRectHGradient(x + r, y, lleno - 2 * r, h, C_VERDE,
                                             mezclar(C_AZUL, C_VERDE, (uint8_t)(255 * lleno / w)));
    lienzo.fillSmoothCircle(x + lleno - r - 1, y + r, r, mezclar(C_AZUL, C_VERDE, (uint8_t)(255 * lleno / w)));
  }
}

// Interruptor ON/OFF
void interruptor(int x, int y, bool on, bool activo = true) {
  uint16_t pista = on ? (activo ? C_VERDE : C_GRIS) : C_PISTA;
  lienzo.fillSmoothRoundRect(x, y, 42, 22, 11, pista);
  lienzo.fillSmoothCircle(on ? x + 31 : x + 11, y + 11, 8, C_BLANCO);
}

// Punto de estado (en línea / fuera de línea)
void puntoEstado(int x, int y, bool ok) {
  lienzo.fillSmoothCircle(x, y, 4, ok ? C_VERDE : C_ROJO);
}

// Flecha pequeña "→" dibujada (la fuente no la trae)
void flecha(int x, int y, uint16_t col) {
  lienzo.drawWideLine(x, y, x + 10, y, 2, col);
  lienzo.drawWideLine(x + 6, y - 4, x + 10, y, 2, col);
  lienzo.drawWideLine(x + 6, y + 4, x + 10, y, 2, col);
}

// ---------- Zonas táctiles: cada página registra sus botones al dibujarse ----------
struct Zona { int16_t x, y, w, h; uint8_t id; };
#define MAX_ZONAS 32
Zona zonas[MAX_ZONAS];
uint8_t nZonas = 0;
uint8_t zonaPresionada = 0;      // id de la zona tocada (0 = ninguna)

inline void limpiarZonas() { nZonas = 0; }
inline void zona(int x, int y, int w, int h, uint8_t id) {
  if (nZonas < MAX_ZONAS) zonas[nZonas++] = { (int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h, id };
}
uint8_t zonaEn(int x, int y) {
  for (int i = nZonas - 1; i >= 0; i--) {   // margen de 4 px para dedos
    const Zona& z = zonas[i];
    if (x >= z.x - 4 && x < z.x + z.w + 4 && y >= z.y - 4 && y < z.y + z.h + 4) return z.id;
  }
  return 0;
}
inline bool pres(uint8_t id) { return zonaPresionada == id; }
