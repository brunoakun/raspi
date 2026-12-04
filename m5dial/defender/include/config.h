#pragma once

// ── Pines ──────────────────────────────────────────────────────
#define GPS_RX_PIN    15    // PORT.A G15 (amarillo) — recibe TX del GPS/BDS v1.1 (AT6668)
#define GPS_TX_PIN    13    // PORT.A G13 (blanco)   — envia RX al GPS/BDS v1.1 (AT6668)
#define BMV_RX_PIN     1    // PORT.B G1  — recibe TX del BMV-700
#define BMV_TX_PIN    -1    // no necesario (BMV solo transmite)

#define GPS_BAUD  115200    // M5Stack Unit GPS/BDS v1.1 (AT6668) usa 115200 bps por defecto
#define BMV_BAUD   19200

// ── Termometro BLE Inkbird IBS-TH2 ─────────────────────────────
// Deja INKBIRD_MAC vacio ("") para auto-detectar cualquier IBS-TH2 ("tps"/"sps"),
// o especifica su direccion MAC, ej: "49:22:05:17:40:84".
#define INKBIRD_MAC        "49:26:08:18:07:BC"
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

// ── Tiempos ────────────────────────────────────────────────────
#define REDIBUJADO_MS    200
#define ALT_HIST_MAX      60
