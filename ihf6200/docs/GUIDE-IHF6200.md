# Panduan Lengkap Samoto IHF6200 (Bridge 3-Pack + Monitor Energi)

Panduan khusus untuk instalasi **Samoto `IHF6200`** (`Device Type: HPVINV02`, `Menu 05 = PYL`, `3-Pack Shoto SD-BA430`, total kapasitas `300 Ah`).

## 1. Spesifikasi & Kebijakan Operasional `IHF6200`

| Parameter | Nilai Aktif `IHF6200` | Keterangan |
|---|---|---|
| **Baterai & Cascade** | `3× Shoto SD-BA430` (`300 Ah`) | `#1 RS485A ← XY-K485 #1`, `#1B→#2A`, `#2B→#3A`, Endloop `120 Ω` di `#3 RS485B` |
| **Menu Inverter** | `Menu 05 = PYL` | Mengunci polling Pylontech V3.5 `63H → 61H → 62H` (`err=0`) |
| **Limit 24/7 (`63H`)** | `CVL 53.6 V`, `DVL 46.0 V`, `CCL 90 A`, `DCL 120 A` | `DCL` di-cap di `120 A` sesuai rating `IHF6200` |
| **Input PV MPPT** | Maks **`500 V DC`** (Vmp optimal `300–400 V DC`) | **Peringatan:** `PZEM-017` hanya berating maks **`300 V DC`**! |
| **MQTT Bridge** | Client `shoto_ihf6200_esp32`, prefix `shoto_bridge/ihf6200` | `215` entitas MQTT Discovery pada `v3.4.0` |
| **MQTT Monitor Energi** | Client `samoto-energy-ihf6200`, prefix `samoto_energy/ihf6200` | `grid` (PLN), `pv` (PV), `load` (cadangan ditunda) |

## 2. Komisioning ESP32 A (Bridge)

1. Rakit sesuai [ihf6200-bridge.svg](diagrams/ihf6200-bridge.svg) (Samoto Pin 2=`A+`, Pin 1=`B−`; Shoto Pin 1=`A+`, Pin 2=`B−`).
2. Pastikan `ihf6200/firmware/shoto_samoto_bridge_ihf6200/secrets.h` sudah terisi Wi-Fi 2.4 GHz & Mosquitto.
3. Buka [shoto_samoto_bridge_ihf6200.ino](../firmware/shoto_samoto_bridge_ihf6200/shoto_samoto_bridge_ihf6200.ino) di Arduino IDE (`ESP32 Dev Module`, `DIO`, `40 MHz`, `115200`), lalu Upload.
4. Di Serial Monitor `115200 baud`, cocokkan versi `v3.4.0`, profil `Inverter=IHF6200`, serta nilai `PollPacks=3` pada konfigurasi bawaan. `MaxChargeSOC` menampilkan batas aktif, dengan nilai awal `99%`. Lanjutkan uji dengan `status`, `diag`, `packs`, `cells`, `params all`. Pastikan `PYL_FULL` & `3/4 packs ONLINE`.

## 3. Komisioning ESP32 B (Monitor Energi PV + PLN)

1. Salin `energy_local.example.h` menjadi `energy_local.h` di folder `ihf6200/firmware/samoto_energy_monitor_ihf6200/` (biarkan kedua baris `#define ENERGY_SITE_*` tetap dikomentari).
2. **PLN (`PZEM-004T V3.0`):** Hubungkan `GPIO17 (TX1)` / `GPIO16 (RX1)` ke header `RX/TX` PZEM-004T **melalui modul `BSS138` 4-ch Level Shifter (`3.3 V ↔ 5 V`)** dan pastikan terminal `L` & `N` mendapat **AC `220 V`**. Lihat [ihf6200-pzem-004t-pln.svg](diagrams/ihf6200-pzem-004t-pln.svg).
3. **PV (`PZEM-017`):** Untuk uji meja, pakai `1× XY-K485` (`GPIO26 TX`, `GPIO27 RX`, `ENERGY_PV_DE_PIN = -1`) dan **catu `5 V` eksternal (`>100 mA`)** di port RS485 PZEM-017. Lihat [ihf6200-pzem-017-bench-xy-k485.svg](diagrams/ihf6200-pzem-017-bench-xy-k485.svg). Untuk panel PV permanen, verifikasi **`Voc` dingin `< 300 V DC`** dan pakai RS485 terisolasi sesuai [ihf6200-pzem-017-pv.svg](diagrams/ihf6200-pzem-017-pv.svg).
4. Buka [samoto_energy_monitor_ihf6200.ino](../firmware/samoto_energy_monitor_ihf6200/samoto_energy_monitor_ihf6200.ino), Upload, dan buka Serial Monitor `115200 baud`.
5. Jalankan CLI diagnosa: `help`, `pins`, `grid`, `pv`, `scan`, `diag`, `raw`.

## 4. Pemasangan di Home Assistant

1. Salin `ihf6200/homeassistant/packages/samoto_energy_ihf6200.yaml` ke `/config/packages/`.
2. Salin `automations_shoto_ihf6200.yaml` & `scripts_shoto_ihf6200.yaml` ke `/config/` dan tambahkan *named include* di `configuration.yaml`.
3. Buat 2 dashboard terpisah dari `shoto_ihf6200_dashboard.yaml` (BMS) dan `samoto_energy_ihf6200_dashboard.yaml` (Energi).
