# Laporan Forensik: Flapping Pack (3↔1), Drop 0 V, & Reboot Bridge `IHF6200` (`2026-12-01`)

> **Tanggal Investigasi:** `2026-12-01` (`20:30 WIB`) · **Target Sistem:** `PLTS Samoto IHF6200` (`shoto_ihf6200`, 3-pack `SD-BA430`) vs pembanding `PLTS Samoto ILS6300` (`shoto_ils6300`, 2-pack)  
> **Status:** **Perbaikan Firmware `v3.2.0` Selesai & Terverifikasi Host** (menunggu re-flash USB ke kedua ESP32 + inspeksi fisik RS485 `IHF6200`).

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
   - Di [`shoto_samoto_bridge.ino`](../../../shared/firmware/shoto_samoto_bridge/shoto_samoto_bridge.ino), `poll_single_pack()` langsung mengirim `0x7E` dengan jeda `0 ms` jika `0x7C` gagal, menabrak paket balasan lambat atau bus yang belum idle.
   - `uart_transact()` memutus loop persis di `wait_ms` (`320 ms` saat discovery/hot-plug), berisiko memotong frame TLV `140 byte` (`~146 ms` wire time @ `9600 baud`) tepat di tengah transfer.
   - [`config.h`](../../../shared/firmware/shoto_samoto_bridge/config.h) menggunakan `PACK_OFFLINE_MISSES = 2` dan `DISCOVERY_INTERVAL_MS = 5000 ms`, sehingga 2 kali miss beruntun sudah memutus pack ke mode offline dan probe pemulihan antar-slot bisa menunggu `15–20 detik`.
2. **Torn Snapshot Race antara `g_pack_online[]` dan `g_bank`:**
   - `bat_poll_task()` mengubah `g_pack_online[idx]` segera setelah poll satu pack selesai, tetapi `g_bank` baru diagregasi belakangan. `ha_mqtt_task` sempat membaca `g_pack_online[1] = false` saat `g_bank.pack_count` masih `3`.
3. **Boot-Time Publish Race (`0 V` / `0 pack`):**
   - `ha_mqtt_task` sudah mem-publish `/bank` (`V=0.00`, `packs=0`) saat `uptime_s = 1..2 s` sebelum `bat_poll_task` menuntaskan pemindaian awal pack.
4. **Nilai `0.00 V / 0.0% SOC` saat `has_telemetry == false`:**
   - [`ha_mqtt_codec.hpp`](../../../shared/firmware/shoto_samoto_bridge/ha_mqtt_codec.hpp) mengirim angka `0.00` dan `0.0` ketika tidak ada telemetri, membuat grafik HA menukik ke `0` alih-alih mempertahankan gap bersih (`none`).
5. **TWDT Panic Reboot oleh `ha_mqtt_task` (`9×` di `IHF6200`, `17×` di `ILS6300`):**
   - `ha_mqtt_task` didaftarkan ke 10-detik panic Task Watchdog (`esp_task_wdt_add`) padahal `g_ha_wifi_client` belum diset `setTimeout` maupun `WiFi.setSleep(false)`. Setiap kali Wi-Fi modem sleep atau handshake TCP ke broker terhenti > 10 detik, ESP32 di-reset paksa oleh TWDT.

---

## 4. Perbaikan pada Firmware `v3.2.0`

| Komponen | Perubahan (`v3.2.0`) | Referensi Kode |
|---|---|---|
| **Anti-Flapping & Margin Freshness** | `PACK_OFFLINE_MISSES = 4`, `DISCOVERY_INTERVAL_MS = 3000UL`, `POLICY_FRESHNESS_MS = 14000UL` | [`config.h`](../../../shared/firmware/shoto_samoto_bridge/config.h#L38-L70) |
| **Lock Header + In-Slot Retry + Active Frame Grace** | `uart_transact()` menambah grace `+220 ms` bila byte sudah mulai masuk; `poll_single_pack()` mengunci `g_tbd_locked_hdr` setelah frame valid pertama, memberi jeda `45 ms` sebelum retry/alternasi `0x7C↔0x7E`, & melakukan `1×` retry otomatis di slot online (`retryOk` di `diag`) | [`shoto_samoto_bridge.ino`](../../../shared/firmware/shoto_samoto_bridge/shoto_samoto_bridge.ino#L208-L335) |
| **Commit Siklus Atomik** | `bat_poll_task()` menampung perubahan di buffer lokal siklus (`cycle_packs`, `cycle_online`, `cycle_miss`), menyelesaikan retry & agregasi `cand_bank`, lalu meng-commit seluruh state + `g_initial_scan_done` dalam satu mutex tunggal | [`shoto_samoto_bridge.ino`](../../../shared/firmware/shoto_samoto_bridge/shoto_samoto_bridge.ino#L800-L1150) |
| **Isolasi WDT + Hardening Wi-Fi/TCP + Gate Boot** | `ha_mqtt_task` dilepas dari panic TWDT (`bat_poll_task` & `inv_bridge_task` tetap dijaga TWDT), mengaktifkan `WiFi.setSleep(false)`, `g_ha_wifi_client.setTimeout(2/2000)`, `stop()` sebelum `connect()`, serta menahan publish `/bank`, `/packN/state`, `/packN/cells` sampai `g_initial_scan_done` (atau batas aman `8 detik`) | [`shoto_samoto_bridge.ino`](../../../shared/firmware/shoto_samoto_bridge/shoto_samoto_bridge.ino#L1429-L1850) |
| **Null JSON (`null` → `none`)** | Saat `has_telemetry == false` / pack offline, `build_bank_state_json()` dan `build_pack_state_json()` mengirim `null` untuk metrik analog (`v`, `i`, `p`, `soc`, `soh`, `rem_ah`, suhu, sel, siklus) dengan template HA `if value_json.<k> is number else none` | [`ha_mqtt_codec.hpp`](../../../shared/firmware/shoto_samoto_bridge/ha_mqtt_codec.hpp#L500-L920) |

---

## 5. Checklist Lapangan Tambahan Khusus `IHF6200` (Wajib Dicek Saat Flash Ulang)

Karena `ILS6300` pada topologi dan kode yang identik mencatat `bat_err = 0` sedangkan `IHF6200` mencatat ribuan error yang terkonsentrasi pada `Pack 1` & `Pack 2` saat arus DC tinggi, setelah mem-flash firmware `v3.2.0` ke kedua ESP32:

1. **Verifikasi kabel & pin RJ45 cascade antar-pack `IHF6200`:** Periksa konektor RJ45 antara `#1 RS485B ↔ #2 RS485A`, `#2 RS485B ↔ #3 RS485A`, dan terminator Endloop `120 Ω` pada port ujung `Pack 3 RS485B`.
2. **Pisahkan rute kabel UTP RS485 dari kabel DC/PV/AC arus tinggi** di sekitar inverter `IHF6200` (induksi EMI menjelaskan lonjakan `bat_err` saat arus `55–60 A`).
3. **Pertimbangkan upgrade transceiver RS485 terisolasi** (`Waveshare TTL TO RS485 (C)`) jika ground bounce tetap memicu error meski firmware sudah memiliki in-slot retry dan `PACK_OFFLINE_MISSES = 4`.
