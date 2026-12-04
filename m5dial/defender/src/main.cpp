// ═══════════════════════════════════════════════════════════════
//  M5Dial Vehicle Monitor v5 — Defender (PlatformIO C++)
//
//  Vistas principales (0..2, al girar el dial):
//    0 · Temperatura   — Exterior (Inkbird IBS-TH2 BLE)
//    1 · GPS           — Rumbo grande + Altitud + Perfil histórico
//    2 · Batería       — SOC gráfico + Voltaje + Corriente (BMV-700)
//  Vistas modal (3, al hacer click; 4, al tocar pantalla desde brillo):
//    3 · Brillo        — Entra en modo 'Set' y al confirmar vuelve atrás
//    4 · Estado        — Info sistema (batería term., máx/mín, etc.)
// ═══════════════════════════════════════════════════════════════

#include <Arduino.h>
#include <Preferences.h>
#include <M5Dial.h>
#include <NimBLEDevice.h>
#include <TinyGPSPlus.h>
#include <VeDirectFrameHandler.h>
#include "config.h"

#define NUM_VISTAS 3

// ══════════════════════════════════════════════════════════════
//  Inkbird IBS-TH2 (solo exterior, escaneo BLE no bloqueante)
// ══════════════════════════════════════════════════════════════
portMUX_TYPE bleMux = portMUX_INITIALIZER_UNLOCKED;
float tempExt        = 0.0f;
float tempMin        = 0.0f;
float tempMax        = 0.0f;
bool  tempMinMaxVal  = false;
int   batExt         = -1;
int   rssiExt        = 0;
bool  tempExtValido  = false;
bool  bleTempUpdated = false;
unsigned long tUltimaTempExt = 0;

NimBLEScan* pBLEScan = nullptr;

class InkbirdCallbacks : public NimBLEScanCallbacks {
  void onResult(const NimBLEAdvertisedDevice* advertisedDevice) override {
    if (!advertisedDevice->haveManufacturerData()) return;

    std::string mac = advertisedDevice->getAddress().toString();
    if (strlen(INKBIRD_MAC) > 0) {
      if (strcasecmp(mac.c_str(), INKBIRD_MAC) != 0) return;
    } else {
      if (!advertisedDevice->haveName()) return;
      std::string name = advertisedDevice->getName();
      if (name != "tps" && name != "sps") return;
    }

    std::string mfr = advertisedDevice->getManufacturerData();
    if (mfr.length() < 8) return;

    int16_t rawTemp = (int16_t)((uint8_t)mfr[0] | ((uint8_t)mfr[1] << 8));
    float t = rawTemp / 100.0f;
    if (t < -50.0f || t > 85.0f) return;

    uint8_t bat = (uint8_t)mfr[7];
    int rssi = advertisedDevice->getRSSI();

    bool primerDato = false;
    portENTER_CRITICAL(&bleMux);
    primerDato = !tempExtValido;
    if (!tempExtValido || fabsf(t - tempExt) >= 0.05f) {
      tempExt = t;
      bleTempUpdated = true;
    }
    if (!tempMinMaxVal) {
      tempMin = t;
      tempMax = t;
      tempMinMaxVal = true;
    } else {
      if (t < tempMin) { tempMin = t; bleTempUpdated = true; }
      if (t > tempMax) { tempMax = t; bleTempUpdated = true; }
    }
    if (bat <= 100 && bat != batExt) {
      batExt = bat;
      bleTempUpdated = true;
    }
    rssiExt        = rssi;
    tempExtValido  = true;
    tUltimaTempExt = millis();
    portEXIT_CRITICAL(&bleMux);

    if (primerDato) {
      Serial.printf("Inkbird IBS-TH2 detectado [%s]: %.2f C\n", mac.c_str(), t);
    }
  }

  void onScanEnd(const NimBLEScanResults& scanResults, int reason) override {
    (void)scanResults;
    (void)reason;
    if (pBLEScan) pBLEScan->clearResults();
  }
};

void iniciarBleInkbird() {
  NimBLEDevice::init("");
  pBLEScan = NimBLEDevice::getScan();
  pBLEScan->setScanCallbacks(new InkbirdCallbacks(), true);
  pBLEScan->setActiveScan(true);
  pBLEScan->setInterval(100);
  pBLEScan->setWindow(99);
  pBLEScan->setMaxResults(0);
  pBLEScan->start(BLE_SCAN_SEC * 1000, false);
}

// ══════════════════════════════════════════════════════════════
//  GPS/BDS v1.1 (AT6668) — UART2
// ══════════════════════════════════════════════════════════════
TinyGPSPlus    gps;
HardwareSerial gpsSerial(2);

