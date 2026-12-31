#pragma once

// ── Brillo (10..100 %) ─────────────────────────────────────────
#define BRILLO_INICIAL_PCT  80
#define BRILLO_MIN_PCT      10
#define BRILLO_MAX_PCT     100
#define BRILLO_PASO_PCT     10

// ── RFID Admin ─────────────────────────────────────────────────
// Deja RFID_UID_ADMIN vacio ("") para aceptar cualquier tarjeta en maqueta FAKE,
// o indica un UID concreto en hex sin espacios, ej: "04A1B2C3".
#define RFID_UID_ADMIN      ""
#define RFID_TIMEOUT_MS  15000UL
