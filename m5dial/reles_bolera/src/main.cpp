// ═══════════════════════════════════════════════════════════════
//  M5Dial Relés Bolera — Maqueta UI (PlatformIO C++)
//
//  Menú circular tipo M5Dial con 8 opciones fijas:
//    0..3 · Pista 1 .. Pista 4 (relés FAKE)
//    4    · Bar                (relé FAKE)
//    5    · Limpieza           (relé FAKE)
//    6    · Admin              (relé FAKE protegido por tarjeta RFID)
//    7    · Configuración      (ajuste de brillo igual que Defender)
// ═══════════════════════════════════════════════════════════════

#include <Arduino.h>
#include <Preferences.h>
#include <M5Dial.h>
#include "config.h"

enum TipoItem {
  ITEM_RELE = 0,
  ITEM_ADMIN,
  ITEM_CONFIG
};

struct OpcionMenu {
  const char* nombre;
  TipoItem    tipo;
  bool        encendido;
};

OpcionMenu opciones[] = {
  { "Pista 1",       ITEM_RELE,   false },
  { "Pista 2",       ITEM_RELE,   false },
  { "Pista 3",       ITEM_RELE,   false },
  { "Pista 4",       ITEM_RELE,   false },
  { "Bar",           ITEM_RELE,   false },
  { "Limpieza",      ITEM_RELE,   false },
  { "Admin",         ITEM_ADMIN,  false },
  { "Configuracion", ITEM_CONFIG, false }
};
const int NUM_OPCIONES = sizeof(opciones) / sizeof(opciones[0]);
const int IDX_ADMIN    = 6;

enum ModoUI {
  MODO_MENU = 0,
  MODO_RFID_ESPERA,
  MODO_RFID_RESULTADO,
  MODO_BRILLO
};

ModoUI modoActual       = MODO_MENU;
int    indiceSel        = 0;
float  anguloMenuActual = 0.0f;
long   encoderPrev      = 0;
int    brilloPct        = BRILLO_INICIAL_PCT;
bool   needsRedraw      = true;
bool   rfidAutorizado   = false;
char   rfidUidTexto[24] = "";
unsigned long tModoInicio = 0;
unsigned long tAnimPrev   = 0;

Preferences prefs;
M5Canvas D(&M5Dial.Display);

uint16_t rgb(uint32_t c) {
  return D.color565((c >> 16) & 0xFF, (c >> 8) & 0xFF, c & 0xFF);
}

// ── Persistencia de brillo ────────────────────────────────────
void cargarBrillo() {
  prefs.begin("bolera", true);
  brilloPct = constrain(prefs.getInt("brillo", BRILLO_INICIAL_PCT), BRILLO_MIN_PCT, BRILLO_MAX_PCT);
  prefs.end();
}

void guardarBrillo(int pct) {
  prefs.begin("bolera", false);
  if (prefs.getInt("brillo", -9999) != pct) {
    prefs.putInt("brillo", pct);
  }
  prefs.end();
}

void aplicarBrillo(int pct) {
  brilloPct = constrain(pct, BRILLO_MIN_PCT, BRILLO_MAX_PCT);
  uint8_t hw = (uint8_t)map(brilloPct, 0, 100, 0, 255);
  M5Dial.Display.setBrightness(hw);
}

long readEncoderDetents() {
  long raw = M5Dial.Encoder.read();
  return (raw >= 0) ? (raw / 4) : ((raw - 3) / 4);
}

// ══════════════════════════════════════════════════════════════
//  Iconos vectoriales dentro de las bolas
// ══════════════════════════════════════════════════════════════
void iconPista(int cx, int cy, int r, uint16_t col, int num) {
  D.setTextDatum(MC_DATUM);
  D.setFont((r >= 20) ? &fonts::FreeSansBold12pt7b : &fonts::FreeSansBold9pt7b);
  D.setTextColor(col);
  char b[3]; snprintf(b, sizeof(b), "%d", num);
  D.drawString(b, cx, cy);
}

void iconBar(int cx, int cy, int r, uint16_t col) {
  // Copa / vaso de bebida
  int w = r * 0.56f;
  int h = r * 0.38f;
  D.fillTriangle(cx - w / 2, cy - h / 2, cx + w / 2, cy - h / 2, cx, cy + 2, col);
  D.drawLine(cx, cy + 2, cx, cy + r * 0.45f, col);
  D.drawLine(cx - r * 0.26f, cy + r * 0.45f, cx + r * 0.26f, cy + r * 0.45f, col);
}