struct GpsDatos {
  float altitud      = 0.0f;
  float altMin       = 0.0f;
  float altMax       = 0.0f;
  bool  altMinMaxVal = false;
  float rumboGrad    = 0.0f;
  bool  valido       = false;
  int   satelites    = 0;
};
GpsDatos gpsDatos;

float altHistory[ALT_HIST_MAX];
int   altHistIdx = 0;
int   altHistCnt = 0;

void altHistPush(float v) {
  altHistory[altHistIdx] = v;
  altHistIdx = (altHistIdx + 1) % ALT_HIST_MAX;
  if (altHistCnt < ALT_HIST_MAX) altHistCnt++;
}

float altHistGet(int i) {
  int n = altHistCnt;
  return altHistory[(altHistIdx - n + i + ALT_HIST_MAX) % ALT_HIST_MAX];
}

const char* rumboACardinal(float deg) {
  const char* d[] = {"N","NE","E","SE","S","SW","W","NW"};
  return d[(int)((deg + 22.5f) / 45.0f) % 8];
}

// ══════════════════════════════════════════════════════════════
//  Victron BMV-700 — VE.Direct UART1
// ══════════════════════════════════════════════════════════════
HardwareSerial bmvSerial(1);
VeDirectFrameHandler veHandler;

struct BmvDatos {
  float voltaje   = 0.0f;   // V  (VE.Direct campo "V",  en mV)
  float corriente = 0.0f;   // A  (VE.Direct campo "I",  en mA)
  float soc       = 0.0f;   // %  (VE.Direct campo "SOC", en ‰)
  bool  valido    = false;
};
BmvDatos bmvDatos;

bool leerBmv() {
  bool updated = false;
  int prevEnd = veHandler.veEnd;
  while (bmvSerial.available()) {
    veHandler.rxData(bmvSerial.read());
  }
  if (veHandler.veEnd > 0 && (veHandler.veEnd != prevEnd || !bmvDatos.valido || bmvSerial.available() == 0)) {
    float v = bmvDatos.voltaje;
    float c = bmvDatos.corriente;
    float s = bmvDatos.soc;
    for (int i = 0; i < veHandler.veEnd; i++) {
      if (strcmp(veHandler.veName[i], "V") == 0)   v = atof(veHandler.veValue[i]) / 1000.0f;
      if (strcmp(veHandler.veName[i], "I") == 0)   c = atof(veHandler.veValue[i]) / 1000.0f;
      if (strcmp(veHandler.veName[i], "SOC") == 0) s = atof(veHandler.veValue[i]) / 10.0f;
    }
    if (!bmvDatos.valido || fabsf(v - bmvDatos.voltaje) > 0.005f ||
        fabsf(c - bmvDatos.corriente) > 0.05f || fabsf(s - bmvDatos.soc) > 0.1f) {
      bmvDatos.voltaje   = v;
      bmvDatos.corriente = c;
      bmvDatos.soc       = s;
      bmvDatos.valido    = true;
      updated = true;
    }
  }
  return updated;
}

// ══════════════════════════════════════════════════════════════
//  Estado UI & Brillo
// ══════════════════════════════════════════════════════════════
int  vistaActual    = 0;
int  vistaAnterior  = 0;
long encoderPrev    = 0;
bool alarmaAck      = false;
int  brilloPct      = BRILLO_INICIAL_PCT;
bool editandoBrillo = false;
bool needsRedraw    = true;
bool lastBlinkState = false;
unsigned long tBuzzer = 0, tEstadoRefresh = 0;

Preferences prefs;

void cargarConfigPersistente() {
  prefs.begin("m5dial", true);
  brilloPct = constrain(prefs.getInt("brillo", BRILLO_INICIAL_PCT), BRILLO_MIN_PCT, BRILLO_MAX_PCT);
  int v = prefs.getInt("vista", 0);
  vistaActual = (v >= 0 && v < NUM_VISTAS) ? v : 0;
  prefs.end();
}

void guardarIntPersistente(const char* key, int val) {
  prefs.begin("m5dial", false);
  if (prefs.getInt(key, -9999) != val) {
    prefs.putInt(key, val);
  }
  prefs.end();
}

void aplicarBrillo(int pct) {
  brilloPct = constrain(pct, BRILLO_MIN_PCT, BRILLO_MAX_PCT);
  uint8_t hw = (uint8_t)map(brilloPct, 0, 100, 0, 255);
  M5Dial.Display.setBrightness(hw);
}

bool enAlarmaExt() {
#if ALARMA_HIELO_HABILITADA
  return tempExtValido && tempExt <= ALARMA_HIELO_C;
#else
  return false;
#endif
}

bool enAlarmaBmv() { return bmvDatos.valido && bmvDatos.soc < ALARMA_SOC_PCT; }
bool anyAlarma()   { return enAlarmaExt() || enAlarmaBmv(); }

