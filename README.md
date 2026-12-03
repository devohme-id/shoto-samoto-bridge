# Shoto BMS ↔ Samoto Bridge & Energy Monitor (`IHF6200` & `ILS6300`)

Repositori ini dipisah secara konsisten per inverter agar setiap unit **Samoto `IHF6200`** dan **Samoto `ILS6300`** memiliki firmware wrapper, konfigurasi Home Assistant, diagram wiring, screenshot, dan laporan tersendiri, Setiap model kini **self-contained** (memuat salinan lengkap kode bridge & monitor energi), sementara infrastruktur Docker/MQTT dan Wiki offline lintas model berada di `homeassistant/` dan `docs/`.

> **Mulai cepat:** [Peta Arsitektur (`PROJECT_CONTEXT.md`)](PROJECT_CONTEXT.md) · [Wiki Offline (`WIKI-SHOTO-SAMOTO.html`)](docs/WIKI-SHOTO-SAMOTO.html) · [Panduan Induk](docs/guides/GUIDE.md) · [Glosarium](docs/GLOSSARY.md)

---

## 1. Inverter IHF6200 (`ihf6200/`)

Seluruh artefak khusus untuk inverter **Samoto `IHF6200`** (profil `shoto_ihf6200` & `samoto_energy_ihf6200`):

- **Ringkasan & Panduan Situs:** [README IHF6200](ihf6200/README.md) · [Panduan Commissioning IHF6200](ihf6200/docs/GUIDE-IHF6200.md)
- **Firmware Arduino IDE (profil `IHF6200` ter-pin, seluruh kode ada di folder ini):**
  - Bridge BMS: [`ihf6200/firmware/shoto_samoto_bridge_ihf6200/shoto_samoto_bridge_ihf6200.ino`](ihf6200/firmware/shoto_samoto_bridge_ihf6200/shoto_samoto_bridge_ihf6200.ino)
  - Energy Monitor (`v2.0.0`): [`ihf6200/firmware/samoto_energy_monitor_ihf6200/samoto_energy_monitor_ihf6200.ino`](ihf6200/firmware/samoto_energy_monitor_ihf6200/samoto_energy_monitor_ihf6200.ino)
- **Home Assistant (`IHF6200`):**
  - Automation BMS: [`automations_shoto_ihf6200.yaml`](ihf6200/homeassistant/automations_shoto_ihf6200.yaml)
  - Script Kontrol BMS: [`scripts_shoto_ihf6200.yaml`](ihf6200/homeassistant/scripts_shoto_ihf6200.yaml)
  - Dashboard BMS: [`shoto_ihf6200_dashboard.yaml`](ihf6200/homeassistant/dashboards/shoto_ihf6200_dashboard.yaml)
  - Package & Dashboard Energy: [`samoto_energy_ihf6200.yaml`](ihf6200/homeassistant/packages/samoto_energy_ihf6200.yaml) · [`samoto_energy_ihf6200_dashboard.yaml`](ihf6200/homeassistant/dashboards/samoto_energy_ihf6200_dashboard.yaml)
- **Diagram Dedicated (`ihf6200/docs/diagrams/`):**
  - [Bridge BMS IHF6200](ihf6200/docs/diagrams/ihf6200-bridge.svg) · [Energy Monitor IHF6200](ihf6200/docs/diagrams/ihf6200-energy-monitor.svg) · [PZEM-004T PLN](ihf6200/docs/diagrams/ihf6200-pzem-004t-pln.svg) · [PZEM-017 PV](ihf6200/docs/diagrams/ihf6200-pzem-017-pv.svg) · [Uji Meja PZEM-017 (XY-K485)](ihf6200/docs/diagrams/ihf6200-pzem-017-bench-xy-k485.svg)
- **Laporan & Screenshot Live (`ihf6200/docs/`):**
  - [Issue Report 2026-11-24](ihf6200/docs/reports/ISSUE_REPORT_2026-11-24.md) · [Issue Report 2026-11-27](ihf6200/docs/reports/ISSUE_REPORT_2026-11-27.md) · [Bank INHIBIT NONE](ihf6200/docs/reports/ISSUE_REPORT_IHF6200_BANK_INHIBIT_NONE.md)
  - [Screenshot Langsung](ihf6200/docs/screenshots/samoto-energy-ihf6200-langsung.png) · [Screenshot Energi](ihf6200/docs/screenshots/samoto-energy-ihf6200-energi.png)

---

## 2. Inverter ILS6300 (`ils6300/`)

Seluruh artefak khusus untuk inverter **Samoto `ILS6300`** (profil `shoto_ils6300` & `samoto_energy_ils6300`):

- **Ringkasan & Panduan Situs:** [README ILS6300](ils6300/README.md) · [Panduan Commissioning ILS6300](ils6300/docs/GUIDE-ILS6300.md)
- **Firmware Arduino IDE (profil `ILS6300` ter-pin, seluruh kode ada di folder ini):**
  - Bridge BMS: [`ils6300/firmware/shoto_samoto_bridge_ils6300/shoto_samoto_bridge_ils6300.ino`](ils6300/firmware/shoto_samoto_bridge_ils6300/shoto_samoto_bridge_ils6300.ino)
  - Energy Monitor (`v2.0.0`): [`ils6300/firmware/samoto_energy_monitor_ils6300/samoto_energy_monitor_ils6300.ino`](ils6300/firmware/samoto_energy_monitor_ils6300/samoto_energy_monitor_ils6300.ino)