void iconConfig(int cx, int cy, int r, uint16_t col) {
  // Icono de ajustes (3 barras deslizantes) muy nítido en tamaños pequeños
  int hw = max(6, (int)(r * 0.48f));
  int dy = max(4, (int)(r * 0.28f));
  int kr = (r >= 20) ? 3 : 2;
  int kx[3] = { cx - hw / 2, cx + hw / 2, cx - hw / 4 };
  int ys[3] = { cy - dy, cy, cy + dy };
  for (int i = 0; i < 3; i++) {
    D.drawLine(cx - hw, ys[i], cx + hw, ys[i], col);
    D.fillCircle(kx[i], ys[i], kr, col);
  }
}

void iconLimpieza(int cx, int cy, int r, uint16_t col) {
  // Destello / estrella de limpieza
  int d = r * 0.46f;
  int m = r * 0.16f;
  D.fillTriangle(cx, cy - d, cx - m, cy, cx + m, cy, col);
  D.fillTriangle(cx, cy + d, cx - m, cy, cx + m, cy, col);
  D.fillTriangle(cx - d, cy, cx, cy - m, cx, cy + m, col);
  D.fillTriangle(cx + d, cy, cx, cy - m, cx, cy + m, col);
}

void iconAdmin(int cx, int cy, int r, uint16_t col) {
  // Candado / escudo Admin
  int bw = r * 0.62f;
  int bh = r * 0.44f;
  D.drawArc(cx, cy - r * 0.08f, r * 0.24f, r * 0.16f, 180, 360, col);
  D.fillRoundRect(cx - bw / 2, cy - r * 0.06f, bw, bh, 2, col);
}

void iconBrillo(int cx, int cy, int sz, uint16_t col) {
  D.fillCircle(cx, cy, sz * 0.24f, col);
  for (int i = 0; i < 8; i++) {
    float a = i * DEG_TO_RAD * 45.0f;
    D.drawLine(cx + cosf(a) * sz * 0.34f, cy + sinf(a) * sz * 0.34f,
               cx + cosf(a) * sz * 0.48f, cy + sinf(a) * sz * 0.48f, col);
  }
}

void dibujarIconoOpcion(int idx, int cx, int cy, int radioBola, uint16_t colIcon) {
  if (idx >= 0 && idx <= 3) {
    iconPista(cx, cy, radioBola, colIcon, idx + 1);
  } else if (idx == 4) {
    iconBar(cx, cy, radioBola, colIcon);
  } else if (idx == 5) {
    iconLimpieza(cx, cy, radioBola, colIcon);
  } else if (idx == 6) {
    iconAdmin(cx, cy, radioBola, colIcon);
  } else {
    iconConfig(cx, cy, radioBola, colIcon);
  }
}

// ── Arco relleno (igual que Defender) ─────────────────────────
void dibujarArco(int cx, int cy, int r, int g,
                 float val, float mn, float mx, uint32_t color) {
  float pct = constrain((val - mn) / (mx - mn), 0.0f, 1.0f);
  D.fillArc(cx, cy, r, r - g, 140, 400, D.color565(0x1c, 0x1c, 0x1c));
  int ae = 140 + (int)(pct * 260.0f);
  if (ae > 141) D.fillArc(cx, cy, r, r - g, 140, ae, rgb(color));
}

