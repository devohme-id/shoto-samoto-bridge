# Home Assistant Serial Monitor Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Menambahkan fitur Serial Monitor interaktif & live log streaming yang lengkap dan konsisten di Home Assistant untuk kedua perangkat (`shoto_samoto_bridge` dan `samoto_energy_monitor`) di kedua situs (`ihf6200` dan `ils6300`), tanpa mengubah fungsi/perilaku fitur existing.

**Architecture:** Menggunakan **Pendekatan A**: modul portabel `serial_console.hpp` menyediakan ring buffer garis (`20 × 224 B`), parser/classifier perintah CLI aman + *Maintenance Unlock*, dan encoder JSON deterministik (`<= 1380 B`). Kedua firmware menangkap output `Serial` lewat `ConsoleSerialTee` berbasis template tanpa alokasi heap, mengeksekusi perintah jarak jauh di `loop()`, dan menerbitkan snapshot ke `<prefix>/console` via MQTT Discovery (`sensor`, `text`, `select`, `switch`, `button`), serta dirender di dashboard HA menggunakan kartu bawaan (`markdown`, `entities`, `vertical-stack`).

**Tech Stack:** C++11/17 (`serial_console.hpp`, `ha_mqtt_codec.hpp`, `energy_console_codec.hpp`), ESP32 Arduino (`HardwareSerial`/`HWCDC`, `PubSubClient` `1600 B`, `arduino-cli` ESP32 2.0.17), Home Assistant Lovelace YAML & `recorder`, Python `unittest`.

**Spec:** [2026-12-08-ha-serial-monitor-design.md](../specs/2026-12-08-ha-serial-monitor-design.md)

## Global Constraints
1. Tidak mengubah perilaku fungsi/fitur existing (termasuk `energy_settings.hpp` per situs, USB Serial CLI, dan seluruh policy safety 15S LFP).
2. Strict read-only ke EEPROM Shoto; perintah `scan` via HA diblokir saat `g_tbd_locked_no_wake` / `PROTO_TBD_BINARY` aktif.
3. Seluruh payload MQTT Discovery & `<prefix>/console` wajib `<= 1400 B` dan valid JSON tanpa `String` heap.
4. Salinan file bersama Bridge (`bridge_source.hpp`, `ha_mqtt_codec.hpp`, `serial_console.hpp`, dll.) dan Monitor Energi (`energy_monitor_source.hpp`, `energy_console_codec.hpp`, `serial_console.hpp`) wajib identik byte-per-byte antara `ihf6200/` dan `ils6300/`.
5. Dashboard `shoto_*_dashboard.yaml` tetap 4 view dengan kartu bawaan `BUILTIN_LOVELACE_CARDS`.

---

### Task 1: Modul Portabel `serial_console.hpp` + Perluasan `ha_mqtt_codec.hpp` (Bridge BMS)
- [ ] Buat `serial_console.hpp` (ring buffer `20 × 224 B`, timestamp `[HH:MM:SS]`, JSON escaping, builder `<= 1380 B`, classifier CLI Bridge & Energy Monitor).
- [ ] Perluas `ha_mqtt_codec.hpp` dengan `HA_DISC_TEXT`, 5 entitas global Serial Monitor (`220` entitas total), dan validator perintah `serial_cmd`, `serial_preset`, `serial_stream`, `serial_clear`.
- [ ] Sinkronkan ke `ihf6200/` dan `ils6300/` lalu uji dengan `tests/ha_mqtt_test.cpp` (`-std=gnu++11` & `-std=gnu++17`).

### Task 2: Integrasi `ConsoleSerialTee` & Remote CLI di `bridge_source.hpp`
- [ ] Bungkus `Serial` dengan `ConsoleSerialTee<decltype(::Serial)>` (kompatibel WROOM-32 `HardwareSerial` dan Waveshare S3 `HWCDC`), hubungkan antrean perintah remote non-blocking dari `ha_mqtt_task` ke `loop()`, terbitkan `<prefix>/console` dengan debounce `1000 ms` + flush segera setelah perintah, dan naikkan `SW_VERSION` ke `"3.5.0"`.
- [ ] Sinkronkan `ihf6200/` dan `ils6300/` lalu kompilasi `.ino` via `arduino-cli`.

### Task 3: Jalur Perintah & MQTT Discovery di Monitor Energi (`energy_console_codec.hpp` + `energy_monitor_source.hpp`)
- [ ] Buat `energy_console_codec.hpp` untuk 8 entitas MQTT Discovery (termasuk `connectivity` existing), validator perintah CLI Energy Monitor + *Maintenance Unlock* 300 s.
- [ ] Integrasikan `ConsoleSerialTee`, `mqtt.setBufferSize(1600)`, `mqtt.setCallback(...)`, `subscribe("<prefix>/cmd/+")`, auto-relock `300000 ms`, dan publish `<prefix>/console` di `energy_monitor_source.hpp`, naikkan `kSwVersion` ke `"2.2.0"`.
- [ ] Sinkronkan `ihf6200/` dan `ils6300/`, tambah test di `tests/energy_monitor_test.cpp`, dan kompilasi `.ino` via `arduino-cli`.

### Task 4: Dashboard Home Assistant & `configuration.yaml`
- [ ] Tambahkan panel Serial Monitor (kartu `entities` + `markdown` terminal + status *Maintenance Unlock*) di View 4 `shoto_{ihf6200,ils6300}_dashboard.yaml`.
- [ ] Tambahkan View 3 `Serial Monitor` di `samoto_energy_{ihf6200,ils6300}_dashboard.yaml` dan dokumentasikan di `samoto_energy_{ihf6200,ils6300}.yaml`.
- [ ] Tambahkan `sensor.*_serial_console` ke `recorder.exclude.entity_globs` di `homeassistant/configuration.yaml`.

### Task 5: Test Python/C++, Kompilasi 4 Sketch ESP32 & Pembaruan Dokumentasi
- [ ] Perbarui `tests/test_ha_artifacts.py` (`220` entitas Bridge, `HA_DISC_TEXT`, parity `serial_console.hpp`/`energy_console_codec.hpp`, recorder exclude) dan `tests/test_samoto_energy.py` (validasi entitas dashboard energi terhadap gabungan YAML package + MQTT Discovery).
- [ ] Perbarui `PROJECT_CONTEXT.md`, `docs/guides/GUIDE-HOME-ASSISTANT.md`, `docs/guides/GUIDE-SAMOTO-ENERGY.md`, `ihf6200/README.md`, `ils6300/README.md`, dan `docs/WIKI-SHOTO-SAMOTO.html`.
- [ ] Verifikasi seluruh suite C++, Python `unittest`, `arduino-cli` 4 sketch, dan `node --check` JS Wiki.
