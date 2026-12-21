# Panduan Lengkap Samoto ILS6300 (Bridge 2-Pack + Monitor Energi)

Panduan khusus untuk instalasi **Samoto `ILS6300`** (`2-Pack Shoto SD-BA430`, total kapasitas `200 Ah`, input PV maksimal `245 V DC`).

## 1. Spesifikasi & Kebijakan Operasional `ILS6300`

| Parameter | Nilai Aktif `ILS6300` | Keterangan |
|---|---|---|
| **Baterai & Cascade** | `2× Shoto SD-BA430` (`200 Ah`) | `#1 RS485A ← XY-K485 #1`, `#1B→#2A`, Endloop `120 Ω` di `#2 RS485B` |
| **Limit 24/7 (`63H`)** | `CVL 53.6 V`, `DVL 46.0 V`, `CCL 60 A`, `DCL 100 A` | `30 A` charge / `50 A` discharge per pack |
| **Input PV MPPT** | Maks **`245 V DC`** | Di bawah batas `300 V DC` `PZEM-017` (tetap wajib hitung `Voc` dingin string) |
| **MQTT Bridge** | Client `shoto_ils6300_esp32`, prefix `shoto_bridge/ils6300` | `220` entitas MQTT Discovery pada `v3.6.0` (+ Display SOC OLED `0.96"` I2C `SDA21/SCL22`) |
| **MQTT Monitor Energi** | Client `samoto-energy-ils6300`, prefix `samoto_energy/ils6300` | `grid` (PLN `RX33/TX32`), `load` (Beban AC OUT `RX17/TX16`), `pv` (auto-scale shunt `200 A / 75 mV`), `console` (`v2.4.7` swap pin `PLN <> LOAD` + retry transien + audit `grid_load_gap` + default PV `RX18/TX19`) |

## 2. Komisioning ESP32 A (Bridge)

1. Rakit sesuai [ils6300-bridge.svg](diagrams/ils6300-bridge.svg).
2. Pastikan `ils6300/firmware/shoto_samoto_bridge_ils6300/secrets.h` sudah terisi Wi-Fi 2.4 GHz & Mosquitto.
3. *(Opsional)* Jika memakai modul **0.96-inch I2C OLED (`SSD1306 128×64`, `0x3C`)**, sambungkan `VCC → 3V3`, `GND → GND`, `SDA → GPIO21`, `SCL → GPIO22` (`OLED_SDA_PIN/OLED_SCL_PIN` di `config.h`) untuk menampilkan SOC baterai ukuran maksimal memenuhi seluruh layar (tetap aman no-op bila OLED tidak terpasang).
4. Buka [shoto_samoto_bridge_ils6300.ino](../firmware/shoto_samoto_bridge_ils6300/shoto_samoto_bridge_ils6300.ino) di Arduino IDE (`ESP32 Dev Module`, `DIO`, `40 MHz`, `115200`), lalu Upload. **Jangan jalankan dua ESP32 dengan profil `ils6300` bersamaan di broker.**
5. Di Serial Monitor `115200 baud`, cocokkan versi `v3.6.0`, profil `Inverter=ILS6300`, serta nilai `PollPacks=2` pada konfigurasi bawaan. `MaxChargeSOC` menampilkan batas aktif, dengan nilai awal `99%`. Lanjutkan uji dengan `status`, `diag`, `packs`, `cells`, `raw`.

## 3. Komisioning ESP32 B (Monitor Energi PV + PLN + Beban AC OUT)