// ══════════════════════════════════════════════════════════════
//  VISTAS
// ══════════════════════════════════════════════════════════════
void drawMenu() {
  D.fillScreen(TFT_BLACK);

  // Aro interior por donde gira el punto selector
  const int radioOrbita  = 92;
  const int radioPuntero = 60;
  D.drawCircle(120, 120, radioPuntero, D.color565(0x1E, 0x29, 0x3B));

  const float pasoAng = 360.0f / NUM_OPCIONES;

  // Dibujar las bolas FIJAS alrededor (no seleccionada primero, seleccionada encima)
  for (int pass = 0; pass < 2; pass++) {
    for (int i = 0; i < NUM_OPCIONES; i++) {
      bool esSel = (i == indiceSel);
      if ((pass == 0 && esSel) || (pass == 1 && !esSel)) continue;

      float angDeg = -90.0f + (i * pasoAng);
      float angRad = angDeg * DEG_TO_RAD;
      int bx = 120 + (int)roundf(cosf(angRad) * radioOrbita);
      int by = 120 + (int)roundf(sinf(angRad) * radioOrbita);

      int rBola = esSel ? 22 : 15;
      uint16_t colFondo, colBorde, colIcon;

      if (opciones[i].tipo == ITEM_CONFIG) {
        colFondo = esSel ? rgb(0x334155) : rgb(0x1E293B);
        colBorde = esSel ? rgb(0xFACC15) : rgb(0x475569);
        colIcon  = rgb(0xFACC15);
      } else if (opciones[i].tipo == ITEM_ADMIN) {
        colFondo = opciones[i].encendido ? rgb(0x065F46) : (esSel ? rgb(0x334155) : rgb(0x1E293B));
        colBorde = opciones[i].encendido ? rgb(0x10B981) : (esSel ? rgb(0xF59E0B) : rgb(0x475569));
        colIcon  = opciones[i].encendido ? rgb(0x6EE7B7) : rgb(0xFBBF24);
      } else {
        colFondo = opciones[i].encendido ? rgb(0x059669) : (esSel ? rgb(0x334155) : rgb(0x1E293B));
        colBorde = opciones[i].encendido ? rgb(0x34D399) : (esSel ? rgb(0x38BDF8) : rgb(0x475569));
        colIcon  = opciones[i].encendido ? TFT_WHITE     : rgb(0x94A3B8);
      }

      D.fillCircle(bx, by, rBola, colFondo);
      D.drawCircle(bx, by, rBola, colBorde);
      if (esSel) D.drawCircle(bx, by, rBola - 1, colBorde);

      dibujarIconoOpcion(i, bx, by, rBola, colIcon);
    }
  }

  // Punto selector girando por el interior de las opciones
  float pRad = (-90.0f + anguloMenuActual) * DEG_TO_RAD;
  int px = 120 + (int)roundf(cosf(pRad) * radioPuntero);
  int py = 120 + (int)roundf(sinf(pRad) * radioPuntero);
  uint16_t colPuntero = rgb(0x38BDF8);
  if (opciones[indiceSel].tipo == ITEM_CONFIG)     colPuntero = rgb(0xFACC15);
  else if (opciones[indiceSel].tipo == ITEM_ADMIN) colPuntero = rgb(0xFBBF24);
  else if (opciones[indiceSel].encendido)          colPuntero = rgb(0x34D399);
  D.fillCircle(px, py, 5, colPuntero);

  // Información central de la opción seleccionada
  const OpcionMenu& sel = opciones[indiceSel];
  D.setTextDatum(MC_DATUM);

  D.setFont(&fonts::FreeSansBold9pt7b);
  D.setTextColor(TFT_WHITE);
  D.drawString(sel.nombre, 120, 112);

  if (sel.tipo == ITEM_CONFIG) {
    D.setFont(&fonts::Font2);
    D.setTextColor(rgb(0xFACC15));
    char bBr[20]; snprintf(bBr, sizeof(bBr), "Brillo: %d%%", brilloPct);
    D.drawString(bBr, 120, 134);
  } else if (sel.tipo == ITEM_ADMIN) {
    D.setFont(&fonts::Font2);
    D.setTextColor(sel.encendido ? rgb(0x34D399) : rgb(0xFBBF24));
    D.drawString(sel.encendido ? "ON (RFID)" : "OFF (RFID)", 120, 134);
  } else {
    D.setFont(&fonts::Font2);
    D.setTextColor(sel.encendido ? rgb(0x34D399) : rgb(0x64748B));
    D.drawString(sel.encendido ? "ENCENDIDO" : "APAGADO", 120, 134);
  }
}

void drawRfidEspera() {
  D.fillScreen(TFT_BLACK);
  unsigned long restante = (RFID_TIMEOUT_MS - min(millis() - tModoInicio, RFID_TIMEOUT_MS));
  dibujarArco(120, 120, 108, 8, (float)restante, 0.0f, (float)RFID_TIMEOUT_MS, 0xF59E0B);

  // Icono tarjeta / ondas NFC parpadeando
  bool blink = ((millis() / 350) % 2) == 0;
  uint16_t col = blink ? rgb(0xFBBF24) : rgb(0x92400E);
  D.drawRoundRect(92, 48, 56, 36, 5, col);
  D.fillRect(92, 56, 56, 7, col);

  D.setTextDatum(MC_DATUM);
  D.setFont(&fonts::FreeSansBold12pt7b);
  D.setTextColor(rgb(0xFBBF24));
  D.drawString("ADMIN", 120, 108);

  D.setFont(&fonts::FreeSans9pt7b);
  D.setTextColor(TFT_WHITE);
  D.drawString("Acerque tarjeta RFID", 120, 138);

  D.setFont(&fonts::Font2);
  D.setTextColor(rgb(0x64748B));
  D.drawString("Click dial: cancelar", 120, 178);
}