// ══════════════════════════════════════════════════════════════
//  Buffer gráfico sin parpadeo (M5Canvas 240x240)
// ══════════════════════════════════════════════════════════════
M5Canvas D(&M5Dial.Display);

uint16_t rgb(uint32_t c) {
  return D.color565((c >> 16) & 0xFF, (c >> 8) & 0xFF, c & 0xFF);
}

void dibujarArco(int cx, int cy, int r, int g,
                 float val, float mn, float mx, uint32_t color) {
  float pct = constrain((val - mn) / (mx - mn), 0.0f, 1.0f);
  D.drawArc(cx, cy, r, r - g, 140, 400, D.color565(0x1c, 0x1c, 0x1c));
  int ae = 140 + (int)(pct * 260.0f);
  if (ae > 141) D.drawArc(cx, cy, r, r - g, 140, ae, rgb(color));
}

uint32_t socColor(float soc) {
  if (soc >= 60.0f) return 0x4ADE80;
  if (soc >= 30.0f) return 0xFAC775;
  return 0xE24B4A;
}

void dots(int act, int tot) {
  int s = 120 - (tot - 1) * 10;
  for (int i = 0; i < tot; i++) {
    uint16_t c = (i == act) ? D.color565(0xAA, 0xAA, 0xAA)
                            : D.color565(0x2A, 0x2A, 0x2A);
    D.fillCircle(s + i * 20, 228, i == act ? 4 : 2, c);
  }
}

// ══════════════════════════════════════════════════════════════
//  Iconos
// ══════════════════════════════════════════════════════════════
void iconTermometro(int cx, int cy, int sz, uint16_t outlineCol, uint16_t fillCol) {
  int stemW = 8;
  int stemH = sz * 0.72f;
  int topY  = cy - sz * 0.48f;
  int bulbY = topY + stemH + 1;
  int bulbR = 6;

  // Contorno del tubo y bulbo
  D.fillRoundRect(cx - stemW / 2, topY, stemW, stemH + 3, stemW / 2, outlineCol);
  D.fillCircle(cx, bulbY, bulbR, outlineCol);

  // Hueco interior oscuro del tubo
  D.fillRoundRect(cx - 2, topY + 2, 4, stemH - 2, 2, TFT_BLACK);

  // Columna de mercurio y bulbo relleno
  int mercH = stemH * 0.55f;
  D.fillRect(cx - 2, bulbY - mercH, 4, mercH, fillCol);
  D.fillCircle(cx, bulbY, bulbR - 2, fillCol);

  // Marcas de escala a la derecha
  for (int i = 0; i < 3; i++) {
    int ty = topY + 4 + i * 5;
    D.drawLine(cx + stemW / 2 + 2, ty, cx + stemW / 2 + 5, ty, outlineCol);
  }
}

void iconCopoNieve(int cx, int cy, int sz, uint16_t col) {
  float r = sz * 0.48f;
  for (int i = 0; i < 6; i++) {
    float a = i * DEG_TO_RAD * 60.0f;
    int x1 = cx + cosf(a) * r;
    int y1 = cy + sinf(a) * r;
    D.drawLine(cx, cy, x1, y1, col);

    // Ramitas en V hacia la punta
    float bx = cx + cosf(a) * r * 0.55f;
    float by = cy + sinf(a) * r * 0.55f;
    float tipLen = r * 0.30f;
    D.drawLine((int)bx, (int)by, (int)(bx + cosf(a + 0.65f) * tipLen), (int)(by + sinf(a + 0.65f) * tipLen), col);
    D.drawLine((int)bx, (int)by, (int)(bx + cosf(a - 0.65f) * tipLen), (int)(by + sinf(a - 0.65f) * tipLen), col);
  }
  D.fillCircle(cx, cy, 3, col);
}

void iconExterior(int cx, int cy, int sz, uint16_t col, float temp, bool valido, bool blinkOn) {
  if (!valido) {
    iconTermometro(cx, cy, sz, col, col);
    return;
  }
  if (temp <= ALARMA_HIELO_C) {
    if (blinkOn) {
      iconCopoNieve(cx, cy, sz, col);
    }
  } else {
    iconTermometro(cx, cy, sz, TFT_WHITE, col);
  }
}

void iconGPS(int cx, int cy, int sz, uint16_t col) {
  D.fillRect(cx - sz * .08f, cy - sz * .28f, sz * .16f, sz * .36f, col);
  D.drawRect(cx - sz * .38f, cy - sz * .10f, sz * .28f, sz * .20f, col);
  D.drawRect(cx + sz * .10f, cy - sz * .10f, sz * .28f, sz * .20f, col);
  for (int r = 1; r <= 2; r++)
    D.drawArc(cx, cy + sz * .18f, sz * (.12f + r * .11f), sz * (.08f + r * .11f), 200, 340, col);
}

