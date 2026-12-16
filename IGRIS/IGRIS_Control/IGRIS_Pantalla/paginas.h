// =====================================================================
//  paginas.h - pantallas de la interfaz IGRIS (320x240 horizontal)
// =====================================================================
#pragma once
#include "gfx.h"
#include "red.h"

enum Pagina : uint8_t { P_INICIO, P_LUCES, P_MICRO, P_SENSORES, P_SISTEMA };
Pagina pagina = P_INICIO;

// Identificadores de zonas táctiles
enum : uint8_t {
  Z_NADA = 0,
  Z_TAR_LUCES, Z_TAR_MICRO, Z_TAR_SENS, Z_TAR_SIS,
  Z_ATRAS = 10,
  Z_MODO0 = 20, Z_MODO1, Z_MODO2, Z_ON_MENOS, Z_ON_MAS, Z_OFF_MENOS, Z_OFF_MAS,
  Z_SW0 = 30, Z_MEN0 = 34, Z_MAS0 = 38, Z_SLD0 = 42, Z_PARAR = 47,
  Z_BRILLO = 50, Z_H_MENOS, Z_H_MAS, Z_M_MENOS, Z_M_MAS,
};

uint8_t brilloUsuario = BRILLO_DEFECTO;
void aplicarBrillo(uint8_t v);     // definido en el .ino
void guardarBrillo();

// ---------------------------------------------------------------- piezas comunes
void cabecera(const char* titulo, const Nodo* nodo = nullptr) {
  lienzo.fillRect(0, 0, ANCHO, 28, C_HEADER);
  lienzo.fillRectHGradient(0, 28, ANCHO, 2, C_VERDE, C_AZUL);
  if (titulo) {
    icono(ic_atras18, 18, 6, 5, pres(Z_ATRAS) ? C_VERDE : C_TEXTO);
    texto(titulo, 30, 5, C_TEXTO, f_titulo);
    zona(0, 0, 160, 36, Z_ATRAS);   // algo más alta que la cabecera: fácil de tocar
    if (nodo) {
      int x = 38 + anchoTexto(titulo, f_titulo);
      bool ok = enLinea(*nodo);
      puntoEstado(x, 15, ok);
      texto(ok ? "en línea" : "sin conexión", x + 8, 9, ok ? C_TEXTO_2 : C_ROJO, f_peq);
    }
  } else {
    imagenAlfa(logo_mini_rgb, logo_mini_a, LOGO_MINI_W, LOGO_MINI_H, 8, 1);
    texto("Monitoreo agrobiológico", 16 + LOGO_MINI_W, 9, C_TEXTO_2, f_peq);
  }
  char h[8];
  textoHora(h, sizeof(h), minutosAhora());
  texto(h, 312, 6, C_TEXTO, f_negrita, TR_DATUM);
  icono(ic_wifi16, 16, 312 - anchoTexto(h, f_negrita) - 24, 6, wifiOk() ? C_TEXTO : C_ROJO);
}

void botonMasMenos(int x, int y, int w, int h, bool mas, uint8_t id) {
  uint16_t f = mezclar(C_BLANCO, colorFondo(x), pres(id) ? 90 : 38);
  lienzo.fillSmoothRoundRect(x, y, w, h, 7, f);
  int cx = x + w / 2, cy = y + h / 2;
  lienzo.drawWideLine(cx - 6, cy, cx + 6, cy, 2.5, C_TEXTO);
  if (mas) lienzo.drawWideLine(cx, cy - 6, cx, cy + 6, 2.5, C_TEXTO);
  zona(x, y, w, h, id);
}

const char* nombreModo(uint8_t m) {
  return m == MODO_ON ? "Encendido fijo" : (m == MODO_OFF ? "Apagado fijo" : "Modo automático");
}

int horasLuz(const ConfigLuz& c) {     // en minutos
  if (c.modo == MODO_ON) return 1440;
  if (c.modo == MODO_OFF) return 0;
  return (c.off - c.on + 1440) % 1440;
}

