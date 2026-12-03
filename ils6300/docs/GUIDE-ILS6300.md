# Panduan Lengkap Samoto ILS6300 (Bridge 2-Pack + Monitor Energi)

Panduan khusus untuk instalasi **Samoto `ILS6300`** (`2-Pack Shoto SD-BA430`, total kapasitas `200 Ah`, input PV maksimal `245 V DC`).

## 1. Spesifikasi & Kebijakan Operasional `ILS6300`

| Parameter | Nilai Aktif `ILS6300` | Keterangan |
|---|---|---|
| **Baterai & Cascade** | `2× Shoto SD-BA430` (`200 Ah`) | `#1 RS485A ← XY-K485 #1`, `#1B→#2A`, Endloop `120 Ω` di `#2 RS485B` |
| **Limit 24/7 (`63H`)** | `CVL 53.6 V`, `DVL 46.0 V`, `CCL 60 A`, `DCL 100 A` | `30 A` charge / `50 A` discharge per pack |
| **Input PV MPPT** | Maks **`245 V DC`** | Di bawah batas `300 V DC` `PZEM-017` (tetap wajib hitung `Voc` dingin string) |
| **MQTT Bridge** | Client `shoto_ils6300_esp32`, prefix `shoto_bridge/ils6300` | `215` entitas MQTT Discovery pada `v3.4.0` |
| **MQTT Monitor Energi** | Client `samoto-energy-ils6300`, prefix `samoto_energy/ils6300` | `grid` (PLN), `pv` (PV), `load` (cadangan ditunda) |

## 2. Komisioning ESP32 A (Bridge)

1. Rakit sesuai [ils6300-bridge.svg](diagrams/ils6300-bridge.svg).
2. Pastikan `ils6300/firmware/shoto_samoto_bridge_ils6300/secrets.h` sudah terisi Wi-Fi 2.4 GHz & Mosquitto.
3. Buka [shoto_samoto_bridge_ils6300.ino](../firmware/shoto_samoto_bridge_ils6300/shoto_samoto_bridge_ils6300.ino) di Arduino IDE (`ESP32 Dev Module`, `DIO`, `40 MHz`, `115200`), lalu Upload. **Jangan jalankan dua ESP32 dengan profil `ils6300` bersamaan di broker.**
4. Di Serial Monitor `115200 baud`, cocokkan versi `v3.4.0`, profil `Inverter=ILS6300`, serta nilai `PollPacks=2` pada konfigurasi bawaan. `MaxChargeSOC` menampilkan batas aktif, dengan nilai awal `99%`. Lanjutkan uji dengan `status`, `diag`, `packs`, `cells`, `raw`.

## 3. Komisioning ESP32 B (Monitor Energi PV + PLN)

1. Salin `energy_local.example.h` menjadi `energy_local.h` di folder `ils6300/firmware/samoto_energy_monitor_ils6300/` (biarkan kedua baris `#define ENERGY_SITE_*` tetap dikomentari).
2. **PLN (`PZEM-004T V3.0`):** Hubungkan `GPIO17 (TX1)` / `GPIO16 (RX1)` ke header `RX/TX` PZEM-004T **melalui modul `BSS138` 4-ch Level Shifter (`3.3 V ↔ 5 V`)** dan pastikan terminal `L` & `N` mendapat **AC `220 V`**. Lihat [ils6300-pzem-004t-pln.svg](diagrams/ils6300-pzem-004t-pln.svg).
3. **PV (`PZEM-017`):** Untuk uji meja, pakai `1× XY-K485` (`GPIO26 TX`, `GPIO27 RX`, `ENERGY_PV_DE_PIN = -1`) dan **catu `5 V` eksternal (`>100 mA`)** di port RS485 PZEM-017. Lihat [ils6300-pzem-017-bench-xy-k485.svg](diagrams/ils6300-pzem-017-bench-xy-k485.svg). Untuk panel PV permanen, isi `ENERGY_PV_DESIGN_VOC_V` (`≤ 245`) dan gunakan RS485 terisolasi sesuai [ils6300-pzem-017-pv.svg](diagrams/ils6300-pzem-017-pv.svg).
4. Buka [samoto_energy_monitor_ils6300.ino](../firmware/samoto_energy_monitor_ils6300/samoto_energy_monitor_ils6300.ino), Upload, dan buka Serial Monitor `115200 baud`.
5. Jalankan CLI diagnosa: `help`, `pins`, `grid`, `pv`, `scan`, `diag`, `raw`.

## 4. Pemasangan di Home Assistant

1. Salin `ils6300/homeassistant/packages/samoto_energy_ils6300.yaml` ke `/config/packages/`.
2. Salin `automations_shoto_ils6300.yaml` & `scripts_shoto_ils6300.yaml` ke `/config/` dan tambahkan *named include* di `configuration.yaml`.
3. Buat 2 dashboard terpisah dari `shoto_ils6300_dashboard.yaml` (BMS) dan `samoto_energy_ils6300_dashboard.yaml` (Energi).