void iconBateria(int cx, int cy, int sz, uint16_t col) {
  D.drawRect(cx - sz * .38f, cy - sz * .22f, sz * .76f, sz * .44f, col);
  D.fillRect(cx + sz * .38f, cy - sz * .10f, sz * .10f, sz * .20f, col);
  D.drawLine(cx + sz * .06f, cy - sz * .18f, cx - sz * .08f, cy + sz * .02f, col);
  D.drawLine(cx - sz * .08f, cy + sz * .02f, cx + sz * .04f, cy + sz * .02f, col);
  D.drawLine(cx + sz * .04f, cy + sz * .02f, cx - sz * .06f, cy + sz * .18f, col);
}

void iconBrillo(int cx, int cy, int sz, uint16_t col) {
  D.fillCircle(cx, cy, sz * 0.24f, col);
  for (int i = 0; i < 8; i++) {
    float a = i * DEG_TO_RAD * 45;
    D.drawLine(cx + cos(a) * sz * 0.34f, cy + sin(a) * sz * 0.34f,
               cx + cos(a) * sz * 0.48f, cy + sin(a) * sz * 0.48f, col);
  }
}

// ══════════════════════════════════════════════════════════════
//  Perfil de altitud
// ══════════════════════════════════════════════════════════════
void dibujarPerfilAlt(int x, int y, int w, int h, uint16_t col) {
  D.fillRect(x, y, w, h, D.color565(0x08, 0x08, 0x08));
  D.drawRect(x, y, w, h, D.color565(0x1a, 0x1a, 0x1a));

  int n = altHistCnt;
  if (n < 2) {
    D.setTextColor(D.color565(0x55, 0x55, 0x55));
    D.setFont(&fonts::Font2);
    D.setTextDatum(MC_DATUM);
    D.drawString("--", x + w / 2, y + h / 2);
    return;
  }

  float mn = 99999, mx = -99999;
  for (int i = 0; i < n; i++) {
    float v = altHistGet(i);
    if (v < mn) mn = v;
    if (v > mx) mx = v;
  }
  float range = max(mx - mn, 2.0f);
  float mnp = mn - range * 0.05f;
  float mxp = mx + range * 0.05f;
  float rng = mxp - mnp;

  for (int i = 1; i < n; i++) {
    float v0 = altHistGet(i - 1), v1 = altHistGet(i);
    int x0 = x + (i - 1) * (w - 1) / (n - 1), x1 = x + i * (w - 1) / (n - 1);
    int y0 = y + h - (int)(((v0 - mnp) / rng) * (h - 4) + 2);
    int y1 = y + h - (int)(((v1 - mnp) / rng) * (h - 4) + 2);
    for (int xi = x0; xi <= x1; xi++) {
      float frac = (x1 == x0) ? 0 : (float)(xi - x0) / (x1 - x0);
      int yi = y0 + frac * (y1 - y0);
      D.drawLine(xi, yi, xi, y + h - 1, D.color565(0x1a, 0x2a, 0x1a));
    }
  }
  for (int i = 1; i < n; i++) {
    float v0 = altHistGet(i - 1), v1 = altHistGet(i);
    int x0 = x + (i - 1) * (w - 1) / (n - 1), x1 = x + i * (w - 1) / (n - 1);
    int y0 = y + h - (int)(((v0 - mnp) / rng) * (h - 4) + 2);
    int y1 = y + h - (int)(((v1 - mnp) / rng) * (h - 4) + 2);
    D.drawLine(x0, y0, x1, y1, col);
  }

  D.setTextColor(col);
  D.setFont(&fonts::Font2);
  D.setTextDatum(MR_DATUM);
  char buf[12]; snprintf(buf, sizeof(buf), "%.0f m", altHistGet(n - 1));
  D.drawString(buf, x + w - 4, y + 10);

  D.setTextColor(D.color565(0x77, 0x77, 0x77));
  D.setTextDatum(ML_DATUM);
  D.drawString("Alt", x + 4, y + 10);
}

// ══════════════════════════════════════════════════════════════
//  VISTAS
// ══════════════════════════════════════════════════════════════

