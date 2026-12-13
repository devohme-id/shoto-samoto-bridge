#pragma once
/**
 * KONFIGURASI UTAMA BRIDGE SHOTO <-> SAMOTO IHF6200 / ILS6300
 * ============================================================
 * Ubah parameter di bawah ini sesuai hasil Fase A03 / B03 sebelum klik Upload.
 */

// 1. PILIH HARDWARE BOARD (aktifkan SALAH SATU saja):
#ifndef BOARD_WAVESHARE_S3
  #define BOARD_DIY_XY_K485    // Opsi A: ESP32 DevKit WROOM-32 + 2x XY-K485 (atau 2x Waveshare TTL-RS485 C)
#endif
// #define BOARD_WAVESHARE_S3  // Opsi B: aktifkan baris ini di Arduino IDE (PlatformIO set otomatis via -DBOARD_WAVESHARE_S3)

// 2. PROTOKOL SHOTO (hasil `python3 tools/serial_lab.py autodetect`):
//    Pilihan:
//      PROTO_AUTO         = Deteksi otomatis saat boot (aman, hanya perintah READ)
//      PROTO_MODBUS_V12   = Resmi Shoto BMS Modbus V1.2 (reg 0x0FFF..0x1025, default ID 38/39)
//      PROTO_TBD_BINARY   = TianBangda Binary 0x7C/0x7E (hasil RE TianBangda .exe, default ID 1/2)
//      PROTO_TBD_1363     = TianBangda YD/T 1363.3 ASCII (~26004642..., default Pack 1/2)
//      PROTO_SMARTLI_DCDC = Shoto SmartLi DC/DC Modbus (reg 0x0000/0x1030, default ID 1/2)
//    Terverifikasi live pada SD-BA430-15S: PROTO_TBD_BINARY @ 9600, PACK1_ADDR 1.
//    Untuk baterai tipe lain, ubah ke PROTO_AUTO atau ketik "scan" di Serial Monitor.
#define SHOTO_PROTOCOL   PROTO_TBD_BINARY
#define SHOTO_BAUD       9600

// 3. MODE MULTI-BATERAI DINAMIS 24/7 (IHF6200 aktual = 3 pack, ILS6300 aktual = 2 pack):
//    - DYNAMIC_PACK_DISCOVERY = true  -> ESP32 mendeteksi & memantau hot-plug/unplug pada slot aktual situs
//      (1..SITE_POLL_PACK_COUNT: 3 pack untuk IHF6200, 2 pack untuk ILS6300) tanpa polling sia-sia slot kosong,
//      lalu otomatis menyesuaikan kapasitas, CCL, DCL, serta 60H runtime tanpa perlu upload ulang firmware.
//    - FIXED_PACK_COUNT otomatis diset = SITE_POLL_PACK_COUNT bila DYNAMIC_PACK_DISCOVERY diubah ke false.
#ifndef DYNAMIC_PACK_DISCOVERY
  #define DYNAMIC_PACK_DISCOVERY true
#endif
#define MAX_SUPPORTED_PACKS      4     // Kapasitas slot internal & skema HA MQTT Discovery
#define PACK_OFFLINE_MISSES      3     // Unplug / offline terdeteksi setelah 3x siklus gagal berturut-turut (6 percobaan RS485 dengan retry) sebelum freshness timeout
#define DISCOVERY_INTERVAL_MS    3000UL // Interval probe 1 slot offline (round-robin) untuk hot-plug

#define PACK1_ADDR       1    // SD-BA430 TBD_BINARY = 1 (untuk PROTO_AUTO memindai 1, 2, 38, 39, 61, 214 otomatis)
#define PACK2_ADDR       2    // Pack #2 default = 2 (atau 39 untuk Modbus V1.2)
#define PACK3_ADDR       3    // Pack #3 default = 3
#define PACK4_ADDR       4    // Cadangan Pack #4 = 4

