#pragma once

// Sketch bernama per inverter dan PlatformIO sudah memilih profil.
// Aktifkan satu macro hanya saat memakai sketch umum di Arduino IDE.
// #define ENERGY_SITE_IHF6200
// #define ENERGY_SITE_ILS6300

#define ENERGY_WIFI_SSID ""
#define ENERGY_WIFI_PASSWORD ""
#define ENERGY_MQTT_HOST ""
#define ENERGY_MQTT_PORT 1883
#define ENERGY_MQTT_USER ""
#define ENERGY_MQTT_PASSWORD ""

// Meter beban AC OUT (PZEM-004T tanpa isolator/BSS138 di RX=GPIO33, TX=GPIO32) aktif secara default.
// PLN: RX=GPIO17, TX=GPIO16. Mulai komisioning PLN & PV dari 0 terlebih dahulu bila meter belum terpasang.
#ifndef ENERGY_ENABLE_GRID
#define ENERGY_ENABLE_GRID 0
#endif
#ifndef ENERGY_ENABLE_LOAD
#define ENERGY_ENABLE_LOAD 1
#endif

// Isi Voc desain maksimum pada suhu terendah setelah instalasi disetujui teknisi.
#ifndef ENERGY_ENABLE_PV
#define ENERGY_ENABLE_PV 0
#endif
#ifndef ENERGY_PV_DESIGN_VOC_V
#define ENERGY_PV_DESIGN_VOC_V 0
#endif

// Masing-masing UART/RS485 hanya memiliki satu meter.
#define ENERGY_GRID_ADDR 0xF8
#define ENERGY_LOAD_ADDR 0xF8
#define ENERGY_PV_ADDR 0xF8

// Kapasitas shunt fisik PZEM-017 (50, 100, 200, atau 300 A / 75 mV).
// Default 200 A (300 V); firmware menskalakan otomatis terhadap register 0x0003 PZEM-017.
#ifndef ENERGY_PV_SHUNT_AMPS
#define ENERGY_PV_SHUNT_AMPS 200
#endif

// Auto-retry cepat (0..3) saat 1 frame PZEM-004T gagal sesaat agar HA tidak berkedip Unavailable.
#ifndef ENERGY_AC_TRANSIENT_RETRIES
#define ENERGY_AC_TRANSIENT_RETRIES 1
#endif

// Opsional: koreksi gain CT PZEM-004T PLN / Beban (0.80..1.20; default 1.0f = nilai mentah).
#ifndef ENERGY_GRID_CT_SCALE
#define ENERGY_GRID_CT_SCALE 1.0f
#endif
#ifndef ENERGY_LOAD_CT_SCALE
#define ENERGY_LOAD_CT_SCALE 1.0f
#endif

// Default -1 untuk XY-K485 auto-direction (seperti bridge). Set 23 jika memakai transceiver manual DE+/RE.
#ifndef ENERGY_PV_DE_PIN
#define ENERGY_PV_DE_PIN -1
#endif

// OTA LAN-only via Arduino IDE (Network Port) atau PlatformIO (espota).
// Default aktif saat Wi-Fi tersambung; isi password agar upload OTA terproteksi.
#ifndef ENERGY_ENABLE_OTA
#define ENERGY_ENABLE_OTA 1
#endif
#ifndef ENERGY_OTA_PORT
#define ENERGY_OTA_PORT 3232
#endif
#ifndef ENERGY_OTA_PASSWORD
#define ENERGY_OTA_PASSWORD ""
#endif

// Set 1 untuk debug PZEM di Serial Monitor (115200 baud) tanpa Wi-Fi/MQTT/HA.
// Catatan: Serial CLI (help, status, diag, grid, load, loadpoll, loaddbg, pv, scan, raw, pins) tetap aktif pada mode 0 maupun 1.
// #define ENERGY_DEBUG_SERIAL_ONLY 1