- **Home Assistant (`ILS6300`):**
  - Automation BMS: [`automations_shoto_ils6300.yaml`](ils6300/homeassistant/automations_shoto_ils6300.yaml)
  - Script Kontrol BMS: [`scripts_shoto_ils6300.yaml`](ils6300/homeassistant/scripts_shoto_ils6300.yaml)
  - Dashboard BMS: [`shoto_ils6300_dashboard.yaml`](ils6300/homeassistant/dashboards/shoto_ils6300_dashboard.yaml)
  - Package & Dashboard Energy: [`samoto_energy_ils6300.yaml`](ils6300/homeassistant/packages/samoto_energy_ils6300.yaml) · [`samoto_energy_ils6300_dashboard.yaml`](ils6300/homeassistant/dashboards/samoto_energy_ils6300_dashboard.yaml)
- **Diagram Dedicated (`ils6300/docs/diagrams/`):**
  - [Bridge BMS ILS6300](ils6300/docs/diagrams/ils6300-bridge.svg) · [Energy Monitor ILS6300](ils6300/docs/diagrams/ils6300-energy-monitor.svg) · [PZEM-004T PLN](ils6300/docs/diagrams/ils6300-pzem-004t-pln.svg) · [PZEM-017 PV](ils6300/docs/diagrams/ils6300-pzem-017-pv.svg) · [Uji Meja PZEM-017 (XY-K485)](ils6300/docs/diagrams/ils6300-pzem-017-bench-xy-k485.svg)
- **Screenshot (`ils6300/docs/screenshots/`):**
  - [Screenshot Langsung](ils6300/docs/screenshots/samoto-energy-ils6300-langsung.png) · [Screenshot Energi](ils6300/docs/screenshots/samoto-energy-ils6300-energi.png)

---

## 3. Infra Bersama & Wiki (`homeassistant/` & `docs/`)

Tidak ada lagi folder `shared/`. Kedua model memuat salinan penuh kode firmware sendiri; paritas antar salinan dijaga oleh `tests/test_ha_artifacts.py::TestModelFolderParity`.

- **Firmware per model (duplikat terverifikasi identik):**
  - Bridge C++ Core + PlatformIO: [`ihf6200/firmware/shoto_samoto_bridge_ihf6200/`](ihf6200/firmware/shoto_samoto_bridge_ihf6200/) · [`ils6300/firmware/shoto_samoto_bridge_ils6300/`](ils6300/firmware/shoto_samoto_bridge_ils6300/)
  - Energy Monitor C++ Core (`v2.0.0`, 14 Serial CLI + non-blocking polling): [`ihf6200/firmware/samoto_energy_monitor_ihf6200/`](ihf6200/firmware/samoto_energy_monitor_ihf6200/) · [`ils6300/firmware/samoto_energy_monitor_ils6300/`](ils6300/firmware/samoto_energy_monitor_ils6300/)
- **Home Assistant & Reverse Proxy Bersama (`homeassistant/`):**
  - [`configuration.yaml`](homeassistant/configuration.yaml) · [`docker-compose.yml`](homeassistant/docker-compose.yml) · [`mosquitto/mosquitto.conf`](homeassistant/mosquitto/mosquitto.conf) · [`Caddyfile.example`](homeassistant/Caddyfile.example) · [`.env.example`](homeassistant/.env.example)
- **Panduan, Wiki, Diagram Bersama & Laporan (`docs/`):**
  - [Wiki Offline (`WIKI-SHOTO-SAMOTO.html`)](docs/WIKI-SHOTO-SAMOTO.html) · [Glosarium](docs/GLOSSARY.md)
  - [GUIDE.md](docs/guides/GUIDE.md) · [GUIDE-A-DIY.md](docs/guides/GUIDE-A-DIY.md) · [GUIDE-B-WAVESHARE.md](docs/guides/GUIDE-B-WAVESHARE.md) · [GUIDE-HOME-ASSISTANT.md](docs/guides/GUIDE-HOME-ASSISTANT.md) · [GUIDE-SAMOTO-ENERGY.md](docs/guides/GUIDE-SAMOTO-ENERGY.md)
  - Diagram generik & opsional: [Patchcord Samoto](docs/diagrams/patchcord-xy-k485-samoto.svg) · [Patchcord Shoto](docs/diagrams/patchcord-xy-k485-shoto.svg) · [Shoto Cascade](docs/diagrams/shoto-cascade.svg) · [Opsi B Waveshare](docs/diagrams/waveshare.svg) · [PZEM-004T via XY-K485](docs/diagrams/samoto-energy-pzem-004t-xy-k485.svg) · [2× XY-K485](docs/diagrams/samoto-energy-pzem-004t-pln-dua-xy-k485.svg)
  - Laporan VM/Infra: [HAOS VirtualBox Freeze](docs/reports/ISSUE_REPORT_HAOS_VIRTUALBOX_FREEZE.md)
- **Alat Uji & Unit Tests (`tools/` & `tests/`):**
  - RS485 Lab CLI: [`tools/serial_lab.py`](tools/serial_lab.py)
  - Unit Tests Python & C++ (`safety_test.cpp`, `bridge_test.cpp`, `ha_mqtt_test.cpp`, `energy_monitor_test.cpp`, `test_serial_lab.py`, `test_ha_artifacts.py`, `test_samoto_energy.py`): [`tests/`](tests/)