1. Salin `energy_local.example.h` menjadi `energy_local.h` di folder `ils6300/firmware/samoto_energy_monitor_ils6300/` (biarkan kedua baris `#define ENERGY_SITE_*` tetap dikomentari; set `#define ENERGY_ENABLE_LOAD 1` bila meter beban AC OUT terpasang).
2. **PLN (`PZEM-004T V3.0`, tanpa BSS138 — wiring aktual pasca swap `v2.4.7`):** Hubungkan langsung `5V ↔ 5V`, `GND ↔ GND`, `RX PZEM ↔ GPIO32 (TX1 MUX)`, `TX PZEM ↔ GPIO33 (RX1 MUX)`, `SHUNT/CT ↔ L (PLN)`, `L ↔ +220 V`, dan `N ↔ −220 V` (AC `220 V` wajib aktif agar MCU ukur menyala). Lihat [ils6300-pzem-004t-pln.svg](diagrams/ils6300-pzem-004t-pln.svg).
3. **Beban Inverter AC OUT (`PZEM-004T V3.0 #2`, tanpa isolator / BSS138 — `UART1 MUX`):** Hubungkan langsung `5V ↔ 5V`, `GND ↔ GND`, `RX PZEM ↔ GPIO16 (TX1 MUX)`, `TX PZEM ↔ GPIO17 (RX1 MUX)`, `CT 100 A ↔ L (AC OUT)`, `L ↔ +220 V AC OUT`, dan `N ↔ −220 V AC OUT`. Firmware `v2.4.7` men-mux `UART1` via `Serial1.setPins()` bergantian dengan PLN sambil menahan pin TX idle (`32 / 16`) HIGH tanpa memutus USB `UART0`. Lihat [ils6300-pzem-004t-load.svg](diagrams/ils6300-pzem-004t-load.svg).
4. **PV (`PZEM-017` ↔ `XY-K485` ↔ `ESP32 B`):** `XY-K485` terhubung sesuai wiring aktual unit `ILS6300` (`ENERGY_PV_DE_PIN = -1`, default `ENERGY_PV_RX = 18`, `ENERGY_PV_TX = 19`; verifikasi dengan `pins`/`pv` dan gunakan `pvswap` bila terbalik), `VCC ↔ 3.3V/5V`, `GND ↔ GND`; sisi meter `PZEM-017` terhubung `A ↔ A+`, `B ↔ B−`, `5V ↔ +5V (adaptor eksternal)`, `GND ↔ −GND (adaptor eksternal)`, dan `SHUNT ↔ PV` sesuai standar PZEM-017. Lihat [ils6300-pzem-017-bench-xy-k485.svg](diagrams/ils6300-pzem-017-bench-xy-k485.svg). Untuk panel PV permanen, isi `ENERGY_PV_DESIGN_VOC_V` (`≤ 245`) dan gunakan RS485 terisolasi sesuai [ils6300-pzem-017-pv.svg](diagrams/ils6300-pzem-017-pv.svg).
5. Buka [samoto_energy_monitor_ils6300.ino](../firmware/samoto_energy_monitor_ils6300/samoto_energy_monitor_ils6300.ino), Upload via USB untuk instalasi awal (`v2.4.7` non-blocking Serial CLI, `UART1 MUX` `PLN RX33/TX32` & `LOAD RX17/TX16` dengan `1×` retry transien + `INPUT_PULLUP` switch, audit `[BALANCE]` & auto-scale shunt PV `200 A / 75 mV`, Serial Monitor HA, & polling `2 detik`), lalu buka Serial Monitor `115200 baud` (upload berikutnya bisa lewat **OTA** port jaringan `samoto-energy-ils6300 at <IP>` di Arduino IDE atau `espota.exe` / `pio`; isi `ENERGY_OTA_PASSWORD` di `energy_local.h` bila ingin proteksi sandi).
6. Jalankan CLI diagnosa: `help`, `pins`, `grid`, `gridswap`, `gridburst`, `load`, `loadpoll`, `loaddbg`, `loadswap`, `loadburst`, `pv`, `scan`, `diag`, `raw`.

## 4. Pemasangan di Home Assistant

1. Salin `ils6300/homeassistant/packages/samoto_energy_ils6300.yaml` ke `/config/packages/`, lalu pastikan `/config/configuration.yaml` memuat:
   ```yaml
   homeassistant:
     packages: !include_dir_named packages
   ```
   Jalankan **Developer Tools → YAML → Check configuration** lalu **Restart Home Assistant** penuh (tanpa langkah ini MQTT Discovery hanya memunculkan `Koneksi monitor: Connected` sementara seluruh parameter dashboard Energi tampil *Entity not found*).
2. Salin `automations_shoto_ils6300.yaml` & `scripts_shoto_ils6300.yaml` ke `/config/` dan tambahkan *named include* di `configuration.yaml`.
3. Pasang kartu HACS **`Power Flow Card Plus`** (`custom:power-flow-card-plus`), lalu buat 2 dashboard terpisah dari `shoto_ils6300_dashboard.yaml` (BMS) dan `samoto_energy_ils6300_dashboard.yaml` (Energi).