// 4. SISI INVERTER SAMOTO ILS3600 / IHF6200:
//    - MODE_MONITOR_ONLY  = ESP32 HANYA membaca baterai & MENGINTIP request Samoto (tidak membalas)
//    - MODE_BRIDGE_ACTIVE = ESP32 aktif menjawab Samoto memakai protokol Pylontech LV RS485
#define MODE_MONITOR_ONLY  0
#define MODE_BRIDGE_ACTIVE 1
#define BRIDGE_MODE        MODE_BRIDGE_ACTIVE
#define INVERTER_BAUD      9600

// 5. BATAS SAFETY 24/7 AWET (Otomatis menskalakan CCL/DCL mengikuti jumlah baterai online):
//    0 pack -> INHIBIT (0A / 0A)
//    1 pack -> CCL 45A (0.45C), DCL 80A (0.80C)  [bench / uji meja]
//    2 pack -> CCL 60A (30A/pack), DCL 100A (50A/pack) [ILS3600 24/7]
//    3 pack -> CCL 90A, DCL 120A (capped) [IHF6200 24/7]
//    4 pack -> CCL 90A, DCL 120A (capped) [ekspansi 4 pack]
#define POLICY_USER_APPROVED   true
#define POLICY_CVL_MAX_V       53.2f   // 15S LFP sweet spot anti-runner (3.547 V/sel) -> penuh 100% tanpa memicu 3650 mV & MOSFET cut-off
#define POLICY_DVL_MIN_V       46.0f   // 3.067 V/sel -> batas cut-off discharge aman 15S LFP
#define POLICY_CCL_1PACK_A     45.0f   // 0.45C saat hanya 1x 100Ah online
#define POLICY_DCL_1PACK_A     80.0f   // 0.80C saat hanya 1x 100Ah online
#define POLICY_CCL_PER_PACK_A  30.0f   // 0.30C/pack saat >= 2 baterai paralel online -> dingin & awet
#define POLICY_DCL_PER_PACK_A  50.0f   // 0.50C/pack saat >= 2 baterai paralel online
#define POLICY_CCL_BANK_MAX_A  90.0f   // Plafon arus charge bank (aman 24/7 untuk IHF6200 & 3-4 pack)
#define POLICY_DCL_BANK_MAX_A  120.0f  // Plafon arus discharge bank (sesuai rating IHF6200 6.2kW / 120A; hindari 150A/200A di 63H)
#define POLICY_MAX_DELTA_V     1.0f    // Selisih tegangan maks antar baterai paralel (V)
#define POLICY_FRESHNESS_MS    16000UL // Margin freshness > worst-case miss multi-pack (3x siklus + eviksi per-pack < 14.5s), fail-closed bila macet > 16 detik
#define POLL_INTERVAL_MS       1500UL  // Interval baca Shoto online setiap 1.5 detik
#define AUTO_LOG_CELLS         true    // Tampilkan rincian tegangan 15 sel + dV tiap 5 detik di Serial Monitor

// 6. INTEGRASI HOME ASSISTANT (MQTT + Wi-Fi + NVS):
//    - ENABLE_HA_MQTT = 0 -> Mode bench/offline murni (tidak butuh PubSubClient/secrets.h)
//    - ENABLE_HA_MQTT = 1 -> Aktifkan task non-blocking ha_mqtt_task (Core 0, prio 1)
//
//    Folder sketch ini sudah memuat salinan kode bridge sendiri; profil dipilih
//    oleh makro SITE_PROFILE_* di file .ino model. Default IHF6200 hanya jaring pengaman.
#if !defined(SITE_PROFILE_IHF6200) && !defined(SITE_PROFILE_ILS6300)
  #define SITE_PROFILE_IHF6200
#endif
#if defined(SITE_PROFILE_IHF6200) && defined(SITE_PROFILE_ILS6300)
  #error "Conflicting Samoto inverter profiles. Use the matching IHF6200 or ILS6300 sketch and build flags."
#endif

#ifndef ENABLE_HA_MQTT
  #define ENABLE_HA_MQTT             1
