# Panduan Lengkap Samoto IHF6200 (Bridge 3-Pack + Monitor Energi)

Panduan khusus untuk instalasi **Samoto `IHF6200`** (`Device Type: HPVINV02`, `Menu 05 = PYL`, `3-Pack Shoto SD-BA430`, total kapasitas `300 Ah`).

## 1. Spesifikasi & Kebijakan Operasional `IHF6200`

| Parameter | Nilai Aktif `IHF6200` | Keterangan |
|---|---|---|
| **Baterai & Cascade** | `3× Shoto SD-BA430` (`300 Ah`) | `#1 RS485A ← XY-K485 #1`, `#1B→#2A`, `#2B→#3A`, Endloop `120 Ω` di `#3 RS485B` |
| **Menu Inverter** | `Menu 05 = PYL` | Mengunci polling Pylontech V3.5 `63H → 61H → 62H` (`err=0`) |
| **Limit 24/7 (`63H`)** | `CVL 53.6 V`, `DVL 46.0 V`, `CCL 90 A`, `DCL 120 A` | `DCL` di-cap di `120 A` sesuai rating `IHF6200` |
| **Input PV MPPT** | Maks **`500 V DC`** (Vmp optimal `300–400 V DC`) | **Peringatan:** `PZEM-017` hanya berating maks **`300 V DC`**! |
| **MQTT Bridge** | Client `shoto_ihf6200_esp32`, prefix `shoto_bridge/ihf6200` | `220` entitas MQTT Discovery pada `v3.6.0` (+ Display SOC OLED `0.96"` I2C `SDA21/SCL22`) |
| **MQTT Monitor Energi** | Client `samoto-energy-ihf6200`, prefix `samoto_energy/ihf6200` | `grid` (PLN `RX33/TX32`), `load` (Beban AC OUT `RX17/TX16`), `pv` (auto-scale shunt `200 A / 75 mV`), `console` (`v2.4.7` swap pin `PLN <> LOAD` + retry transien + audit `grid_load_gap` + default PV `RX18/TX19`) |

## 2. Komisioning ESP32 A (Bridge)

1. Rakit sesuai [ihf6200-bridge.svg](diagrams/ihf6200-bridge.svg) (Samoto Pin 2=`A+`, Pin 1=`B−`; Shoto Pin 1=`A+`, Pin 2=`B−`).
2. Pastikan `ihf6200/firmware/shoto_samoto_bridge_ihf6200/secrets.h` sudah terisi Wi-Fi 2.4 GHz & Mosquitto.
3. *(Opsional)* Jika memakai modul **0.96-inch I2C OLED (`SSD1306 128×64`, `0x3C`)**, sambungkan `VCC → 3V3`, `GND → GND`, `SDA → GPIO21`, `SCL → GPIO22` (`OLED_SDA_PIN/OLED_SCL_PIN` di `config.h`) untuk menampilkan SOC baterai ukuran maksimal memenuhi seluruh layar (tetap aman no-op bila OLED tidak terpasang).
4. Buka [shoto_samoto_bridge_ihf6200.ino](../firmware/shoto_samoto_bridge_ihf6200/shoto_samoto_bridge_ihf6200.ino) di Arduino IDE (`ESP32 Dev Module`, `DIO`, `40 MHz`, `115200`), lalu Upload.
5. Di Serial Monitor `115200 baud`, cocokkan versi `v3.6.0`, profil `Inverter=IHF6200`, serta nilai `PollPacks=3` pada konfigurasi bawaan. `MaxChargeSOC` menampilkan batas aktif, dengan nilai awal `99%`. Lanjutkan uji dengan `status`, `diag`, `packs`, `cells`, `params all`. Pastikan `PYL_FULL` & `3/4 packs ONLINE`.

## 3. Komisioning ESP32 B (Monitor Energi PV + PLN + Beban AC OUT)