// ── Vista 0: Temperatura Exterior ─────────────────────────────
void drawTemps() {
  D.fillScreen(TFT_BLACK);
  uint16_t colE = rgb(0x38BDF8);

  if (!tempExtValido) {
    dibujarArco(120, 120, 108, 10, -5, -5, 50, 0x38BDF8);
    iconExterior(120, 48, 28, D.color565(0x66, 0x66, 0x66), 10.0f, false, true);

    D.setTextDatum(MC_DATUM);
    D.setFont(&fonts::FreeSansBold9pt7b);
    D.setTextColor(colE);
    D.drawString("EXTERIOR", 120, 84);

    D.setTextColor(D.color565(0x88, 0x88, 0x88));
    D.setFont(&fonts::FreeSansBold24pt7b);
    D.setTextSize(1.4f);
    D.drawString("--.-", 120, 142);
    D.setTextSize(1.0f);

    D.setFont(&fonts::Font2);
    D.setTextColor(D.color565(0x66, 0x66, 0x66));
    D.drawString("Buscando IBS-TH2 BLE...", 120, 188);

    dots(0, NUM_VISTAS);
    return;
  }

  dibujarArco(120, 120, 108, 10, tempExt, -5, 50, 0x38BDF8);
  iconExterior(120, 48, 28, colE, tempExt, true, lastBlinkState);

  D.setTextDatum(MC_DATUM);
  D.setFont(&fonts::FreeSansBold9pt7b);
  D.setTextColor(colE);
  D.drawString("EXTERIOR", 120, 84);

  char bE[10]; snprintf(bE, sizeof(bE), "%.1f", tempExt);

  D.setFont(&fonts::FreeSansBold12pt7b);
  D.setTextSize(1.0f);
  int cw = D.textWidth("C");

  D.setFont(&fonts::FreeSansBold24pt7b);
  D.setTextSize(1.4f);
  int tw = D.textWidth(bE);

  int xTemp = 120 - (cw + 6) / 2;
  int yTemp = 142;

  D.setTextDatum(MC_DATUM);
  D.setTextColor(TFT_WHITE);
  D.drawString(bE, xTemp, yTemp);

  D.setTextSize(1.0f);
  D.setFont(&fonts::FreeSansBold12pt7b);
  D.setTextDatum(ML_DATUM);
  D.setTextColor(colE);
  D.drawString("C", xTemp + tw / 2 + 4, yTemp - 18);

  dots(0, NUM_VISTAS);
}

// ── Vista 1: GPS ──────────────────────────────────────────────
void drawGPS() {
  D.fillScreen(TFT_BLACK);
  uint16_t col = rgb(0x4ADE80);

  D.setTextDatum(MC_DATUM);
  D.setFont(&fonts::Font2);
  D.setTextColor(col);
  D.drawString("GPS", 120, 18);

  if (!gpsDatos.valido) {
    iconGPS(120, 74, 28, col);
    dibujarArco(120, 120, 108, 7, gpsDatos.satelites, 0, 12, 0x4ADE80);
    D.setTextColor(TFT_WHITE);
    D.setFont(&fonts::FreeSansBold24pt7b);
    char bS[4]; snprintf(bS, sizeof(bS), "%d", gpsDatos.satelites);
    D.drawString(bS, 120, 120);
    D.setFont(&fonts::FreeSans9pt7b);
    D.setTextColor(col);
    D.drawString("satelites", 120, 154);
    D.setTextColor(D.color565(0x77, 0x77, 0x77));
    D.drawString("Buscando fix...", 120, 178);
    dots(1, NUM_VISTAS);
    return;
  }

  D.setTextColor(TFT_WHITE);
  D.setFont(&fonts::FreeSansBold24pt7b);
  D.setTextSize(1.5f);
  D.drawString(rumboACardinal(gpsDatos.rumboGrad), 120, 74);
  D.setTextSize(1.0f);

  D.setFont(&fonts::Font2);
  D.setTextColor(D.color565(0x88, 0x88, 0x88));
  char bSat[14]; snprintf(bSat, sizeof(bSat), "Sats: %d", gpsDatos.satelites);
  D.drawString(bSat, 120, 128);

  D.drawLine(14, 142, 226, 142, D.color565(0x1a, 0x1a, 0x1a));

  D.setFont(&fonts::FreeSansBold12pt7b);
  D.setTextColor(col);
  char bAlt[12]; snprintf(bAlt, sizeof(bAlt), "%.0f m", gpsDatos.altitud);
  D.drawString(bAlt, 120, 158);

  dibujarPerfilAlt(24, 174, 192, 42, col);

  dots(1, NUM_VISTAS);
}

