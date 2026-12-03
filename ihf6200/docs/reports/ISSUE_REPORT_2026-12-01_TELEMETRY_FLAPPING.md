# Laporan Forensik: Flapping Pack (3↔1), Drop 0 V, & Reboot Bridge `IHF6200` (`2026-12-01`)

> **Tanggal Investigasi:** `2026-12-01` (`20:30–22:00 WIB`) · **Target Sistem:** `PLTS Samoto IHF6200` (`shoto_ihf6200`, 3-pack `SD-BA430`) vs pembanding `PLTS Samoto ILS6300` (`shoto_ils6300`, 2-pack)  
> **Status:** **Pembaruan Firmware `v3.2.2` Selesai & Terverifikasi Host** (menghilangkan trip `INHIBIT: STALE` + mengunci slot poll aktual `IHF6200 = 3 pack` & `ILS6300 = 2 pack`; menunggu re-flash USB + capture `diag`/`packs`/`batraw` fisik `IHF6200`).

---

## 1. Gejala yang Dilaporkan Operator

1. Grafik **Pack Online (`bank_pack_count`)** pada dashboard Home Assistant `IHF6200` berfluktuasi tajam (`3 → 2 → 1 → 0`), bahkan sempat bertahan hanya membaca **1 pack (`Pack 3`)** selama ~3 jam (`17:16–20:16 WIB`), sementara `Pack 1` & `Pack 2` tampil `Disconnected`.
2. Grafik **Bank Voltage (`bank_voltage`)** sesekali jatuh tajam ke **`0 V`** sesaat (mis. pukul `08:21:14 WIB` dan sepanjang sore).
3. Nilai parameter dashboard tampak tidak konsisten sesaat setelah transisi pack atau restart.

---

## 2. Bukti Forensik Langsung dari Home Assistant Recorder (`192.168.10.250:8123`)

Pengambilan data histori read-only via REST API `/api/history/period` dan `/api/states` selama 24 jam terakhir memperlihatkan pola jelas berikut:

### A. Perbandingan Error RS485 per Slot & Per Inverter
| Metrik (`24 jam`) | `IHF6200` (3-Pack) | `ILS6300` (2-Pack Pembanding) |
|---|---|---|
| **`pack1_miss_cnt = 1`** | **411 kejadian** | `0` |
| **`pack2_miss_cnt = 1`** | **391 kejadian** | `0` |
| **`pack3_miss_cnt = 1`** | **6 kejadian** | N/A |
| **`diag_bat_err`** | Terus naik (mencapai `1082` sebelum reset, `+358/jam` saat beban/PV siang) | **`0`** konstan sepanjang pengamatan |
| **Reboot ESP32 (`sys_uptime_s` drop)** | **9 kali** (mis. `141216s→7s`, `17951s→2s`, `6078s→2s`, `4490s→2s`) | **17 kali** (tetap terjadi meski `bat_err = 0`) |
| **Drop `bank_voltage = 0.0 V`** | 19 kali (`V=0.0` pada `uptime_s = 2s` & saat `packs = 0`) | **10 kali** (**10/10** tepat di `uptime_s = 1..3s` pasca-reboot) |
| **Stuck `Pack 3` Only (`17:16–20:16 WIB`)** | `Pack 1` & `Pack 2` offline ~3 jam tepat setelah error/reboot burst | Tidak terjadi (`2` pack stabil saat online) |
| **Sample Age (`p50 / p95 / max`)** | `P1: 1242/3851/9490 ms`, `P2: 1524/3954/8585 ms`, `P3: 1271/2989/6576 ms` | Stabil |

### B. Fakta Kritis pada Timestamp Kejadian
1. **Pasca-reboot (`uptime_s = 2s`), HA menerima `V = 0.0 V` & `packs = 0` terlebih dahulu**, beberapa detik kemudian baru menerima nilai `V = 49.8 V` & `packs = 3` (pada `ILS6300`, 100% kejadian `V=0` bertepatan tepat dengan `uptime_s = 1..3 s`).
2. **Torn state di HA:** Transisi `pack1_online = off` tercatat di HA beberapa detik sebelum `bank_pack_count` ikut turun (`13:20:18Z` vs `13:20:21Z`), membuktikan status pack dan snapshot bank dipublikasikan pada state yang tidak sinkron.
3. **Korelasi error RS485 `IHF6200`:** Saat arus DC tinggi (`12:00–14:00 WIB`, `I` hingga `55–60 A`, `err_inc = 222..358/jam`) dan (`16:00–18:00 WIB`, `I` hingga `-25.9 A`, `err_inc = 168..259/jam`), `Pack 1` & `Pack 2` mendominasi miss sementara `Pack 3` hampir selalu lolos. Pada firmware `v3.1.0`, sekali probe discovery gagal karena batas `320 ms` / tabrakan bus `0x7C→0x7E`, slot baru di-probe lagi `15 detik` kemudian (round-robin `3` slot × `5s`).