void drawRfidResultado() {
  D.fillScreen(TFT_BLACK);
  const bool on = opciones[IDX_ADMIN].encendido;
  uint32_t colHex = rfidAutorizado ? (on ? 0x10B981 : 0x64748B) : 0xEF4444;
  D.fillCircle(120, 120, 108, D.color565(0x0B, 0x11, 0x1E));
  D.drawCircle(120, 120, 108, rgb(colHex));

  D.setTextDatum(MC_DATUM);
  D.setFont(&fonts::FreeSansBold12pt7b);
  D.setTextColor(rgb(colHex));
  if (rfidAutorizado) {
    D.drawString(on ? "ADMIN ON" : "ADMIN OFF", 120, 104);
  } else {
    D.drawString("NO AUTORIZADO", 120, 104);
  }

  D.setFont(&fonts::Font2);
  D.setTextColor(rgb(0x94A3B8));
  char buf[32]; snprintf(buf, sizeof(buf), "UID: %s", rfidUidTexto);
  D.drawString(buf, 120, 138);
}

void drawBrillo() {
  D.fillScreen(TFT_BLACK);
  uint16_t col = rgb(0xFACC15);

  dibujarArco(120, 120, 108, 10, brilloPct, 0, 100, 0x4ADE80);
  iconBrillo(120, 58, 24, col);

  D.setTextDatum(MC_DATUM);
  D.setFont(&fonts::FreeSansBold9pt7b);
  D.setTextColor(col);
  D.drawString("BRILLO", 120, 90);

  D.setFont(&fonts::FreeSansBold24pt7b);
  D.setTextColor(TFT_WHITE);
  char bBr[8]; snprintf(bBr, sizeof(bBr), "%d%%", brilloPct);
  D.drawString(bBr, 120, 134);

  D.setFont(&fonts::FreeSansBold12pt7b);
  D.setTextColor(rgb(0x4ADE80));
  D.drawString("Set", 120, 182);
}

void render() {
  switch (modoActual) {
    case MODO_MENU:           drawMenu();          break;
    case MODO_RFID_ESPERA:    drawRfidEspera();    break;
    case MODO_RFID_RESULTADO: drawRfidResultado(); break;
    case MODO_BRILLO:         drawBrillo();        break;
  }
  D.pushSprite(0, 0);
  needsRedraw = false;
}

// ══════════════════════════════════════════════════════════════
//  SETUP & LOOP
// ══════════════════════════════════════════════════════════════
void drawSplash() {
  D.fillScreen(TFT_BLACK);
  D.drawCircle(120, 120, 110, rgb(0x1E293B));
  D.drawCircle(120, 120, 108, rgb(0x38BDF8));

  D.setTextDatum(MC_DATUM);
  D.setFont(&fonts::FreeSansBold12pt7b);
  D.setTextColor(TFT_WHITE);
  D.drawString("Bolera", 120, 106);

  D.setFont(&fonts::FreeSansBold12pt7b);
  D.setTextColor(rgb(0x38BDF8));
  D.drawString("Varea", 120, 136);

  D.pushSprite(0, 0);
}

void setup() {
  Serial.begin(115200);

  auto cfg = M5.config();
  // Habilitar Encoder (true) y RFID (true)
  M5Dial.begin(cfg, true, true);
  cargarBrillo();
  aplicarBrillo(brilloPct);

  D.setColorDepth(16);
  D.createSprite(240, 240);

  drawSplash();

  M5Dial.Speaker.tone(1000, 100); delay(120);
  M5Dial.Speaker.tone(1400, 100);
  delay(1400);

  encoderPrev = readEncoderDetents();
  tAnimPrev   = millis();

  Serial.println("M5Dial Reles Bolera (Maqueta FAKE) iniciado.");
  render();
}

