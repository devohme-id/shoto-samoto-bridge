# Desain Serial Monitor Home Assistant — Shoto Bridge BMS & Samoto Energy Monitor

**Tanggal:** `2026-12-08`  
**Status:** Disetujui (*Pendekatan A: Ring-Buffer Snapshot di ESP32 + Kontrol MQTT Bawaan + Kartu `markdown`*)  
**Cakupan Perangkat:** Kedua perangkat di kedua situs (`ihf6200` & `ils6300`):
1. `shoto_samoto_bridge_{ihf6200,ils6300}` (`v3.5.0`)
2. `samoto_energy_monitor_{ihf6200,ils6300}` (`v2.2.0`)

---

## 1. Tujuan & Batasan Wajib

1. **Zero-Regression pada Codebase Existing:** Seluruh logika safety fail-closed (`safety_core.hpp`, `bridge_protocols.hpp`), polling RS485 BMS/inverter, polling Modbus PZEM-004T/017, USB Serial CLI `115200 baud`, dan entitas/dashboard yang sudah ada **tidak diubah perilakunya**.
2. **Strict Read-Only ke BMS Shoto & Anti-`0xAA`:** Perintah CLI dari Home Assistant tidak pernah melakukan write EEPROM Shoto. Perintah `scan` dari HA **diblokir** ketika `g_tbd_locked_no_wake` atau `PROTO_TBD_BINARY` aktif agar `16× 0xAA` tidak pernah terkirim lewat remote HA.
3. **100% Native Home Assistant (Tanpa HACS/Custom Card):** Dashboard Bridge tetap 4 view dengan kartu bawaan (`BUILTIN_LOVELACE_CARDS`); dashboard Monitor Energi menambah View 3 (`Serial Monitor`) dengan kartu bawaan (`heading`, `entities`, `markdown`). Output multi-baris melampaui batas state 255 karakter dikirim melalui **`json_attributes_topic`** dan dirender dengan kartu **`markdown`**.
4. **Two-Step Safety Gate (`Maintenance Unlock` 300 s):**
   - **Perintah Baca/Diagnostik Aman (selalu aktif):**
     - Bridge: `help`, `status`, `diag`, `packs`, `cells`, `params`, `params 1..4`, `params all`, `rescan`, `celllog`.
     - Energy Monitor: `help`, `status`, `diag`, `pins`, `net`, `mqtt`, `mqtt republish`, `poll`, `autolog`, `grid [addr]`, `pv [addr]`, `scan [grid|pv]`.
   - **Perintah Sensitif / Bus-Heavy / Reboot (wajib `Maintenance Unlock = ON`):**
     - Bridge: `raw`, `batraw`, `scan`.
     - Energy Monitor: `raw`, `pvswap`, `pvburst`, `resetdiag`, `reboot`.
5. **Proteksi SSD & Heap/WDT ESP32:**
   - `PubSubClient` buffer `1600 B`, payload JSON konsol dijamin `<= 1380 B` (`HA_MQTT_MAX_PAYLOAD = 1400 B`), tanpa alokasi heap `String`.
   - `ConsoleSerialTee` menyalin output `Serial` melalui spinlock ring buffer (`20 × 224 B`) `< 5 µs`, tidak pernah menahan `g_snap_mutex` atau I/O jaringan.
   - `homeassistant/configuration.yaml` mengecualikan `sensor.*_serial_console` di `recorder.exclude.entity_globs`.
6. **Paritas Dua Model (`ihf6200` & `ils6300`):** Semua file firmware bersama identik byte-per-byte antar folder model (`TestModelFolderParity`), sementara `energy_settings.hpp` existing tidak disentuh.

---

## 2. Skema MQTT & Entitas Konsisten

Untuk setiap perangkat dengan prefix `<prefix>` (`shoto_bridge/{ihf6200,ils6300}` dan `samoto_energy/{ihf6200,ils6300}`) dan ID perangkat `<dev_id>`:

| Komponen HA | `object_id` | Topik State / Attributes | Topik Perintah (`cmd/+`) | Fungsi |
|---|---|---|---|---|
| `sensor` | `serial_console` | `<prefix>/console` (state + `json_attributes_topic`) | – | Ringkasan `seq \| last_res` + atribut `log`, `lines`, `dropped`, `stream`, `maint_unlock`, `maint_rem_s`, `last_cmd`, `last_res` |
| `text` | `serial_cmd` | `<prefix>/console` (`last_cmd`) | `<prefix>/cmd/serial_cmd` | Input perintah CLI bebas (`max: 47`) |
| `select` | `serial_preset` | `<prefix>/console` (reset ke `"-- pilih --"`) | `<prefix>/cmd/serial_preset` | Dropdown perintah cepat sekali ketuk |
| `switch` | `serial_stream` | `<prefix>/console` (`stream`) | `<prefix>/cmd/serial_stream` | Jeda/lanjutkan auto-streaming log latar ke MQTT |
| `button` | `serial_clear` | – | `<prefix>/cmd/serial_clear` | Bersihkan isi ring buffer terminal |
| `switch` *(Energy Monitor baru)* | `sw_maint_unlock` | `<prefix>/console` (`maint_unlock`) | `<prefix>/cmd/maint_unlock` | Kunci pengaman 2-langkah 300 detik (di Bridge sudah ada) |
| `sensor` *(Energy Monitor baru)* | `maint_unlock_rem_s` | `<prefix>/console` (`maint_rem_s`) | – | Sisa waktu unlock dalam detik (di Bridge sudah ada) |

Total entitas MQTT Discovery:
- **Bridge BMS:** `215 + 5 = 220` entitas (`72` global + `148` per-pack).
- **Monitor Energi:** `1 + 7 = 8` entitas Discovery (`connectivity` + `5` konsol + `2` maintenance unlock), bekerja selaras dengan paket YAML sensor energi existing.

---

## 3. Arsitektur Aliran Data

```text
USB Serial / Remote MQTT cmd
        │
        ▼
[Validation + Maintenance Unlock + Anti-0xAA Guard]
        │
        ▼
execute_cli_command() ──► Serial.printf(...) ──► ConsoleSerialTee
                                                   ├──► Hardware UART0 / USB CDC
                                                   └──► SerialConsoleBuffer (20x224B ring, spinlock)
                                                               │
                                                               ▼ (debounce 1000 ms / immediate on cmd)
                                                   MQTT Publish <prefix>/console (<= 1380 B JSON)
                                                               │
                                                               ▼
                                                   Home Assistant Markdown Card + Input Controls
```