void textoDuracion(char* b, size_t n, int min) {
  if (min % 60) snprintf(b, n, "%d:%02d h", min / 60, min % 60);
  else snprintf(b, n, "%d h", min / 60);
}

void dibujarAviso() {
  if (millis() > avisoHasta) return;
  int w = anchoTexto(aviso, f_texto) + 32;
  int x = (ANCHO - w) / 2;
  lienzo.fillSmoothRoundRect(x, 200, w, 30, 10, C_HEADER);
  lienzo.drawSmoothRoundRect(x, 200, 10, 9, w, 30, C_AMARILLO);
  texto(aviso, ANCHO / 2, 216, C_TEXTO, f_texto, MC_DATUM);
}

// ================================================================= CARGA
void ola() {   // curva verde/azul inferior, como la portada
  for (int x = 0; x < ANCHO; x++) {
    float t = x / (float)(ANCHO - 1);
    float yv = 213 + 19 * t * t;
    int yi = (int)yv;
    float fr = yv - yi;
    int grosor = 7 - (int)(4 * t);
    lienzo.drawPixel(x, yi, mezclar(C_VERDE, C_BLANCO, (uint8_t)(255 * (1 - fr))));
    lienzo.drawFastVLine(x, yi + 1, grosor, C_VERDE);
    lienzo.drawFastVLine(x, yi + 1 + grosor, 3, mezclar(C_AZUL, C_TEAL, (uint8_t)(255 * t)));
    lienzo.drawFastVLine(x, yi + 4 + grosor, ALTO, mezclar(C_HEADER, RGB(14, 70, 70), (uint8_t)(255 * t)));
  }
}

void dibujarCarga(float prog, const char* estado) {
  lienzo.fillSprite(C_BLANCO);
  lienzo.fillRectHGradient(150, 0, 170, 210, C_BLANCO, RGB(236, 245, 241));
  ola();
  imagenAlfa(logo_grande_rgb, logo_grande_a, LOGO_GRANDE_W, LOGO_GRANDE_H, 14, 12);
  lienzo.fillRectVGradient(146, 30, 2, 80, C_VERDE, C_AZUL);
  texto("Plataforma de", 156, 36, C_TEAL_OSC, f_titulo);
  texto("Monitoreo y Análisis", 156, 58, C_TEAL_OSC, f_titulo);
  texto("agrobiológico", 156, 80, C_TEAL_OSC, f_titulo);

  static const uint8_t* ic[4] = { ic_planta30, ic_bacteria30, ic_suelo30, ic_ambiente30 };
  static const char* nom[4] = { "Planta", "Microbioma", "Suelo", "Ambiente" };
  for (int i = 0; i < 4; i++) {
    int cx = 40 + i * 80;
    icono(ic[i], 30, cx - 15, 134, RGB(28, 110, 66));
    texto(nom[i], cx, 168, RGB(36, 60, 54), f_peq, TC_DATUM);
    if (i) lienzo.drawFastVLine(cx - 40, 136, 42, RGB(208, 224, 218));
  }
  char pct[8];
  snprintf(pct, sizeof(pct), "%d %%", (int)(prog * 100));
  texto(estado, 16, 186, RGB(90, 115, 110), f_peq);
  texto(pct, 304, 186, RGB(90, 115, 110), f_peq, TR_DATUM);
  barraMarca(16, 202, 288, 6, prog, RGB(222, 233, 229));
}