// ── Vista 2: Batería BMV-700 ──────────────────────────────────
void drawBMV() {
  D.fillScreen(TFT_BLACK);
  D.setTextDatum(MC_DATUM);
  D.setFont(&fonts::Font2);
  D.setTextColor(rgb(0xFAC775));
  D.drawString("VICTRON BMV-700", 120, 20);

  if (!bmvDatos.valido) {
    iconBateria(120, 96, 34, D.color565(0x66, 0x66, 0x66));
    D.setTextColor(D.color565(0x88, 0x88, 0x88));
    D.setFont(&fonts::FreeSansBold12pt7b);
    D.drawString("Sin conexion", 120, 146);
    D.setFont(&fonts::Font2);
    D.setTextColor(D.color565(0x66, 0x66, 0x66));
    D.drawString("Esperando VE.Direct...", 120, 174);
    dots(2, NUM_VISTAS);
    return;
  }

  float soc = bmvDatos.soc;
  uint32_t scol32 = socColor(soc);
  uint16_t scol = rgb(scol32);
  bool alBmv = enAlarmaBmv();

  if (alBmv && lastBlinkState)
    D.fillCircle(120, 120, 100, D.color565(0x18, 0x00, 0x00));

  dibujarArco(120, 120, 108, 10, soc, 0, 100, alBmv ? 0xE24B4A : scol32);

  iconBateria(120, 62, 26, alBmv ? D.color565(0xE2, 0x4B, 0x4A) : scol);
  if (alBmv) {
    D.setFont(&fonts::Font2);
    D.setTextColor(D.color565(0xFF, 0x44, 0x44));
    D.drawString("! BATERIA BAJA !", 120, 38);
  }

  D.setFont(&fonts::FreeSansBold24pt7b);
  D.setTextColor(alBmv ? D.color565(0xFF, 0x55, 0x55) : TFT_WHITE);
  char bSoc[8]; snprintf(bSoc, sizeof(bSoc), "%.0f%%", soc);
  D.drawString(bSoc, 120, 108);

  D.drawLine(40, 142, 200, 142, D.color565(0x1a, 0x1a, 0x1a));

  D.setFont(&fonts::FreeSansBold12pt7b);
  D.setTextColor(TFT_WHITE);
  char bV[12]; snprintf(bV, sizeof(bV), "%.2f V", bmvDatos.voltaje);
  D.drawString(bV, 120, 164);

  D.setFont(&fonts::FreeSansBold12pt7b);
  uint16_t iCol = bmvDatos.corriente >= 0 ? rgb(0x4ADE80) : rgb(0xFB923C);
  D.setTextColor(iCol);
  char bI[12]; snprintf(bI, sizeof(bI), "%+.1f A", bmvDatos.corriente);
  D.drawString(bI, 120, 194);

  dots(2, NUM_VISTAS);
}

// ── Vista 3: Brillo de pantalla (modal) ───────────────────────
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

  if (editandoBrillo) {
    D.setFont(&fonts::FreeSansBold12pt7b);
    D.setTextColor(rgb(0x4ADE80));
    D.drawString("Set", 120, 174);
  }
  D.setFont(&fonts::Font2);
  D.setTextColor(D.color565(0x66, 0x66, 0x66));
  D.drawString("Tocar: Estado", 120, 204);
}

