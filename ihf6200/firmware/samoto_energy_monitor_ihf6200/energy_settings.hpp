#pragma once
#include <cstdint>

#if __has_include("energy_local.h")
#include "energy_local.h"
#else
#include "energy_local.example.h"
#endif

// Konfigurasi lokal dari versi sebelumnya belum memiliki sakelar meter AC.
#ifndef ENERGY_ENABLE_GRID
#define ENERGY_ENABLE_GRID 0
#endif
#ifndef ENERGY_ENABLE_LOAD
#define ENERGY_ENABLE_LOAD 1
#endif
#ifndef ENERGY_DEBUG_SERIAL_ONLY
#define ENERGY_DEBUG_SERIAL_ONLY 0
#endif
#ifndef ENERGY_ENABLE_OTA
#define ENERGY_ENABLE_OTA 1
#endif
#ifndef ENERGY_OTA_PORT
#define ENERGY_OTA_PORT 3232
#endif
#ifndef ENERGY_OTA_PASSWORD
#define ENERGY_OTA_PASSWORD ""
#endif

#if defined(ENERGY_SITE_IHF6200) && defined(ENERGY_SITE_ILS6300)
#error "Both ENERGY_SITE profiles are active. With a named sketch or PlatformIO, leave both ENERGY_SITE lines commented in energy_local.h."
#elif !defined(ENERGY_SITE_IHF6200) && !defined(ENERGY_SITE_ILS6300)
#error "No ENERGY_SITE profile selected. In Arduino IDE, open samoto_energy_monitor_ihf6200.ino or samoto_energy_monitor_ils6300.ino."
#elif defined(ENERGY_SITE_IHF6200)
#include "profiles/ihf6200.h"
#else
#include "profiles/ils6300.h"
#endif

static_assert(ENERGY_ENABLE_GRID == 0 || ENERGY_ENABLE_GRID == 1, "ENERGY_ENABLE_GRID must be 0 or 1");
static_assert(ENERGY_ENABLE_PV == 0 || ENERGY_ENABLE_PV == 1, "ENERGY_ENABLE_PV must be 0 or 1");
static_assert(ENERGY_ENABLE_LOAD == 0 || ENERGY_ENABLE_LOAD == 1, "ENERGY_ENABLE_LOAD must be 0 or 1");
static_assert(ENERGY_DEBUG_SERIAL_ONLY == 0 || ENERGY_DEBUG_SERIAL_ONLY == 1, "ENERGY_DEBUG_SERIAL_ONLY must be 0 or 1");
static_assert(ENERGY_ENABLE_OTA == 0 || ENERGY_ENABLE_OTA == 1, "ENERGY_ENABLE_OTA must be 0 or 1");
static_assert(ENERGY_OTA_PORT >= 1 && ENERGY_OTA_PORT <= 65535, "ENERGY_OTA_PORT must be a valid TCP port");
static_assert(!ENERGY_ENABLE_PV ||
              (ENERGY_PV_DESIGN_VOC_V > 0 && ENERGY_PV_DESIGN_VOC_V < 300 &&
               ENERGY_PV_DESIGN_VOC_V <= kInverterPvMaxV),
              "PV requires verified design Voc below PZEM-017 300 V and within inverter rating");
static_assert(ENERGY_GRID_ADDR >= 1 && ENERGY_GRID_ADDR <= 0xF8 &&
              ENERGY_LOAD_ADDR >= 1 && ENERGY_LOAD_ADDR <= 0xF8 &&
              ENERGY_PV_ADDR >= 1 && ENERGY_PV_ADDR <= 0xF8,
              "PZEM address must be a unicast address or the single-meter general address");

// PLN PZEM-004T tanpa BSS138 (wiring aktual: 5V<->5V, GND<->GND, PZEM TX<->GPIO17 (RX1), PZEM RX<->GPIO16 (TX1))
#ifndef ENERGY_GRID_RX
#define ENERGY_GRID_RX 17
#endif
#ifndef ENERGY_GRID_TX
#define ENERGY_GRID_TX 16
#endif
// Default pin PV per model diambil dari profiles/<site>.h (wiring aktual tiap unit berbeda).
#ifndef ENERGY_PV_RX
#define ENERGY_PV_RX kDefaultPvRx
#endif
#ifndef ENERGY_PV_TX
#define ENERGY_PV_TX kDefaultPvTx
#endif
// Default -1 = XY-K485 auto-direction (GPIO23 bebas); set 23 untuk transceiver manual DE + /RE.
#ifndef ENERGY_PV_DE_PIN
#define ENERGY_PV_DE_PIN -1
#endif
// Kapasitas shunt fisik PV (50, 100, 200, atau 300 A / 75 mV). Default 200 A sesuai hardware terpasang.
// Jika register shunt internal PZEM-017 (0x0003) masih berbeda (mis. 100 A default), I/W/Wh diskalakan otomatis.
#ifndef ENERGY_PV_SHUNT_AMPS
#define ENERGY_PV_SHUNT_AMPS 200
#endif
// Beban AC OUT PZEM-004T tanpa isolator / BSS138 (5V<->5V, GND<->GND, PZEM TX<->GPIO33 (RX1), PZEM RX<->GPIO32 (TX1))
#ifndef ENERGY_LOAD_RX
#define ENERGY_LOAD_RX 33
#endif
#ifndef ENERGY_LOAD_TX
#define ENERGY_LOAD_TX 32
#endif
#ifndef ENERGY_REPLY_TIMEOUT_MS
#define ENERGY_REPLY_TIMEOUT_MS 600
#endif
#ifndef ENERGY_POLL_MS
#define ENERGY_POLL_MS 2000
#endif
#ifndef ENERGY_HEALTH_LOG_MS
#define ENERGY_HEALTH_LOG_MS 30000
#endif
// Jumlah auto-retry cepat (non-blocking) saat 1 frame PZEM-004T gagal sesaat (mis. noise UART1 MUX / switching relay).
#ifndef ENERGY_AC_TRANSIENT_RETRIES
#define ENERGY_AC_TRANSIENT_RETRIES 1
#endif
// Faktor kalibrasi gain CT opsional (default 1.0f = nilai mentah PZEM-004T tanpa ubahan).
#ifndef ENERGY_GRID_CT_SCALE
#define ENERGY_GRID_CT_SCALE 1.0f
#endif
#ifndef ENERGY_LOAD_CT_SCALE
#define ENERGY_LOAD_CT_SCALE 1.0f
#endif