// ================================================================= INICIO
void dibujarInicio() {
  fondoDegradado();
  cabecera(nullptr);
  const int X1 = 8, X2 = 164, Y1 = 37, Y2 = 140, W = 148, H = 95;
  char a[16], b[16], s[40];

  // --- Fotoperiodo
  bool onl = enLinea(luces.n);
  const ConfigLuz& c = cfgLuces();
  tarjeta(X1, Y1, W, H, 28, pres(Z_TAR_LUCES));
  zona(X1, Y1, W, H, Z_TAR_LUCES);
  if (onl && luces.luz) icono(ic_sol32, 32, X1 + 10, Y1 + 10, C_AMARILLO);
  else icono(ic_luna32, 32, X1 + 10, Y1 + 10, C_TEXTO_2);
  texto("Fotoperiodo", X1 + 50, Y1 + 10, C_TEXTO, f_negrita);
  texto(luces.n.visto ? nombreModo(c.modo) : "Luces", X1 + 50, Y1 + 30, C_TEXTO_2, f_peq);
  lienzo.fillSmoothCircle(X1 + 16, Y1 + 62, 4, !onl ? C_ROJO : (luces.luz ? C_AMARILLO : C_GRIS));
  texto(!onl ? "Sin conexión" : (luces.luz ? "Luz encendida" : "Luz apagada"), X1 + 26, Y1 + 54, C_TEXTO, f_texto);
  if (luces.n.visto) {
    textoHora(a, sizeof(a), c.on);
    textoHora(b, sizeof(b), c.off);
    int w = anchoTexto(a, f_peq);
    texto(a, X1 + 12, Y1 + 74, C_TEXTO_2, f_peq);
    flecha(X1 + 16 + w, Y1 + 81, C_TEXTO_2);
    textoDuracion(s, sizeof(s), horasLuz(c));
    snprintf(b + strlen(b), sizeof(b) - strlen(b), " · %s", s);
    texto(b, X1 + 32 + w, Y1 + 74, C_TEXTO_2, f_peq);
  }

  // --- Microbioma
  onl = enLinea(bombas.n);
  const ConfigBombas& cb = cfgBombas();
  tarjeta(X2, Y1, W, H, 28, pres(Z_TAR_MICRO));
  zona(X2, Y1, W, H, Z_TAR_MICRO);
  icono(ic_bacteria32, 32, X2 + 10, Y1 + 10, C_VERDE);
  texto("Microbioma", X2 + 50, Y1 + 10, C_TEXTO, f_negrita);
  int activas = 0;
  for (int i = 0; i < NUM_BOMBAS; i++) activas += cb.on[i];
  if (onl) snprintf(s, sizeof(s), "%d de %d activas", activas, NUM_BOMBAS);
  texto(onl ? s : "Sin conexión", X2 + 50, Y1 + 30, onl ? C_TEXTO_2 : C_ROJO, f_peq);
  for (int i = 0; i < NUM_BOMBAS && i < 3; i++) {
    int y = Y1 + 50 + i * 14;
    snprintf(s, sizeof(s), "B%d", i + 1);
    texto(s, X2 + 12, y, C_TEXTO_2, f_peq);
    if (cb.on[i]) barraMarca(X2 + 32, y + 4, 80, 7, cb.p[i] / 100.0f);
    else barraMarca(X2 + 32, y + 4, 80, 7, 0);
    snprintf(s, sizeof(s), cb.on[i] ? "%d%%" : "off", cb.p[i]);
    texto(s, X2 + 138, y, cb.on[i] ? C_TEXTO : C_TEXTO_2, f_peq, TR_DATUM);
  }

  // --- Sensores
  tarjeta(X1, Y2, W, H, 28, pres(Z_TAR_SENS));
  zona(X1, Y2, W, H, Z_TAR_SENS);
  icono(ic_ambiente32, 32, X1 + 10, Y2 + 10, C_TEXTO);
  texto("Sensores", X1 + 50, Y2 + 10, C_TEXTO, f_negrita);
  texto("Ambiente y suelo", X1 + 50, Y2 + 30, C_TEXTO_2, f_peq);
  if (sens.amb || sens.suelo) {
    if (sens.amb) {
      icono(ic_termo20, 20, X1 + 8, Y2 + 50, C_TEXTO_2);
      snprintf(s, sizeof(s), isnan(sens.temp) ? "--" : "%.1f°", sens.temp);
      texto(s, X1 + 28, Y2 + 53, C_TEXTO, f_texto);
      icono(ic_gota20, 20, X1 + 76, Y2 + 50, C_TEXTO_2);
      snprintf(s, sizeof(s), isnan(sens.hr) ? "--" : "%.0f%%", sens.hr);
      texto(s, X1 + 96, Y2 + 53, C_TEXTO, f_texto);
    }
    if (sens.suelo) {
      if (!isnan(sens.ph) || !isnan(sens.ce))
        snprintf(s, sizeof(s), "pH %.1f  ·  CE %.1f", sens.ph, sens.ce);
      else if (!isnan(sens.hum))
        snprintf(s, sizeof(s), "Humedad suelo %.0f%%", sens.hum);
      else
        s[0] = 0;
      texto(s, X1 + 12, Y2 + 75, C_TEXTO_2, f_peq);
    }
  } else {
    texto("Sin datos aún", X1 + 12, Y2 + 60, C_TEXTO_2, f_texto);
  }

  // --- Sistema
  tarjeta(X2, Y2, W, H, 28, pres(Z_TAR_SIS));
  zona(X2, Y2, W, H, Z_TAR_SIS);
  icono(ic_engranaje32, 32, X2 + 10, Y2 + 10, C_TEXTO_2);
  texto("Sistema", X2 + 50, Y2 + 10, C_TEXTO, f_negrita);
  texto(wifiOk() ? WIFI_SSID : "Sin red WiFi", X2 + 50, Y2 + 30, wifiOk() ? C_TEXTO_2 : C_ROJO, f_peq);
  const char* nn[2] = { "Luces", "Bombas" };
  const Nodo* nd[2] = { &luces.n, &bombas.n };
  for (int i = 0; i < 2; i++) {
    int y = Y2 + 54 + i * 18;
    puntoEstado(X2 + 16, y + 7, enLinea(*nd[i]));
    texto(nn[i], X2 + 26, y, C_TEXTO, f_peq);
    texto(enLinea(*nd[i]) ? "en línea" : "sin señal", X2 + 138, y, C_TEXTO_2, f_peq, TR_DATUM);
  }
}