---

## 3. Lima Akar Masalah yang Teridentifikasi

1. **Tabrakan Half-Duplex `0x7C → 0x7E` + Cutoff Keras `320 ms` + `PACK_OFFLINE_MISSES = 2`:**
   - Di [`shoto_samoto_bridge.ino`](../../../ihf6200/firmware/shoto_samoto_bridge_ihf6200/bridge_source.hpp), `poll_single_pack()` langsung mengirim `0x7E` dengan jeda `0 ms` jika `0x7C` gagal, menabrak paket balasan lambat atau bus yang belum idle.
   - `uart_transact()` memutus loop persis di `wait_ms` (`320 ms` saat discovery/hot-plug), berisiko memotong frame TLV `140 byte` (`~146 ms` wire time @ `9600 baud`) tepat di tengah transfer.
   - [`config.h`](../../../ihf6200/firmware/shoto_samoto_bridge_ihf6200/config.h) menggunakan `PACK_OFFLINE_MISSES = 2` dan `DISCOVERY_INTERVAL_MS = 5000 ms`, sehingga 2 kali miss beruntun sudah memutus pack ke mode offline dan probe pemulihan antar-slot bisa menunggu `15–20 detik`.
2. **Torn Snapshot Race antara `g_pack_online[]` dan `g_bank`:**
   - `bat_poll_task()` mengubah `g_pack_online[idx]` segera setelah poll satu pack selesai, tetapi `g_bank` baru diagregasi belakangan. `ha_mqtt_task` sempat membaca `g_pack_online[1] = false` saat `g_bank.pack_count` masih `3`.
3. **Boot-Time Publish Race (`0 V` / `0 pack`):**
   - `ha_mqtt_task` sudah mem-publish `/bank` (`V=0.00`, `packs=0`) saat `uptime_s = 1..2 s` sebelum `bat_poll_task` menuntaskan pemindaian awal pack.
4. **Nilai `0.00 V / 0.0% SOC` saat `has_telemetry == false`:**
   - [`ha_mqtt_codec.hpp`](../../../ihf6200/firmware/shoto_samoto_bridge_ihf6200/ha_mqtt_codec.hpp) mengirim angka `0.00` dan `0.0` ketika tidak ada telemetri, membuat grafik HA menukik ke `0` alih-alih mempertahankan gap bersih (`none`).
5. **TWDT Panic Reboot oleh `ha_mqtt_task` (`9×` di `IHF6200`, `17×` di `ILS6300`):**
   - `ha_mqtt_task` didaftarkan ke 10-detik panic Task Watchdog (`esp_task_wdt_add`) padahal `g_ha_wifi_client` belum diset `setTimeout` maupun `WiFi.setSleep(false)`. Setiap kali Wi-Fi modem sleep atau handshake TCP ke broker terhenti > 10 detik, ESP32 di-reset paksa oleh TWDT.

---

## 4. Perbaikan pada Firmware `v3.2.0`