constexpr int8_t kGridRx = ENERGY_GRID_RX;
constexpr int8_t kGridTx = ENERGY_GRID_TX;
constexpr int8_t kPvRx = ENERGY_PV_RX;
constexpr int8_t kPvTx = ENERGY_PV_TX;
constexpr int8_t kPvDirection = ENERGY_PV_DE_PIN;
constexpr uint16_t kPvShuntAmps = ENERGY_PV_SHUNT_AMPS;
constexpr int8_t kLoadRx = ENERGY_LOAD_RX;
constexpr int8_t kLoadTx = ENERGY_LOAD_TX;
constexpr uint32_t kReplyTimeoutMsCfg = ENERGY_REPLY_TIMEOUT_MS;
constexpr uint32_t kPollMsCfg = ENERGY_POLL_MS;
constexpr uint32_t kHealthLogMsCfg = ENERGY_HEALTH_LOG_MS;
constexpr uint8_t kAcTransientRetries = ENERGY_AC_TRANSIENT_RETRIES;
constexpr float kGridCtScale = ENERGY_GRID_CT_SCALE;
constexpr float kLoadCtScale = ENERGY_LOAD_CT_SCALE;

static_assert(kReplyTimeoutMsCfg >= 100 && kReplyTimeoutMsCfg <= 2000,
              "ENERGY_REPLY_TIMEOUT_MS must be between 100 and 2000 ms");
static_assert(kPollMsCfg >= 1000 && kPollMsCfg <= 60000,
              "ENERGY_POLL_MS must be between 1000 and 60000 ms");
static_assert(kHealthLogMsCfg >= 5000 && kHealthLogMsCfg <= 300000,
              "ENERGY_HEALTH_LOG_MS must be between 5000 and 300000 ms");
static_assert(kAcTransientRetries <= 3,
              "ENERGY_AC_TRANSIENT_RETRIES must be between 0 and 3");
static_assert(kGridCtScale >= 0.80f && kGridCtScale <= 1.20f &&
              kLoadCtScale >= 0.80f && kLoadCtScale <= 1.20f,
              "ENERGY_GRID_CT_SCALE and ENERGY_LOAD_CT_SCALE must be between 0.80 and 1.20");
static_assert(kPvDirection < 0 || (kPvDirection != kPvRx && kPvDirection != kPvTx),
              "ENERGY_PV_DE_PIN must not overlap PV RX/TX");
static_assert(kPvShuntAmps == 50 || kPvShuntAmps == 100 ||
              kPvShuntAmps == 200 || kPvShuntAmps == 300,
              "ENERGY_PV_SHUNT_AMPS must match standard PZEM-017 shunt ratings (50, 100, 200, or 300 A)");
static_assert(!(ENERGY_ENABLE_GRID && ENERGY_ENABLE_PV) ||
              (kGridRx != kPvRx && kGridRx != kPvTx && kGridTx != kPvRx && kGridTx != kPvTx &&
               (kPvDirection < 0 || (kPvDirection != kGridRx && kPvDirection != kGridTx))),
              "Grid and PV UART/DE pins must not overlap when both are enabled");
static_assert(kGridRx != kGridTx && kGridRx >= 0 && kGridRx <= 39 && kGridTx >= 0 && kGridTx <= 33,
              "GRID RX/TX must be valid distinct ESP32 GPIOs (TX cannot use input-only GPIO34..39)");
static_assert(kLoadRx != kLoadTx && kLoadRx >= 0 && kLoadRx <= 39 && kLoadTx >= 0 && kLoadTx <= 33,
              "LOAD RX/TX must be valid distinct ESP32 GPIOs (TX cannot use input-only GPIO34..39)");
static_assert(!(ENERGY_ENABLE_LOAD && ENERGY_ENABLE_GRID) ||
              (kLoadRx != kGridRx && kLoadRx != kGridTx && kLoadTx != kGridRx && kLoadTx != kGridTx),
              "Load and Grid UART pins must not overlap when both are enabled");
static_assert(!(ENERGY_ENABLE_LOAD && ENERGY_ENABLE_PV) ||
              (kLoadRx != kPvRx && kLoadRx != kPvTx && kLoadTx != kPvRx && kLoadTx != kPvTx &&
               (kPvDirection < 0 || (kPvDirection != kLoadRx && kPvDirection != kLoadTx))),
              "Load and PV UART/DE pins must not overlap when both are enabled");