// ================================================================= FOTOPERIODO
const int DCX = 80, DCY = 132, DR = 64, DRI = 52;

int anguloDial(int minutos) { return (180 + minutos * 360L / 1440) % 360; }   // 0 h arriba
void puntoDial(int ang, float r, float& x, float& y) {
  float a = ang * DEG_TO_RAD;
  x = DCX - r * sinf(a);
  y = DCY + r * cosf(a);
}

void dibujarLuces() {
  fondoDegradado();
  cabecera("Fotoperiodo", &luces.n);
  const ConfigLuz& c = cfgLuces();
  bool onl = enLinea(luces.n);
  uint16_t bg = colorFondo(DCX);
  char s[24];

  // --- dial de 24 h
  lienzo.drawArc(DCX, DCY, DR, DRI, 0, 360, C_PISTA, bg);
  uint16_t cLuz = onl ? C_AMARILLO : mezclar(C_AMARILLO, C_GRIS, 110);
  if (c.modo == MODO_ON) lienzo.drawArc(DCX, DCY, DR, DRI, 0, 360, cLuz, bg);
  else if (c.modo == MODO_AUTO && c.on != c.off)
    lienzo.drawSmoothArc(DCX, DCY, DR, DRI, anguloDial(c.on), anguloDial(c.off), cLuz, bg, false);
  for (int h = 0; h < 24; h++) {
    float x, y;
    puntoDial(h * 15 + 180, 46, x, y);
    lienzo.fillSmoothCircle(x, y, h % 6 ? 1 : 2, h % 6 ? C_GRIS : C_TEXTO_2);
  }
  const char* et[4] = { "0", "6", "12", "18" };
  for (int i = 0; i < 4; i++) {
    float x, y;
    puntoDial(i * 90 + 180, 36, x, y);
    texto(et[i], x, y + 1, C_TEXTO_2, f_peq, MC_DATUM);
  }
  int ahora = minutosAhora();
  if (ahora >= 0) {
    float x, y;
    puntoDial(anguloDial(ahora), (DR + DRI) / 2.0f, x, y);
    lienzo.fillSmoothCircle(x, y, 8, C_BLANCO);
    lienzo.fillSmoothCircle(x, y, 4, (onl && luces.luz) ? C_AMARILLO : C_PISTA);
  }
  textoDuracion(s, sizeof(s), horasLuz(c));
  texto(s, DCX, DCY - 5, C_TEXTO, f_grande, MC_DATUM);
  texto("de luz", DCX, DCY + 17, C_TEXTO_2, f_peq, MC_DATUM);
  char h[8];
  textoHora(h, sizeof(h), ahora);
  snprintf(s, sizeof(s), "Ahora %s", h);
  texto(s, DCX, DCY + DR + 16, C_TEXTO_2, f_peq, MC_DATUM);

  // --- selector de modo
  const int SX = 162, SY = 38;
  lienzo.fillSmoothRoundRect(SX, SY, 150, 28, 9, C_PISTA);
  const char* mn[3] = { "AUTO", "ON", "OFF" };
  const uint16_t mf[3] = { C_TEAL, C_AMARILLO, C_GRIS };
  for (int i = 0; i < 3; i++) {
    int x = SX + i * 50;
    bool sel = c.modo == i;
    if (sel || pres(Z_MODO0 + i))
      lienzo.fillSmoothRoundRect(x + 2, SY + 2, 46, 24, 8, sel ? mf[i] : mezclar(C_BLANCO, C_PISTA, 40));
    texto(mn[i], x + 25, SY + 15, sel && i == MODO_ON ? C_HEADER : C_TEXTO, f_negrita, MC_DATUM);
    zona(x, SY, 50, 28, Z_MODO0 + i);
  }

  // --- horas de encendido y apagado
  uint16_t cHora = c.modo == MODO_AUTO ? C_TEXTO : C_GRIS;
  const char* lab[2] = { "Encender", "Apagar" };
  for (int i = 0; i < 2; i++) {
    int y = 74 + i * 48;
    texto(lab[i], SX, y, C_TEXTO_2, f_peq);
    textoHora(s, sizeof(s), i ? c.off : c.on);
    texto(s, SX, y + 14, cHora, f_grande);
    botonMasMenos(238, y + 8, 34, 30, false, i ? Z_OFF_MENOS : Z_ON_MENOS);
    botonMasMenos(278, y + 8, 34, 30, true, i ? Z_OFF_MAS : Z_ON_MAS);
  }

  // --- estado
  tarjeta(SX, 172, 150, 62, 24);
  lienzo.fillSmoothCircle(SX + 12, 184, 4, !onl ? C_ROJO : (luces.luz ? C_AMARILLO : C_GRIS));
  texto(!onl ? "Sin conexión" : (luces.luz ? "Luz encendida" : "Luz apagada"), SX + 22, 176, C_TEXTO, f_negrita);
  const char* l2;
  uint16_t c2 = C_TEXTO_2;
  if (lucesPend.activo) { l2 = "Enviando cambios..."; c2 = C_AMARILLO; }
  else if (!onl) l2 = "Revisa el Arduino de luces";
  else if (!luces.horaOk) { l2 = "El nodo aún no tiene hora"; c2 = C_AMARILLO; }
  else l2 = "Nodo sincronizado";
  texto(l2, SX + 10, 198, c2, f_peq);
  if (onl) {
    snprintf(s, sizeof(s), "IP %s", luces.n.ip.toString().c_str());
    texto(s, SX + 10, 214, C_TEXTO_2, f_peq);
  }
}