// ── Vista 4: Estado del sistema (modal desde Brillo) ──────────
void drawEstado() {
  D.fillScreen(TFT_BLACK);
  D.drawCircle(120, 120, 114, D.color565(0x1e, 0x29, 0x3b));

  D.setTextDatum(MC_DATUM);
  D.setFont(&fonts::FreeSansBold9pt7b);
  D.setTextColor(rgb(0x38BDF8));
  D.drawString("ESTADO", 120, 26);

  D.drawLine(50, 42, 190, 42, D.color565(0x22, 0x22, 0x22));

  int   batLocal, rssiLocal;
  bool  bleOk, tMmOk;
  float tMinL, tMaxL;
  portENTER_CRITICAL(&bleMux);
  batLocal  = batExt;
  rssiLocal = rssiExt;
  bleOk     = tempExtValido;
  tMmOk     = tempMinMaxVal;
  tMinL     = tempMin;
  tMaxL     = tempMax;
  portEXIT_CRITICAL(&bleMux);

  char buf[40];
  D.setFont(&fonts::Font2);

  // 1. Batería y señal del termómetro BLE
  D.setTextColor(rgb(0x94A3B8));
  D.drawString("Termometro IBS-TH2", 120, 56);
  if (batLocal >= 0) {
    if (bleOk) {
      snprintf(buf, sizeof(buf), "Bat: %d%%  (%d dBm)", batLocal, rssiLocal);
    } else {
      snprintf(buf, sizeof(buf), "Bat: %d%%  (Sin senal)", batLocal);
    }
    D.setTextColor(batLocal <= 20 ? rgb(0xE24B4A) : rgb(0xFAC775));
  } else {
    snprintf(buf, sizeof(buf), bleOk ? "Bat: --  (%d dBm)" : "Sin senal BLE", rssiLocal);
    D.setTextColor(D.color565(0x88, 0x88, 0x88));
  }
  D.drawString(buf, 120, 72);

  // 2. Temperatura mínima / máxima
  D.setTextColor(rgb(0x94A3B8));
  D.drawString("Temp Min / Max", 120, 94);
  if (tMmOk) {
    snprintf(buf, sizeof(buf), "%.1f C  /  %.1f C", tMinL, tMaxL);
    D.setTextColor(rgb(0x38BDF8));
  } else {
    snprintf(buf, sizeof(buf), "--.- C  /  --.- C");
    D.setTextColor(D.color565(0x88, 0x88, 0x88));
  }
  D.drawString(buf, 120, 110);

  // 3. Altitud mínima / máxima
  D.setTextColor(rgb(0x94A3B8));
  D.drawString("Altitud Min / Max", 120, 132);
  if (gpsDatos.altMinMaxVal) {
    snprintf(buf, sizeof(buf), "%.0f m  /  %.0f m", gpsDatos.altMin, gpsDatos.altMax);
    D.setTextColor(rgb(0x4ADE80));
  } else {
    snprintf(buf, sizeof(buf), "--- m  /  --- m");
    D.setTextColor(D.color565(0x88, 0x88, 0x88));
  }
  D.drawString(buf, 120, 148);

  // 4. GPS & BMV + Uptime
  if (bmvDatos.valido) {
    snprintf(buf, sizeof(buf), "Sats:%d  |  BMV:%.1fV", gpsDatos.satelites, bmvDatos.voltaje);
  } else {
    snprintf(buf, sizeof(buf), "Sats:%d  |  BMV:--", gpsDatos.satelites);
  }
  D.setTextColor(TFT_WHITE);
  D.drawString(buf, 120, 170);

  unsigned long seg = millis() / 1000UL;
  unsigned long hrs = seg / 3600UL;
  unsigned long min = (seg % 3600UL) / 60UL;
  unsigned long s   = seg % 60UL;
  snprintf(buf, sizeof(buf), "Activo: %02lu:%02lu:%02lu", hrs, min, s);
  D.setTextColor(rgb(0x94A3B8));
  D.drawString(buf, 120, 188);

  D.setTextColor(D.color565(0x66, 0x66, 0x66));
  D.drawString("Click dial: salir", 120, 210);
}

void render() {
  switch (vistaActual) {
    case 0: drawTemps();  break;
    case 1: drawGPS();    break;
    case 2: drawBMV();    break;
    case 3: drawBrillo(); break;
    case 4: drawEstado(); break;
  }
  D.pushSprite(0, 0);
  needsRedraw = false;
}

// ══════════════════════════════════════════════════════════════
//  Buzzer
// ══════════════════════════════════════════════════════════════
void alarmaBeep() {
  if (millis() - tBuzzer > 1200) {
    M5Dial.Speaker.tone(2200, 180);
    tBuzzer = millis();
  }
}

// ══════════════════════════════════════════════════════════════
//  SETUP
// ══════════════════════════════════════════════════════════════
long readEncoderDetents() {
  long raw = M5Dial.Encoder.read();
  return (raw >= 0) ? (raw / 4) : ((raw - 3) / 4);
}

void setup() {
  Serial.begin(115200);

  auto cfg = M5.config();
  M5Dial.begin(cfg, true, false);
  cargarConfigPersistente();
  aplicarBrillo(brilloPct);

  iniciarBleInkbird();

  D.setColorDepth(16);
  D.createSprite(240, 240);

  gpsSerial.begin(GPS_BAUD, SERIAL_8N1, GPS_RX_PIN, GPS_TX_PIN);
  bmvSerial.begin(BMV_BAUD, SERIAL_8N1, BMV_RX_PIN, BMV_TX_PIN);

  encoderPrev = readEncoderDetents();

  M5Dial.Speaker.tone(1000, 120); delay(150);
  M5Dial.Speaker.tone(1400, 120);

  render();
}