void loop() {
  M5Dial.update();
  unsigned long now = millis();

  // ── Encoder rotatorio ───────────────────────────────────────
  long enc = readEncoderDetents();
  long delta = enc - encoderPrev;
  if (delta != 0) {
    encoderPrev = enc;
    int paso = (delta > 0) ? 1 : -1;
    if (modoActual == MODO_MENU) {
      indiceSel = (indiceSel + paso + NUM_OPCIONES) % NUM_OPCIONES;
      M5Dial.Speaker.tone(1800, 15);
      needsRedraw = true;
    } else if (modoActual == MODO_BRILLO) {
      aplicarBrillo(brilloPct + paso * BRILLO_PASO_PCT);
      needsRedraw = true;
    }
  }

  // ── Animación suave de la rueda del menú ────────────────────
  if (modoActual == MODO_MENU && (now - tAnimPrev >= 16)) {
    tAnimPrev = now;
    float pasoAng = 360.0f / NUM_OPCIONES;
    float objetivo = indiceSel * pasoAng;
    float diff = objetivo - anguloMenuActual;
    while (diff >  180.0f) diff -= 360.0f;
    while (diff < -180.0f) diff += 360.0f;
    if (fabsf(diff) > 0.5f) {
      anguloMenuActual += diff * 0.45f;
      if (anguloMenuActual >= 360.0f) anguloMenuActual -= 360.0f;
      if (anguloMenuActual <    0.0f) anguloMenuActual += 360.0f;
      needsRedraw = true;
    } else if (anguloMenuActual != objetivo) {
      anguloMenuActual = objetivo;
      needsRedraw = true;
    }
  }

  // ── Pulsación instantánea del dial o toque en pantalla ──────
  bool clicked = M5Dial.BtnA.wasPressed() || M5Dial.Touch.getDetail().wasPressed();
  if (clicked) {
    if (modoActual == MODO_MENU) {
      OpcionMenu& sel = opciones[indiceSel];
      if (sel.tipo == ITEM_RELE) {
        sel.encendido = !sel.encendido;
        M5Dial.Speaker.tone(sel.encendido ? 1600 : 900, 60);
        Serial.printf("[FAKE RELE] %s -> %s\n", sel.nombre, sel.encendido ? "ENCENDIDO" : "APAGADO");
        needsRedraw = true;
      } else if (sel.tipo == ITEM_ADMIN) {
        modoActual = MODO_RFID_ESPERA;
        tModoInicio = now;
        M5Dial.Speaker.tone(1200, 50);
        needsRedraw = true;
      } else if (sel.tipo == ITEM_CONFIG) {
        modoActual = MODO_BRILLO;
        M5Dial.Speaker.tone(1200, 50);
        needsRedraw = true;
      }
    } else if (modoActual == MODO_BRILLO) {
      guardarBrillo(brilloPct);
      modoActual = MODO_MENU;
      M5Dial.Speaker.tone(1500, 60);
      needsRedraw = true;
    } else if (modoActual == MODO_RFID_ESPERA) {
      modoActual = MODO_MENU;
      M5Dial.Speaker.tone(800, 60);
      needsRedraw = true;
    }
  }

  // ── Lectura de tarjeta RFID en modo Admin ───────────────────
  if (modoActual == MODO_RFID_ESPERA) {
    if (M5Dial.Rfid.PICC_IsNewCardPresent() && M5Dial.Rfid.PICC_ReadCardSerial()) {
      int pos = 0;
      for (byte i = 0; i < M5Dial.Rfid.uid.size && pos < (int)sizeof(rfidUidTexto) - 3; i++) {
        pos += snprintf(rfidUidTexto + pos, sizeof(rfidUidTexto) - pos, "%02X", M5Dial.Rfid.uid.uidByte[i]);
      }
      M5Dial.Rfid.PICC_HaltA();

      rfidAutorizado = (strlen(RFID_UID_ADMIN) == 0) || (strcasecmp(rfidUidTexto, RFID_UID_ADMIN) == 0);
      if (rfidAutorizado) {
        opciones[IDX_ADMIN].encendido = !opciones[IDX_ADMIN].encendido;
        M5Dial.Speaker.tone(1800, 80);
        Serial.printf("[FAKE RELE] Admin (RFID %s) -> %s\n",
                      rfidUidTexto, opciones[IDX_ADMIN].encendido ? "ENCENDIDO" : "APAGADO");
      } else {
        M5Dial.Speaker.tone(500, 200);
        Serial.printf("[RFID] Tarjeta no autorizada: %s\n", rfidUidTexto);
      }
      modoActual  = MODO_RFID_RESULTADO;
      tModoInicio = now;
      needsRedraw = true;
    } else if (now - tModoInicio >= RFID_TIMEOUT_MS) {
      modoActual = MODO_MENU;
      M5Dial.Speaker.tone(700, 80);
      needsRedraw = true;
    } else {
      static unsigned long tRfidRedraw = 0;
      if (now - tRfidRedraw >= 150) {
        tRfidRedraw = now;
        needsRedraw = true;
      }
    }
  } else if (modoActual == MODO_RFID_RESULTADO) {
    if (now - tModoInicio >= 700) {
      modoActual = MODO_MENU;
      needsRedraw = true;
    }
  }

  if (needsRedraw) {
    render();
  }
  delay(1);
}
