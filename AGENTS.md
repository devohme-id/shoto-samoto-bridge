# Instruksi Proyek & Aturan Dokumentasi Otomatis (`AGENTS.md`)

1. **Rujukan Utama (*Single Source of Truth*):**
   Selalu baca [`PROJECT_CONTEXT.md`](PROJECT_CONTEXT.md) sebelum memodifikasi kode, konfigurasi, jaringan, atau dokumentasi proyek ini.

2. **Aturan Wajib Auto-Update Wiki & Markdown (Setiap Percakapan Penting):**
   Setiap kali percakapan menghasilkan **informasi penting** — termasuk hasil diagnosa akar masalah (*root-cause*), bukti live (`solar.siseli.com`, HA View 4, Serial `diag`/`params`), kode error atau perilaku baru inverter/BMS, perubahan arsitektur/jaringan/Mikrotik/Home Assistant, atau perubahan kode & konfigurasi — agent **WAJIB langsung memperbarui**:
   - **[`WIKI-SHOTO-SAMOTO.html`](docs/WIKI-SHOTO-SAMOTO.html):** perbarui artikel yang relevan (atau tambahkan artikel baru lengkap dengan tautan sidebar TOC `.toc-link` ber-`data-target` cocok dengan `id` artikel, `data-keywords` yang kaya kata kunci, serta entri di Indeks A–Z `#indeks-az`). Pastikan tetap **100% offline** (nol script/CSS eksternal), HTML/JS valid (`node --check`), dan **nol kredensial dari `secrets.h`**. *(Catatan: jika menambah/mengurangi jumlah `<article class="wiki-article">`, perbarui juga batas `len(parser.article_ids)` di [`tests/test_ha_artifacts.py`](tests/test_ha_artifacts.py)).*
   - **File Markdown terkait:** perbarui [`PROJECT_CONTEXT.md`](PROJECT_CONTEXT.md) (Bagian 3/4/5/6 sesuai jenis temuan) dan panduan terkait ([`GUIDE-HOME-ASSISTANT.md`](docs/guides/GUIDE-HOME-ASSISTANT.md), [`GLOSSARY.md`](docs/GLOSSARY.md), atau `ihf6200/docs/reports/ISSUE_REPORT_*.md` / `ils6300/docs/reports/ISSUE_REPORT_*.md` / `docs/reports/ISSUE_REPORT_*.md`).

3. ***Hard Invariants* Keselamatan & Operasional:**
   - **100% Read-Only ke BMS Shoto:** Jangan pernah mengirim perintah write EEPROM ke baterai Shoto dan jangan pernah mengirim `16× 0xAA` ke `SD-BA430` / ketika protokol sudah terkunci ke `PROTO_TBD_BINARY`.
   - **Fail-Closed Safety:** Pertahankan batas 15S LFP & logika `INHIBIT` pada [`safety_core.hpp`](ihf6200/firmware/shoto_samoto_bridge_ihf6200/safety_core.hpp) dan [`safety_core.hpp` ILS6300](ils6300/firmware/shoto_samoto_bridge_ils6300/safety_core.hpp) dan [`bridge_protocols.hpp`](ihf6200/firmware/shoto_samoto_bridge_ihf6200/bridge_protocols.hpp) dan [`bridge_protocols.hpp` ILS6300](ils6300/firmware/shoto_samoto_bridge_ils6300/bridge_protocols.hpp).
   - **Kredensial & Git Hygiene:** Jangan pernah membaca untuk disalin ke dokumen/Wiki, memodifikasi, me-commit, atau mem-push [`secrets.h`](ihf6200/firmware/shoto_samoto_bridge_ihf6200/secrets.h) / `secrets.h` nyata maupun `config.h.example` maupun `energy_local.h`, serta jangan merge/push git tanpa persetujuan eksplisit user.
   - **Verifikasi Wajib:** Jalankan `python3 -m unittest discover -s tests -v` setelah mengubah dokumen/artefak HA/Wiki, serta suite C++ (`tests/safety_test.cpp`, `tests/bridge_test.cpp`, `tests/ha_mqtt_test.cpp`, `tests/energy_monitor_test.cpp`) jika menyentuh firmware.

4. **Paritas Dua Model (IHF6200 & ILS6300):** Sejak folder `shared/` dihapus, setiap model **self-contained** — `ihf6200/` dan `ils6300/` masing-masing memuat salinan penuh kode bridge dan monitor energi. **Tidak ada symlink dan tidak ada sumber bersama.**
   - Setiap perbaikan pada `bridge_protocols.hpp`, `ha_mqtt_codec.hpp`, `safety_core.hpp`, `bridge_source.hpp`, `config.h`, `pzem_protocol.hpp`, `energy_settings.hpp`, `energy_monitor_source.hpp`, atau `energy_local.example.h` **WAJIB diterapkan pada kedua folder model**.
   - Jalankan `tests/test_ha_artifacts.py::TestModelFolderParity` — kelas ini gagal bila ada salinan yang menyimpang, dan sekaligus menjaga invariant fail-closed (`approved=false`) serta penanda `INHIBIT_*` dan batas 15S LFP di kedua model.
   - Build bridge dan monitor melalui `.ino` di **kedua** folder model; untuk perubahan monitor, build kedua sketch dengan profil masing-masing. Cocokkan versi, fitur baru, dan identitas MQTT per model.
   - Untuk perubahan integrasi Home Assistant, periksa kedua dashboard terkait dengan entitas dari firmware. Catat hasil build dan status flash per model di `PROJECT_CONTEXT.md` dan panduan terkait.
