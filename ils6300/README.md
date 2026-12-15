# Samoto ILS6300 — Paket Lengkap (Bridge BMS + Monitor Energi + Home Assistant)

Folder ini berisi seluruh artefak khusus inverter **Samoto `ILS6300`** (`2-Pack Shoto SD-BA430`, `200 Ah`, `CVL 53.6 V / DVL 46.0 V / CCL 60 A / DCL 100 A`, input PV maks `245 V DC`).

## 1. Firmware Arduino IDE (`ILS6300`)

| Peran | Sketch | Topik MQTT |
|---|---|---|
| **ESP32 A — BMS Bridge** | [shoto_samoto_bridge_ils6300.ino](firmware/shoto_samoto_bridge_ils6300/shoto_samoto_bridge_ils6300.ino) | `shoto_bridge/ils6300` (`220` entitas HA pada `v3.6.0`, Serial Monitor CLI HA, + Display SOC OLED `0.96"` I2C `SDA21/SCL22`) |
| **ESP32 B — Monitor Energi** | [samoto_energy_monitor_ils6300.ino](firmware/samoto_energy_monitor_ils6300/samoto_energy_monitor_ils6300.ino) | `samoto_energy/ils6300/{status,grid,load,pv,console}` (`8` entitas Discovery + paket energi + beban AC OUT aktif `RX33/TX32` & PLN `RX17/TX16` + skala otomatis shunt PV `200 A / 75 mV` (`ENERGY_PV_SHUNT_AMPS`) terhadap register `0x0003` pada `v2.4.2`) |

Sketch bridge membaca firmware bersama melalui symlink. Pada konfigurasi bawaan, Serial Monitor menampilkan `Inverter=ILS6300`, `PollPacks=2` dan `MaxChargeSOC=99%` jika batas SOC belum pernah disetel.

> Kredensial lokal bridge memakai `secrets.h` di [firmware/shoto_samoto_bridge_ils6300/](firmware/shoto_samoto_bridge_ils6300/) sebagai file nyata (di luar Git). Konfigurasi lokal monitor energi disimpan di `firmware/samoto_energy_monitor_ils6300/energy_local.h` (di luar Git).

## 2. Diagram Wiring Khusus `ILS6300`

- [Diagram Bridge 2-Pack Shoto ↔ ILS6300](docs/diagrams/ils6300-bridge.svg)
- [Arsitektur Lengkap 2 ESP32 + Monitor Energi ILS6300](docs/diagrams/ils6300-energy-monitor.svg)
- [Wiring PLN `PZEM-004T` via `BSS138` (`3.3V↔5V`)](docs/diagrams/ils6300-pzem-004t-pln.svg)
- [Uji Meja PV `PZEM-017` via `1× XY-K485`](docs/diagrams/ils6300-pzem-017-bench-xy-k485.svg)
- [Wiring Panel PV `PZEM-017` + Shunt `200 A / 75 mV` + RS485 Terisolasi](docs/diagrams/ils6300-pzem-017-pv.svg)

## 3. Home Assistant `ILS6300`

- **Panduan Lengkap:** [GUIDE-ILS6300.md](docs/GUIDE-ILS6300.md)
- **Dashboard BMS (4 View):** [shoto_ils6300_dashboard.yaml](homeassistant/dashboards/shoto_ils6300_dashboard.yaml)
- **Dashboard Energi & Paket YAML (3 View):** [samoto_energy_ils6300_dashboard.yaml](homeassistant/dashboards/samoto_energy_ils6300_dashboard.yaml) · [samoto_energy_ils6300.yaml](homeassistant/packages/samoto_energy_ils6300.yaml)
- **Otomasi & Script:** [automations_shoto_ils6300.yaml](homeassistant/automations_shoto_ils6300.yaml) · [scripts_shoto_ils6300.yaml](homeassistant/scripts_shoto_ils6300.yaml)
- **Screenshot Desktop:** [Langsung](docs/screenshots/samoto-energy-ils6300-langsung.png) · [Energi](docs/screenshots/samoto-energy-ils6300-energi.png)