void pulsarLuces(uint8_t id) {
  ConfigLuz c = cfgLuces();
  if (id >= Z_MODO0 && id <= Z_MODO2) c.modo = id - Z_MODO0;
  uint16_t* campo = (id == Z_ON_MENOS || id == Z_ON_MAS) ? &c.on : &c.off;
  if (id >= Z_ON_MENOS && id <= Z_OFF_MAS) {
    int d = (id == Z_ON_MAS || id == Z_OFF_MAS) ? PASO_MINUTOS : -PASO_MINUTOS;
    *campo = (*campo + d + 1440) % 1440;
    if (c.on == c.off) *campo = (*campo + d + 1440) % 1440;   // nunca iguales
    *campo -= *campo % PASO_MINUTOS;
  }
  editarLuces(c);
}

// ================================================================= MICROBIOMA
const int SLD_X = 54, SLD_W = 212;

void dibujarMicro() {
  fondoDegradado();
  cabecera("Microbioma", &bombas.n);
  const ConfigBombas& c = cfgBombas();
  char s[32];
  bool alguna = false;
  for (int i = 0; i < NUM_BOMBAS && i < 3; i++) {
    int y0 = 34 + i * 58;
    bool on = c.on[i];
    alguna |= on;
    tarjeta(6, y0, 308, 54, on ? 34 : 22);
    interruptor(14, y0 + 5, on);
    zona(8, y0, 56, 28, Z_SW0 + i);
    texto(NOMBRE_BOMBA[i], 64, y0 + 6, C_TEXTO, f_negrita);
    if (bombas.q[i] > 0) {
      if (on) snprintf(s, sizeof(s), "%.1f mL/min", bombas.q[i] * c.p[i] / 100.0f);
      else strlcpy(s, "detenida", sizeof(s));
      texto(s, 72 + anchoTexto(NOMBRE_BOMBA[i], f_negrita), y0 + 9, C_TEXTO_2, f_peq);
    } else if (!on) {
      texto("detenida", 72 + anchoTexto(NOMBRE_BOMBA[i], f_negrita), y0 + 9, C_TEXTO_2, f_peq);
    }
    snprintf(s, sizeof(s), "%d %%", c.p[i]);
    texto(s, 306, y0 + 4, on ? C_TEXTO : C_TEXTO_2, f_titulo, TR_DATUM);

    botonMasMenos(12, y0 + 29, 34, 21, false, Z_MEN0 + i);
    botonMasMenos(274, y0 + 29, 34, 21, true, Z_MAS0 + i);
    int ty = y0 + 36;
    if (on) barraMarca(SLD_X, ty, SLD_W, 8, c.p[i] / 100.0f);
    else {
      lienzo.fillSmoothRoundRect(SLD_X, ty, SLD_W, 8, 4, C_PISTA);
      lienzo.fillSmoothRoundRect(SLD_X, ty, max(8, SLD_W * c.p[i] / 100), 8, 4, C_GRIS);
    }
    int kx = SLD_X + SLD_W * c.p[i] / 100;
    lienzo.fillSmoothCircle(kx, ty + 4, pres(Z_SLD0 + i) ? 11 : 9, C_BLANCO);
    lienzo.fillSmoothCircle(kx, ty + 4, 4, on ? C_TEAL : C_GRIS);
    zona(SLD_X - 6, y0 + 28, SLD_W + 12, 26, Z_SLD0 + i);
  }
  boton(6, 210, 308, 26, "DETENER TODO", alguna ? C_ROJO : mezclar(C_ROJO, C_GRIS, 70), C_BLANCO, pres(Z_PARAR));
  zona(6, 210, 308, 26, Z_PARAR);
}

