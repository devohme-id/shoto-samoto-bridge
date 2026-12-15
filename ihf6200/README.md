# Samoto IHF6200 — Paket Lengkap (Bridge BMS + Monitor Energi + Home Assistant)

Folder ini berisi seluruh artefak khusus inverter **Samoto `IHF6200`** (`3-Pack Shoto SD-BA430`, `300 Ah`, `Menu 05 = PYL`, `CVL 53.6 V / DVL 46.0 V / CCL 90 A / DCL 120 A`).

## 1. Firmware Arduino IDE (`IHF6200`)

| Peran | Sketch | Topik MQTT |
|---|---|---|
| **ESP32 A — BMS Bridge** | [shoto_samoto_bridge_ihf6200.ino](firmware/shoto_samoto_bridge_ihf6200/shoto_samoto_bridge_ihf6200.ino) | `shoto_bridge/ihf6200` (`220` entitas HA pada `v3.6.0`, Serial Monitor CLI HA, + Display SOC OLED `0.96"` I2C `SDA21/SCL22`) |
| **ESP32 B — Monitor Energi** | [samoto_energy_monitor_ihf6200.ino](firmware/samoto_energy_monitor_ihf6200/samoto_energy_monitor_ihf6200.ino) | `samoto_energy/ihf6200/{status,grid,load,pv,console}` (`8` entitas Discovery + paket energi + beban AC OUT aktif `RX33/TX32` & PLN `RX17/TX16` + skala otomatis shunt PV `200 A / 75 mV` (`ENERGY_PV_SHUNT_AMPS`) terhadap register `0x0003` pada `v2.4.2`) |

Sketch bridge membaca firmware bersama melalui symlink. Pada konfigurasi bawaan, Serial Monitor menampilkan `Inverter=IHF6200`, `PollPacks=3` dan `MaxChargeSOC=99%` jika batas SOC belum pernah disetel.

> Kredensial lokal bridge memakai `secrets.h` di [firmware/shoto_samoto_bridge_ihf6200/](firmware/shoto_samoto_bridge_ihf6200/) sebagai file nyata (di luar Git). Konfigurasi lokal monitor energi disimpan di `firmware/samoto_energy_monitor_ihf6200/energy_local.h` (di luar Git).

## 2. Diagram Wiring Khusus `IHF6200`

- [Diagram Bridge 3-Pack Shoto ↔ IHF6200](docs/diagrams/ihf6200-bridge.svg)
- [Arsitektur Lengkap 2 ESP32 + Monitor Energi IHF6200](docs/diagrams/ihf6200-energy-monitor.svg)
- [Wiring PLN `PZEM-004T` via `BSS138` (`3.3V↔5V`)](docs/diagrams/ihf6200-pzem-004t-pln.svg)
- [Uji Meja PV `PZEM-017` via `1× XY-K485`](docs/diagrams/ihf6200-pzem-017-bench-xy-k485.svg)
- [Wiring Panel PV `PZEM-017` + Shunt `200 A / 75 mV` + RS485 Terisolasi](docs/diagrams/ihf6200-pzem-017-pv.svg)

## 3. Home Assistant & Laporan Insiden `IHF6200`

- **Panduan Lengkap:** [GUIDE-IHF6200.md](docs/GUIDE-IHF6200.md)
- **Dashboard BMS (4 View):** [shoto_ihf6200_dashboard.yaml](homeassistant/dashboards/shoto_ihf6200_dashboard.yaml)
- **Dashboard Energi & Paket YAML (3 View):** [samoto_energy_ihf6200_dashboard.yaml](homeassistant/dashboards/samoto_energy_ihf6200_dashboard.yaml) · [samoto_energy_ihf6200.yaml](homeassistant/packages/samoto_energy_ihf6200.yaml)
- **Otomasi & Script:** [automations_shoto_ihf6200.yaml](homeassistant/automations_shoto_ihf6200.yaml) · [scripts_shoto_ihf6200.yaml](homeassistant/scripts_shoto_ihf6200.yaml)
- **Screenshot Desktop:** [Langsung](docs/screenshots/samoto-energy-ihf6200-langsung.png) · [Energi](docs/screenshots/samoto-energy-ihf6200-energi.png)
- **Laporan Lapangan:** [ISSUE_REPORT_2026-11-24.md](docs/reports/ISSUE_REPORT_2026-11-24.md) · [ISSUE_REPORT_2026-11-27.md](docs/reports/ISSUE_REPORT_2026-11-27.md) · [ISSUE_REPORT_IHF6200_BANK_INHIBIT_NONE.md](docs/reports/ISSUE_REPORT_IHF6200_BANK_INHIBIT_NONE.md) · [ISSUE_REPORT_2026-12-01_TELEMETRY_FLAPPING.md](docs/reports/ISSUE_REPORT_2026-12-01_TELEMETRY_FLAPPING.md) *(Audit live flapping 3↔1 pack, drop 0 V & fix bridge `v3.2.0`)*