1. Salin `energy_local.example.h` menjadi `energy_local.h` di folder `ihf6200/firmware/samoto_energy_monitor_ihf6200/` (biarkan kedua baris `#define ENERGY_SITE_*` tetap dikomentari; set `#define ENERGY_ENABLE_LOAD 1` bila meter beban AC OUT terpasang).
2. **PLN (`PZEM-004T V3.0`, tanpa BSS138 — wiring aktual pasca swap `v2.4.7`):** Hubungkan langsung `5V ↔ 5V`, `GND ↔ GND`, `RX PZEM ↔ GPIO32 (TX1 MUX)`, `TX PZEM ↔ GPIO33 (RX1 MUX)`, `SHUNT/CT ↔ L (PLN)`, `L ↔ +220 V`, dan `N ↔ −220 V` (AC `220 V` wajib aktif agar MCU ukur menyala). Lihat [ihf6200-pzem-004t-pln.svg](diagrams/ihf6200-pzem-004t-pln.svg).
3. **Beban Inverter AC OUT (`PZEM-004T V3.0 #2`, tanpa isolator / BSS138 — `UART1 MUX`):** Hubungkan langsung `5V ↔ 5V`, `GND ↔ GND`, `RX PZEM ↔ GPIO16 (TX1 MUX)`, `TX PZEM ↔ GPIO17 (RX1 MUX)`, `CT 100 A ↔ L (AC OUT)`, `L ↔ +220 V AC OUT`, dan `N ↔ −220 V AC OUT`. Firmware `v2.4.7` men-mux `UART1` via `Serial1.setPins()` bergantian dengan PLN sambil menahan pin TX idle (`32 / 16`) HIGH tanpa memutus USB `UART0`. Lihat [ihf6200-pzem-004t-load.svg](diagrams/ihf6200-pzem-004t-load.svg).
4. **PV (`PZEM-017` ↔ `XY-K485` ↔ `ESP32 B`):** `XY-K485` terhubung **`RX ↔ GPIO19 (TX2)`**, **`TX ↔ GPIO18 (RX2)`**, `VCC ↔ 3.3V/5V`, `GND ↔ GND` (`ENERGY_PV_DE_PIN = -1`, `ENERGY_PV_RX = 18`, `ENERGY_PV_TX = 19`, selaras hasil uji live `ILS6300`); sisi meter `PZEM-017` terhubung `A ↔ A+`, `B ↔ B−`, `5V ↔ +5V (adaptor eksternal)`, `GND ↔ −GND (adaptor eksternal)`, dan `SHUNT ↔ PV` sesuai standar PZEM-017. Lihat [ihf6200-pzem-017-bench-xy-k485.svg](diagrams/ihf6200-pzem-017-bench-xy-k485.svg). Untuk panel PV permanen, verifikasi **`Voc` dingin `< 300 V DC`** dan pakai RS485 terisolasi sesuai [ihf6200-pzem-017-pv.svg](diagrams/ihf6200-pzem-017-pv.svg).
5. Buka [samoto_energy_monitor_ihf6200.ino](../firmware/samoto_energy_monitor_ihf6200/samoto_energy_monitor_ihf6200.ino), Upload via USB untuk instalasi awal (`v2.4.7` non-blocking Serial CLI, `UART1 MUX` `PLN RX33/TX32` & `LOAD RX17/TX16` dengan `1×` retry transien + `INPUT_PULLUP` switch, audit `[BALANCE]` & auto-scale shunt PV `200 A / 75 mV`, Serial Monitor HA, & polling `2 detik`), lalu buka Serial Monitor `115200 baud` (upload berikutnya bisa lewat **OTA** port jaringan `samoto-energy-ihf6200 at <IP>` di Arduino IDE atau `espota.exe` / `pio`; isi `ENERGY_OTA_PASSWORD` di `energy_local.h` bila ingin proteksi sandi).
6. Jalankan CLI diagnosa: `help`, `pins`, `grid`, `gridswap`, `gridburst`, `load`, `loadpoll`, `loaddbg`, `loadswap`, `loadburst`, `pv`, `scan`, `diag`, `raw`.

## 4. Pemasangan di Home Assistant

1. Salin `ihf6200/homeassistant/packages/samoto_energy_ihf6200.yaml` ke `/config/packages/`, lalu pastikan `/config/configuration.yaml` memuat:
   ```yaml
   homeassistant:
     packages: !include_dir_named packages
   ```
   Jalankan **Developer Tools → YAML → Check configuration** lalu **Restart Home Assistant** penuh (tanpa langkah ini MQTT Discovery hanya memunculkan `Koneksi monitor: Connected` sementara seluruh parameter dashboard Energi tampil *Entity not found*).
2. Salin `automations_shoto_ihf6200.yaml` & `scripts_shoto_ihf6200.yaml` ke `/config/` dan tambahkan *named include* di `configuration.yaml`.
3. Pasang kartu HACS **`Power Flow Card Plus`** (`custom:power-flow-card-plus`), lalu buat 2 dashboard terpisah dari `shoto_ihf6200_dashboard.yaml` (BMS) dan `samoto_energy_ihf6200_dashboard.yaml` (Energi).
