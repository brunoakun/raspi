#pragma once

#include <DallasTemperature.h>

// ── Pines ──────────────────────────────────────────────────────
#define PIN_ONEWIRE    2    // PORT.B G2 — DS18B20 bus 1-Wire (pull-up 4.7kOhm a 3.3V)
#define GPS_RX_PIN    15    // PORT.A G15 — recibe TX del NEO-8M
#define GPS_TX_PIN    13    // PORT.A G13 — envia al NEO-8M (opcional)
#define BMV_RX_PIN     1    // PORT.B G1  — recibe TX del BMV-700
#define BMV_TX_PIN    -1    // no necesario (BMV solo transmite)

#define GPS_BAUD    9600
#define BMV_BAUD   19200

// ── Direccion DS18B20 Exterior (sustituir por la direccion real) ─
// Al arrancar, el monitor serie imprime las direcciones detectadas en el bus 1-Wire.
#define DS18B20_ADDR_EXT {0x28, 0xAA, 0x11, 0x00, 0x00, 0x00, 0x00, 0x00}

// ── Umbrales alarma ────────────────────────────────────────────
#define ALARMA_HIELO_HABILITADA  0       // 0 = desactivada, 1 = activada
#define ALARMA_HIELO_C           3.0f    // temperatura exterior (C)
#define ALARMA_SOC_PCT          20.0f    // SOC bateria (%)

// ── Brillo inicial (10..100 %) ─────────────────────────────────
#define BRILLO_INICIAL_PCT      80
#define BRILLO_MIN_PCT          10
#define BRILLO_MAX_PCT         100
#define BRILLO_PASO_PCT         10

// ── Tiempos ────────────────────────────────────────────────────
#define LECTURA_DS_MS   2000
#define REDIBUJADO_MS    200
#define ALT_HIST_MAX      60