void pulsarMicro(uint8_t id) {
  ConfigBombas c = cfgBombas();
  if (id >= Z_SW0 && id < Z_SW0 + NUM_BOMBAS) c.on[id - Z_SW0] = !c.on[id - Z_SW0];
  else if (id >= Z_MEN0 && id < Z_MEN0 + NUM_BOMBAS) { int i = id - Z_MEN0; if (c.p[i] > 0) c.p[i]--; }
  else if (id >= Z_MAS0 && id < Z_MAS0 + NUM_BOMBAS) { int i = id - Z_MAS0; if (c.p[i] < 100) c.p[i]++; }
  else if (id == Z_PARAR) { for (int i = 0; i < NUM_BOMBAS; i++) c.on[i] = false; mostrarAviso("Bombas detenidas"); }
  else return;
  editarBombas(c);
}

void arrastrarMicro(uint8_t id, int x) {
  if (id < Z_SLD0 || id >= Z_SLD0 + NUM_BOMBAS) return;
  int i = id - Z_SLD0;
  int p = constrain((int)lroundf((x - SLD_X) * 100.0f / SLD_W), 0, 100);
  ConfigBombas c = cfgBombas();
  if (c.p[i] == p) return;
  c.p[i] = p;
  editarBombas(c);
}

// ================================================================= SENSORES
void filaSensor(int x, int y, const uint8_t* ic, const char* nombre, float v, const char* fmt) {
  char s[24];
  if (ic) icono(ic, 20, x + 8, y + 7, C_TEXTO_2);
  texto(nombre, x + 36, y, C_TEXTO_2, f_peq);
  if (isnan(v)) strlcpy(s, "--", sizeof(s));
  else snprintf(s, sizeof(s), fmt, v);
  texto(s, x + 36, y + 14, C_TEXTO, f_titulo);
}

