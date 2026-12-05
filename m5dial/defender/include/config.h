#pragma once

// ── Pines ──────────────────────────────────────────────────────
#define GPS_RX_PIN    15    // PORT.A G15 (amarillo) — recibe TX del GPS/BDS v1.1 (AT6668)
#define GPS_TX_PIN    13    // PORT.A G13 (blanco)   — envia RX al GPS/BDS v1.1 (AT6668)
#define BMV_RX_PIN     1    // PORT.B G1  — recibe TX del BMV-700
#define BMV_TX_PIN    -1    // no necesario (BMV solo transmite)

#define GPS_BAUD  115200    // M5Stack Unit GPS/BDS v1.1 (AT6668) usa 115200 bps por defecto
#define BMV_BAUD   19200

// ── Termometros BLE Inkbird IBS-TH2 ────────────────────────────
// Exterior (MAC fija) y Nevera (deja INKBIRD_NEV_MAC vacio "" para auto-detectar el 2o sensor).
#define INKBIRD_MAC        "49:26:08:18:07:BC"
#define INKBIRD_NEV_MAC    ""
#define BLE_SCAN_SEC        5
#define BLE_TIMEOUT_MS  60000UL

// ── Umbrales alarma ────────────────────────────────────────────
#define ALARMA_HIELO_HABILITADA  0       // 0 = desactivada, 1 = activada
#define ALARMA_HIELO_C           3.0f    // temperatura exterior (C)
#define ALARMA_SOC_PCT          20.0f    // SOC bateria (%)uu

// ── Brillo inicial (10..100 %) ─────────────────────────────────
#define BRILLO_INICIAL_PCT      80
#define BRILLO_MIN_PCT          10
#define BRILLO_MAX_PCT         100
#define BRILLO_PASO_PCT         10

// ── Tiempos y filtros GPS ──────────────────────────────────────
#define REDIBUJADO_MS         200
#define ALT_HIST_MAX           60
#define GPS_MIN_SATS            5       // satelites mínimos para actualizar altitud
#define GPS_MAX_HDOP         3.5f       // HDOP máximo aceptable
#define GPS_MIN_SPEED_KMH    3.0f       // velocidad mínima para registrar perfil de altura
#define ALT_HIST_INTERVAL_MS 10000UL    // intervalo entre puntos del perfil en movimiento (ms)
#define ALT_HIST_MIN_DELTA_M 3.0f       // cambio mínimo de altura (m) para forzar punto nuevo