#endif
#ifndef SITE_PROFILE_ILS6300
  #ifndef SITE_POLL_PACK_COUNT
    #define SITE_POLL_PACK_COUNT     3     // Jumlah pack baterai aktual IHF6200 (addr 1..3; tidak pernah poll Pack 4)
  #endif
  #ifndef HA_DEVICE_ID
    #define HA_DEVICE_ID             "shoto_ihf6200"
  #endif
  #ifndef HA_SITE_NAME
    #define HA_SITE_NAME             "PLTS Samoto IHF6200"
  #endif
  #ifndef MQTT_TOPIC_PREFIX
    #define MQTT_TOPIC_PREFIX        "shoto_bridge/ihf6200"
  #endif
#else
  #ifndef SITE_POLL_PACK_COUNT
    #define SITE_POLL_PACK_COUNT     2     // Jumlah pack baterai aktual ILS6300 (addr 1..2; tidak pernah poll Pack 3..4)
  #endif
  #ifndef HA_DEVICE_ID
    #define HA_DEVICE_ID             "shoto_ils6300"
  #endif
  #ifndef HA_SITE_NAME
    #define HA_SITE_NAME             "PLTS Samoto ILS6300"
  #endif
  #ifndef MQTT_TOPIC_PREFIX
    #define MQTT_TOPIC_PREFIX        "shoto_bridge/ils6300"
  #endif
#endif
#ifndef FIXED_PACK_COUNT
  #define FIXED_PACK_COUNT           SITE_POLL_PACK_COUNT
#endif
#ifndef HA_TELEMETRY_INTERVAL_MS
  #define HA_TELEMETRY_INTERVAL_MS   3000UL
#endif
#ifndef HA_CELLS_INTERVAL_MS
  #define HA_CELLS_INTERVAL_MS       5000UL
#endif
#ifndef HA_MAINT_UNLOCK_TIMEOUT_MS
  #define HA_MAINT_UNLOCK_TIMEOUT_MS 300000UL
#endif

// 7. DISPLAY OLED 0.96" I2C (SSD1306 128x64, SOC Baterai Ukuran Maksimal):
//    - ENABLE_OLED_SOC = 1 -> Tampilkan persentase SOC baterai ukuran penuh (aman & no-op bila OLED tidak terpasang)
#ifndef ENABLE_OLED_SOC
  #define ENABLE_OLED_SOC            1
#endif
#ifndef OLED_I2C_ADDR
  #define OLED_I2C_ADDR              0x3C
#endif
#ifndef OLED_REFRESH_MS
  #define OLED_REFRESH_MS            500UL
#endif

// -------------------- Pemetaan Pin Hardware (otomatis) --------------------
#ifdef BOARD_WAVESHARE_S3
  #define BAT_UART_NUM       1
  #define BAT_TX_PIN         17
  #define BAT_RX_PIN         18
  #define BAT_DE_PIN         21   // Hardware direction control RS485 onboard Waveshare S3
  #define INV_UART_NUM       2
  #define INV_TX_PIN         1    // SH1.0 eksternal (auto-direction, tanpa DE/RE)
  #define INV_RX_PIN         2
  #define INV_DE_PIN         -1
  #ifndef OLED_SDA_PIN
    #define OLED_SDA_PIN     8
  #endif
  #ifndef OLED_SCL_PIN
    #define OLED_SCL_PIN     9
  #endif
#else
  // Default: ESP32 DevKit WROOM-32 + 2x XY-K485 (atau 2x Waveshare TTL-RS485 (C))
  #define BAT_UART_NUM       2
  #define BAT_TX_PIN         17
  #define BAT_RX_PIN         16
  #define BAT_DE_PIN         -1   // XY-K485 auto-direction, tidak pakai pin DIR
  #define INV_UART_NUM       1
  #define INV_TX_PIN         26
  #define INV_RX_PIN         27
  #define INV_DE_PIN         -1
  #ifndef OLED_SDA_PIN
    #define OLED_SDA_PIN     21   // Hardware I2C SDA standar ESP32 WROOM-32
  #endif
  #ifndef OLED_SCL_PIN
    #define OLED_SCL_PIN     22   // Hardware I2C SCL standar ESP32 WROOM-32
  #endif
#endif