| Komponen | Perubahan (`v3.2.0`) | Referensi Kode |
|---|---|---|
| **Anti-Flapping & Margin Freshness** | `PACK_OFFLINE_MISSES = 4`, `DISCOVERY_INTERVAL_MS = 3000UL`, `POLICY_FRESHNESS_MS = 14000UL` | [`config.h`](../../../ihf6200/firmware/shoto_samoto_bridge_ihf6200/config.h#L38-L70) |
| **Lock Header + In-Slot Retry + Active Frame Grace** | `uart_transact()` menambah grace `+220 ms` bila byte sudah mulai masuk; `poll_single_pack()` mengunci `g_tbd_locked_hdr` setelah frame valid pertama, memberi jeda `45 ms` sebelum retry/alternasi `0x7C↔0x7E`, & melakukan `1×` retry otomatis di slot online (`retryOk` di `diag`) | [`shoto_samoto_bridge.ino`](../../../ihf6200/firmware/shoto_samoto_bridge_ihf6200/bridge_source.hpp#L208-L335) |
| **Commit Siklus Atomik** | `bat_poll_task()` menampung perubahan di buffer lokal siklus (`cycle_packs`, `cycle_online`, `cycle_miss`), menyelesaikan retry & agregasi `cand_bank`, lalu meng-commit seluruh state + `g_initial_scan_done` dalam satu mutex tunggal | [`shoto_samoto_bridge.ino`](../../../ihf6200/firmware/shoto_samoto_bridge_ihf6200/bridge_source.hpp#L800-L1150) |
| **Isolasi WDT + Hardening Wi-Fi/TCP + Gate Boot** | `ha_mqtt_task` dilepas dari panic TWDT (`bat_poll_task` & `inv_bridge_task` tetap dijaga TWDT), mengaktifkan `WiFi.setSleep(false)`, `g_ha_wifi_client.setTimeout(2/2000)`, `stop()` sebelum `connect()`, serta menahan publish `/bank`, `/packN/state`, `/packN/cells` sampai `g_initial_scan_done` (atau batas aman `8 detik`) | [`shoto_samoto_bridge.ino`](../../../ihf6200/firmware/shoto_samoto_bridge_ihf6200/bridge_source.hpp#L1429-L1850) |
| **Null JSON (`null` → `none`)** | Saat `has_telemetry == false` / pack offline, `build_bank_state_json()` dan `build_pack_state_json()` mengirim `null` untuk metrik analog (`v`, `i`, `p`, `soc`, `soh`, `rem_ah`, suhu, sel, siklus) dengan template HA `if value_json.<k> is number else none` | [`ha_mqtt_codec.hpp`](../../../ihf6200/firmware/shoto_samoto_bridge_ihf6200/ha_mqtt_codec.hpp#L500-L920) |

---

## 5. Verifikasi Live `v3.2.0` (`21:37–21:55 WIB`), Insiden `INHIBIT: STALE`, & Perbaikan `v3.2.1 → v3.2.2`

Setelah `v3.2.0` diunggah ke `IHF6200`, pembacaan langsung pada Home Assistant dan Serial Monitor mengonfirmasi:
1. **Perbaikan yang langsung tercapai (`0` kejadian):** drop **`0 V`** hilang total (`49.65–49.77 V`), reboot TWDT ESP32 hilang total (`sys_uptime_s` naik mulus tanpa reset hingga `1082 s`), dan saat offline HA menampilkan `unknown` alih-alih `0`.
2. **Temuan Lockstep Miss pada `Pack 1` & `Pack 2`:** Dalam pengamatan hingga `21:55 WIB` (`bat_ok = 489`, `bat_err = 161`), **`Pack 3` (`addr=3`, `172` siklus) mencatat `0` miss (`100%` online)**, sedangkan **`Pack 1` (`addr=1`, `71` siklus) & `Pack 2` (`addr=2`, `88` siklus)** gagal dan pulih serempak, sementara `ILS6300` tetap mencatat **`0` error**.
3. **Akar Masalah 5× Insiden `INHIBIT: STALE` (`21:41:18–21:48:44 WIB`, termasuk 3× switch singkat ke PLN):**
   - Pada `v3.2.0`, `PACK_OFFLINE_MISSES = 4` dengan `1×` in-slot retry (`2 × 500 ms + 45 ms`) membuat durasi siklus saat `Pack 1` & `Pack 2` gagal bersama membengkak menjadi `~4,0–4,4 detik`.
   - Sebelum menyentuh miss ke-4 (`OFFLINE`), `pack1_age_ms` & `pack2_age_ms` menembus batas `POLICY_FRESHNESS_MS = 14000 ms` (`diag_peak_age_ms = 14115–15299 ms`), sehingga `aggregate_bank()` menjatuhkan **seluruh bank** ke `INHIBIT_STALE` (`SOC = 0%`, `CCL = 0 A`, `DCL = 0 A`, `Allow Discharge = No`) selama `3–6 detik` meskipun **`Pack 3` masih sehat (`0` miss)**. Begitu keluar `INHIBIT_STALE`, inverter kembali, tetapi kondisi ini memicu switch PLN berulang kali.

### Perbaikan pada `v3.2.1 → v3.2.2`
| Komponen | Perubahan (`v3.2.1 → v3.2.2`) | Tujuan |
|---|---|---|
| **Slot Aktual Per Situs (`v3.2.2`)** | Tambah `SITE_POLL_PACK_COUNT` & `POLL_PACKS` di [`config.h`](../../../ihf6200/firmware/shoto_samoto_bridge_ihf6200/config.h) + [`shoto_samoto_bridge.ino`](../../../ihf6200/firmware/shoto_samoto_bridge_ihf6200/bridge_source.hpp): **`IHF6200 = 3 pack` (`addr 1..3`)** & **`ILS6300 = 2 pack` (`addr 1..2`)** (`FIXED_PACK_COUNT` default ikut `SITE_POLL_PACK_COUNT`), sambil tetap menjaga `MAX_SUPPORTED_PACKS = 4` untuk skema `212` entitas HA | Menghilangkan 100% polling discovery sia-sia ke slot kosong (`Pack 4` pada `IHF6200` / `Pack 3..4` pada `ILS6300`) saat semua baterai aktual online, mempercepat siklus, dan menampilkan `x/3` / `x/2` pada CLI. |
| **Budget Waktu & Retry (`v3.2.1`)** | `PACK_OFFLINE_MISSES = 3` (6 percobaan total), `POLICY_FRESHNESS_MS = 16000UL`, timeout default `TBD_BINARY` & discovery `380 ms` (+grace `+220 ms` bila byte masuk), & perketat `static_assert` berbasis `POLL_PACKS` | Mempercepat siklus saat pack gagal tanpa memutus frame yang sudah mulai masuk (`140B` tetap dilindungi grace `+220 ms`). |
| **Eviksi Per-Pack Sebelum Stale Bank (`v3.2.1`)** | Tambah helper `should_evict_missed_pack()` ([`bridge_protocols.hpp`](../../../ihf6200/firmware/shoto_samoto_bridge_ihf6200/bridge_protocols.hpp)) & pass eviksi post-poll di `bat_poll_task()` | Jika `Pack 1/2` menua mendekati batas freshness (`>= freshness_ms - 1500/2500 ms`) atau mencapai `3×` miss, hanya pack yang gagal tersebut dikeluarkan dari bank agar **`Pack 3` yang sehat tetap `valid=YES` (`100 Ah / 45 A / 80 A`) tanpa `INHIBIT_STALE`**. Jika **semua** pack gagal (`0` pack), sistem tetap *fail-closed* (`CCL=0 A / DCL=0 A`). |
| **Regresi Unit Test (Suite 13 & Python)** | Tambah uji `should_evict_missed_pack()`, skenario `P1+P2` gagal + `P3` sehat, & fallback `0` pack fail-closed di [`tests/bridge_test.cpp`](../../../tests/bridge_test.cpp), plus assertion `SITE_POLL_PACK_COUNT`/`POLL_PACKS` di [`tests/test_ha_artifacts.py`](../../../tests/test_ha_artifacts.py) | Mencegah regresi trip `STALE` & memastikan profil jumlah pack situs tetap terjaga. |

---

## 6. Checklist Lapangan Tambahan Khusus `IHF6200` (Untuk Isolasi Penyebab Fisik `Pack 1 & 2`)

Karena `ILS6300` pada kode dan topologi yang sama mencatat `bat_err = 0` sedangkan `IHF6200` mengalami *lockstep miss* khusus pada `Pack 1` & `Pack 2`:

1. **Ambil bukti `batraw` pasca-upload `v3.2.1`:** Jalankan `diag`, `packs`, lalu `batraw` selama `15–20 detik` di Serial Monitor untuk memastikan apakah `addr=1/2` diam total (`[BAT RX 0B]`) atau menerima frame rusak/tabrakan.
2. **Verifikasi kabel, urutan port, & pin RJ45 cascade antar-pack `IHF6200`:** Periksa konektor RJ45 antara port bridge `XY-K485 #1`, `#1 RS485A/B ↔ #2 RS485A/B ↔ #3 RS485A/B`, dan terminator Endloop `120 Ω` pada port ujung `RS485B`.
3. **Pisahkan rute kabel UTP RS485 dari kabel DC/PV/AC arus tinggi** di sekitar inverter `IHF6200` (induksi EMI menjelaskan lonjakan `bat_err` saat arus `55–60 A`).
4. **Pertimbangkan upgrade transceiver RS485 terisolasi** (`Waveshare TTL TO RS485 (C)`) jika ground bounce tetap memicu error meski firmware sudah memiliki in-slot retry dan eviksi anti-`STALE`.