void piePanel(int x, bool hay, uint32_t t) {
  char s[32];
  if (!hay) strlcpy(s, "Esperando datos", sizeof(s));
  else snprintf(s, sizeof(s), "Actualizado hace %lu s", (unsigned long)((millis() - t) / 1000));
  texto(s, x + 10, 216, C_GRIS, f_peq);
}

void dibujarSensores() {
  fondoDegradado();
  cabecera("Sensores");
  tarjeta(6, 34, 151, 200);
  tarjeta(163, 34, 151, 200);
  texto("Ambiente", 16, 41, C_TEXTO, f_negrita);
  texto("Suelo", 173, 41, C_TEXTO, f_negrita);
  filaSensor(6, 64, ic_termo20, "Temperatura", sens.temp, "%.1f °C");
  filaSensor(6, 100, ic_gota20, "Humedad relativa", sens.hr, "%.0f %%");
  filaSensor(6, 136, ic_sol20, "Luz", sens.lux, "%.0f lux");
  filaSensor(6, 172, nullptr, "CO2", sens.co2, "%.0f ppm");
  filaSensor(163, 64, ic_suelo20, "pH", sens.ph, "%.1f");
  filaSensor(163, 100, nullptr, "Conductividad", sens.ce, "%.2f dS/m");
  filaSensor(163, 136, ic_gota20, "Humedad promedio", sens.hum, "%.0f %%");
  filaSensor(163, 172, ic_termo20, "Temperatura", sens.tsuelo, "%.1f °C");
  piePanel(6, sens.amb, sens.tAmb);
  piePanel(163, sens.suelo, sens.tSuelo);
}

// ================================================================= SISTEMA
void lineaNodo(int y, const char* nombre, const Nodo& n) {
  char s[48];
  puntoEstado(22, y + 7, enLinea(n));
  texto(nombre, 32, y, C_TEXTO, f_peq);
  if (enLinea(n)) snprintf(s, sizeof(s), "%s  ·  %d dBm  ·  hace %lus", n.ip.toString().c_str(), n.rssi,
                           (unsigned long)((millis() - n.ultimo) / 1000));
  else strlcpy(s, n.visto ? "sin señal" : "no encontrado", sizeof(s));
  texto(s, 90, y, C_TEXTO_2, f_peq);
}