// ══════════════════════════════════════════════════════════════
//  LOOP
// ══════════════════════════════════════════════════════════════
void loop() {
  M5Dial.update();

  // ── GPS (solo marca redibujado si cambia algún dato) ─────────
  while (gpsSerial.available()) {
    if (gps.encode(gpsSerial.read())) {
      if (gps.altitude.isValid()) {
        float alt = gps.altitude.meters();
        if (!gpsDatos.altMinMaxVal) {
          gpsDatos.altMin = alt;
          gpsDatos.altMax = alt;
          gpsDatos.altMinMaxVal = true;
          if (vistaActual == 4) needsRedraw = true;
        } else {
          if (alt < gpsDatos.altMin) { gpsDatos.altMin = alt; if (vistaActual == 4) needsRedraw = true; }
          if (alt > gpsDatos.altMax) { gpsDatos.altMax = alt; if (vistaActual == 4) needsRedraw = true; }
        }
        if (!gpsDatos.valido || fabsf(alt - gpsDatos.altitud) >= 0.5f) {
          gpsDatos.altitud = alt;
          gpsDatos.valido  = true;
          altHistPush(alt);
          if (vistaActual == 1 || vistaActual == 4) needsRedraw = true;
        }
      }
      if (gps.course.isValid()) {
        float deg = gps.course.deg();
        if (fabsf(deg - gpsDatos.rumboGrad) >= 1.0f) {
          gpsDatos.rumboGrad = deg;
          if (vistaActual == 1) needsRedraw = true;
        }
      }
      if (gps.satellites.isValid()) {
        int sats = gps.satellites.value();
        if (sats != gpsDatos.satelites) {
          gpsDatos.satelites = sats;
          if (vistaActual == 1) needsRedraw = true;
        }
      }
    }
  }

  // ── BMV-700 ─────────────────────────────────────────────────
  if (leerBmv() && (vistaActual == 2 || vistaActual == 4)) {
    needsRedraw = true;
  }

  // ── Encoder: 1 paso por cada click físico (4 pulsos/detent) ─
  long enc = readEncoderDetents();
  long delta = enc - encoderPrev;
  if (delta != 0) {
    encoderPrev = enc;
    int paso = (delta > 0) ? 1 : -1;
    if (vistaActual == 3 && editandoBrillo) {
      aplicarBrillo(brilloPct + paso * BRILLO_PASO_PCT);
      needsRedraw = true;
    } else if (vistaActual != 4) {
      vistaActual = (vistaActual + paso + NUM_VISTAS) % NUM_VISTAS;
      guardarIntPersistente("vista", vistaActual);
      needsRedraw = true;
    }
  }

  // ── Toque pantalla en Brillo -> abre pantalla Estado ────────
  if (vistaActual == 3 && M5Dial.Touch.getDetail().wasClicked()) {
    guardarIntPersistente("brillo", brilloPct);
    editandoBrillo = false;
    vistaActual = 4;
    needsRedraw = true;
  }

  // ── Botón OK (dial): abrir/confirmar Brillo o salir de Estado
  bool clicked = M5Dial.BtnA.wasClicked();
  if (clicked) {
    if (anyAlarma() && !alarmaAck) {
      alarmaAck = true;
    } else if (vistaActual == 4) {
      vistaActual = vistaAnterior;
      needsRedraw = true;
    } else if (vistaActual == 3) {
      editandoBrillo = false;
      guardarIntPersistente("brillo", brilloPct);
      vistaActual = vistaAnterior;
      needsRedraw = true;
    } else {
      vistaAnterior = vistaActual;
      vistaActual = 3;
      editandoBrillo = true;
      needsRedraw = true;
    }
  }

  // ── Inkbird IBS-TH2 BLE no bloqueante ───────────────────────
  unsigned long now = millis();
  bool bleChanged = false;
  portENTER_CRITICAL(&bleMux);
  if (bleTempUpdated) {
    bleTempUpdated = false;
    bleChanged = true;
  }
  if (tempExtValido && (now - tUltimaTempExt > BLE_TIMEOUT_MS)) {
    tempExtValido = false;
    bleChanged = true;
  }
  portEXIT_CRITICAL(&bleMux);

  if (bleChanged) {
    if (vistaActual == 0 || vistaActual == 4) needsRedraw = true;
    if (anyAlarma()) alarmaAck = false;
  }

  if (vistaActual == 4 && (now - tEstadoRefresh >= 1000)) {
    tEstadoRefresh = now;
    needsRedraw = true;
  }

  if (pBLEScan && !pBLEScan->isScanning()) {
    pBLEScan->start(BLE_SCAN_SEC * 1000, false);
  }

  // ── Parpadeo visual riesgo de hielo (vista Temperatura) ─────
  bool blink = (now / 500) % 2 == 0;
  if (vistaActual == 0 && tempExtValido && tempExt <= ALARMA_HIELO_C) {
    if (blink != lastBlinkState) {
      lastBlinkState = blink;
      needsRedraw = true;
    }
  }

  // ── Buzzer alarma y parpadeo controlado solo si hay alarma ───
  if (anyAlarma()) {
    if (!alarmaAck) {
      alarmaBeep();
      if (enAlarmaBmv() && vistaActual != 2 && !editandoBrillo) {
        vistaActual = 2;
        needsRedraw = true;
      }
    }
    if (blink != lastBlinkState && vistaActual == 2) {
      lastBlinkState = blink;
      needsRedraw = true;
    }
  }

  if (needsRedraw) {
    render();
  }
}