void dibujarSistema() {
  fondoDegradado();
  cabecera("Sistema");
  char s[64];
  tarjeta(6, 34, 308, 58);
  texto("Red WiFi", 16, 40, C_TEXTO, f_negrita);
  puntoEstado(220, 48, wifiOk());
  texto(wifiOk() ? "conectada" : "desconectada", 228, 42, C_TEXTO_2, f_peq);
  snprintf(s, sizeof(s), "%s  ·  IP %s", WIFI_SSID, miIP().toString().c_str());
  texto(s, 16, 60, C_TEXTO_2, f_peq);
#if MODO_AP
  strlcpy(s, "Modo punto de acceso (la pantalla crea la red)", sizeof(s));
#else
  if (wifiOk()) snprintf(s, sizeof(s), "Señal %d dBm  ·  UDP %d", WiFi.RSSI(), PUERTO_UDP);
  else snprintf(s, sizeof(s), "Buscando la red...  ·  UDP %d", PUERTO_UDP);
#endif
  texto(s, 16, 75, C_TEXTO_2, f_peq);

  tarjeta(6, 96, 308, 54);
  texto("Nodos", 16, 101, C_TEXTO, f_negrita);
  lineaNodo(119, "Luces", luces.n);
  lineaNodo(134, "Bombas", bombas.n);

  // hora
  tarjeta(6, 154, 192, 80);
  texto("Hora", 16, 160, C_TEXTO, f_negrita);
  textoHora(s, sizeof(s), minutosAhora());
  texto(s, 16, 180, C_TEXTO, f_grande);
  texto(ntpActivo ? "Por red (NTP)" : (horaValida() ? "Ajuste manual" : "Sin hora"), 16, 214, C_TEXTO_2, f_peq);
  const char* hb[4] = { "-1 h", "+1 h", "-1 m", "+1 m" };
  for (int i = 0; i < 4; i++) {
    int x = 112 + (i % 2) * 42, y = 164 + (i / 2) * 32;
    uint8_t id = Z_H_MENOS + i;
    boton(x, y, 38, 26, hb[i], mezclar(C_BLANCO, colorFondo(x), pres(id) ? 90 : 38), C_TEXTO, false, f_peq);
    zona(x, y, 38, 26, id);
  }

  // brillo
  tarjeta(202, 154, 112, 80);
  texto("Brillo", 212, 160, C_TEXTO, f_negrita);
  snprintf(s, sizeof(s), "%d%%", brilloUsuario * 100 / 255);
  texto(s, 304, 162, C_TEXTO_2, f_peq, TR_DATUM);
  float fr = brilloUsuario / 255.0f;
  barraMarca(214, 198, 88, 8, fr);
  lienzo.fillSmoothCircle(214 + 88 * fr, 202, pres(Z_BRILLO) ? 10 : 8, C_BLANCO);
  zona(204, 184, 108, 36, Z_BRILLO);
}

void pulsarSistema(uint8_t id) {
  if (id == Z_H_MENOS) ajustarHora(-3600);
  if (id == Z_H_MAS) ajustarHora(3600);
  if (id == Z_M_MENOS) ajustarHora(-60);
  if (id == Z_M_MAS) ajustarHora(60);
}

void arrastrarSistema(uint8_t id, int x) {
  if (id != Z_BRILLO) return;
  brilloUsuario = constrain((x - 214) * 255 / 88, 10, 255);
  aplicarBrillo(brilloUsuario);
  redibujar = true;
}

// ================================================================= despacho
void dibujarPagina() {
  limpiarZonas();
  switch (pagina) {
    case P_INICIO:   dibujarInicio(); break;
    case P_LUCES:    dibujarLuces(); break;
    case P_MICRO:    dibujarMicro(); break;
    case P_SENSORES: dibujarSensores(); break;
    case P_SISTEMA:  dibujarSistema(); break;
  }
  dibujarAviso();
  lienzo.pushSprite(0, 0);
}

void irA(Pagina p) { pagina = p; redibujar = true; }

// Toque corto (al soltar) o repetición mientras se mantiene
void pulsar(uint8_t id) {
  if (id == Z_ATRAS) { if (pagina == P_SISTEMA) guardarBrillo(); irA(P_INICIO); return; }
  switch (pagina) {
    case P_INICIO:
      if (id == Z_TAR_LUCES) irA(P_LUCES);
      if (id == Z_TAR_MICRO) irA(P_MICRO);
      if (id == Z_TAR_SENS) irA(P_SENSORES);
      if (id == Z_TAR_SIS) irA(P_SISTEMA);
      break;
    case P_LUCES:   pulsarLuces(id); break;
    case P_MICRO:   pulsarMicro(id); break;
    case P_SISTEMA: pulsarSistema(id); break;
    default: break;
  }
}

// Arrastre continuo (deslizadores)
void arrastrar(uint8_t id, int x) {
  if (pagina == P_MICRO) arrastrarMicro(id, x);
  if (pagina == P_SISTEMA) arrastrarSistema(id, x);
}

bool esDeslizador(uint8_t id) { return (id >= Z_SLD0 && id < Z_SLD0 + NUM_BOMBAS) || id == Z_BRILLO; }
bool seRepite(uint8_t id) {
  return (id >= Z_ON_MENOS && id <= Z_OFF_MAS) || (id >= Z_MEN0 && id < Z_MAS0 + NUM_BOMBAS) ||
         (id >= Z_H_MENOS && id <= Z_M_MAS);
}
