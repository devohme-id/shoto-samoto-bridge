# Panduan monitor energi Samoto IHF6200 dan ILS6300

Instalasi memakai **dua ESP32 terpisah per inverter**:
- **ESP32 A (`shoto_samoto_bridge`):** komunikasi BMS Shoto (`UART2` GPIO17/16) dan inverter Samoto (`UART1` GPIO26/27). **Tidak disentuh** agar proteksi baterai fail-closed tetap terisolasi.
- **ESP32 B (`samoto_energy_monitor`):** membaca **1. PV Solar Panel (`PZEM-017`)** melalui RS485 (`UART2` RX18/TX19 untuk kedua model sesuai hasil uji live `ILS6300`, `XY-K485` dengan `RX ↔ GPIO19 (TX2)`, `TX ↔ GPIO18 (RX2)`, `VCC ↔ 3.3V/5V`, `GND ↔ GND`, `A ↔ A+`, `B ↔ B−`, `5V/GND` PZEM-017 dari adaptor `5 V` eksternal, `SHUNT ↔ PV` `200 A / 75 mV`, `9600 8N2`, `ENERGY_REPLY_TIMEOUT_MS = 600`), **2. Source PLN (`PZEM-004T V3.0` #1)** melalui `UART1 MUX` langsung **tanpa BSS138** (`5V ↔ 5V`, `GND ↔ GND`, `PZEM RX ↔ GPIO32 (TX1 MUX)`, `PZEM TX ↔ GPIO33 (RX1 MUX)`, `SHUNT/CT ↔ L (PLN)`, `L ↔ +220 V`, `N ↔ −220 V`, `9600 8N1`), dan **3. Beban Inverter AC OUT (`PZEM-004T V3.0` #2)** melalui **`UART1 MUX`** langsung **tanpa isolator / BSS138** (`5V ↔ 5V`, `GND ↔ GND`, `PZEM RX ↔ GPIO16 (TX1 MUX)`, `PZEM TX ↔ GPIO17 (RX1 MUX)`, `CT ↔ L (AC OUT)`, `L ↔ +220 V AC OUT`, `N ↔ −220 V AC OUT`, `9600 8N1`). Sejak **`v2.4.7`** (swap perangkat `GRID ↔ LOAD`), default pin **`ENERGY_GRID_RX=33 / TX=32`** dan **`ENERGY_LOAD_RX=17 / TX=16`** selaras 1:1 dengan wiring aktual `TX PZEM ↔ GPIO33/17` & `RX PZEM ↔ GPIO32/16`, `UART1` dimultipleks non-blocking (`selectUart1()` memakai `Serial1.setPins()`) dengan pin TX idle ditahan `OUTPUT HIGH` sehingga `UART0` (USB Serial `115200` + HA Serial Monitor) tetap utuh, dan firmware juga menambahkan pembuangan noise turnaround RS485 `2 ms` serta jeda `200 ms` antara request `0x03` shunt dan `0x04` PV pada PZEM-017. Sejak **`v2.4.2`**, firmware mendukung `ENERGY_PV_SHUNT_AMPS` (`50`/`100`/`200`/`300`, default **`200 A`**) dan menskalakan `I/W/Wh` PV secara otomatis (`physicalShuntAmps / meterShuntAmps`) terhadap register `0x0003` (`100 A` bawaan pabrik → faktor `2.0×`) tanpa menulis EEPROM PZEM-017.

Home Assistant menggabungkan telemetri keduanya di dashboard energi per inverter. Wiring pada kedua model inverter (`IHF6200` dan `ILS6300`) identik, hanya berbeda pada profil firmware.

## Hasil Audit Hardware & Akar Masalah Percobaan Awal

Berdasarkan audit langsung terhadap perangkat keras yang disiapkan (`1× ESP32`, `1× PZEM-017`, `1× PZEM-004T V3.0`, `1× XY-K485 + 1 spare`) dan percobaan menghubungkan **PZEM-004T langsung ke GPIO 16–17 ESP32** yang menghasilkan **0 respon**:

### 1. Mengapa PZEM-004T Langsung ke GPIO 16–17 Tidak Merespons?
1. **Desain Rangkaian Optocoupler PC817 (`5 V` vs `3.3 V` ESP32):**
   - Header `5V / RX / TX / GND` pada PZEM-004T V3.0 tidak langsung masuk ke MCU, melainkan melalui dua optocoupler (umumnya PC817/EL817) untuk isolasi galvanik dari tegangan AC 220 V.
   - Sisi LED optocoupler jalur `RX` ditarik (*pull-up*) ke pin **`5V`** melalui resistor seri (`~1 kΩ`). Ketika `TX` ESP32 (`GPIO17`) berada dalam kondisi *idle HIGH* sebesar **`3.3 V`** sementara pin VCC PZEM diberi **`5.0 V`**, terdapat selisih tegangan $5.0 - 3.3 = 1.7\text{ V}$ yang **melebihi tegangan maju ($V_f \approx 1.1\text{–}1.2\text{ V}$) LED optocoupler**. Akibatnya LED optocoupler RX terus menyala/bocor saat idle, frame Modbus gagal terbentuk, dan pin `TX` PZEM berpotensi mengalirkan logika **`5 V`** ke `GPIO16` ESP32 (batas aman GPIO ESP32 maks `3.6 V`).
   - Sebaliknya, jika header `5V` PZEM dicoba disuplai `3.3 V` langsung tanpa memodifikasi resistor `R8` di PCB PZEM, tegangan `3.3 V` terlalu mepet untuk menyalakan seri LED indikator (`~1.9 V`) + LED PC817 (`~1.2 V`), sehingga arus optocoupler tidak cukup untuk memicu logika `LOW/HIGH` dengan andal.
   - **Konfigurasi Aktual (Tanpa BSS138) & Opsi Tambahan:** Wiring aktual menghubungkan kabel `PZEM TX ↔ GPIO17` (`ESP32 RX1`) dan `PZEM RX ↔ GPIO16` (`ESP32 TX1`), ditambah `5V ↔ 5V`, `GND ↔ GND`, `SHUNT/CT ↔ L (PLN)`, `L ↔ +220 V`, dan `N ↔ −220 V` **tanpa modul BSS138**. Jika di instalasi tertentu terjadi kebocoran optocoupler atau diperlukan proteksi level `3.3 V ↔ 5 V` untuk `GPIO17`, modul **BSS138 4-Channel (`3.3 V ↔ 5 V`)** dapat ditambahkan sebagai opsi.
   - *(Temuan Live `v2.4.1`)* Bila polaritas RX/TX tertukar (`ESP32 TX1` tersambung ke `PZEM TX`), hanya **LED TX** di PZEM-004T yang berkedip sementara `RX` optocoupler tidak pernah terpicu (`rx=0/25 detail=timeout`). Gunakan perintah `gridswap` / `loadswap` untuk verifikasi live sebelum mengubah kode.
2. **Syarat Mutlak Tegangan AC 220 V pada Terminal `L` & `N`:**
   - Pada PZEM-004T V3.0, header `5V/GND` **hanya menyuplai sisi optocoupler komunikasi**, **BUKAN** MCU pengukur (`SD3004`/`STM8`). MCU internal PZEM hanya menyala jika terminal **`L` dan `N` mendapat listrik AC 220 V**. Pengujian di meja hanya dengan kabel USB/5 V tanpa AC 220 V akan selalu menghasilkan `timeout` (`0/25 byte`).
3. **Bug Firmware Sebelumnya (Sudah Diperbaiki di `v2.0.0`):**
   - Firmware monitor sebelumnya menghentikan `loop()` lebih awal apabila Wi-Fi atau MQTT belum tersambung, dan belum memiliki *Serial Monitor CLI* interaktif (`help`, `grid`, `pv`, `scan`, `diag`, `raw`, `pins`). Pada firmware terbaru (`v2.0.0`), polling lokal & Serial CLI tetap berjalan penuh meskipun Wi-Fi/MQTT offline.

### 2. Audit Kebutuhan Hardware Tambahan (Lengkap & Alasan Teknis)

| Komponen | Status | Wajib / Rekomendasi | Alasan Teori & Pengalaman Lapangan |
|---|---|---|---|
| `1× ESP32 DevKit WROOM-32` | **Sudah ada** | **Inti** | Berfungsi sebagai **ESP32 B** terpisah (UART1=PLN, UART2=PV, UART0=USB Serial CLI). |
| `1× PZEM-004T V3.0 100 A + CT` (PLN) + `1× PZEM-004T V3.0 100 A + CT` (Load AC OUT) | **Sudah ada** | **Inti (PLN + Beban AC OUT)** | Mengukur V, A, W, Wh, Hz, PF sisi AC IN PLN (`RX33/TX32` via `UART1 MUX`) dan sisi AC OUT Beban Inverter (`RX17/TX16` via `UART1 MUX`, langsung tanpa isolator / BSS138; swapped `v2.4.7`). |
| `1× PZEM-017 + Shunt 200 A` | **Sudah ada** | **Inti (PV)** | Mengukur V, A, W, Wh DC (maks **300 V DC**, memakai shunt `200 A / 75 mV` seri di `PV−` dengan auto-scale `v2.4.2`). |
| `1× XY-K485` (+ `1× spare`) | **Sudah ada** | **Inti (Uji Meja PV)** | Dipakai untuk `UART2` ↔ RS485 `PZEM-017` di uji meja (`GPIO23` kosong). Spare dapat disimpan untuk cadangan atau opsi kabel PLN jarak jauh. |
| **`1× BSS138 4-ch Level Shifter (3.3 V ↔ 5 V)`** | **Tidak dipakai (Opsional)** | **Opsional** | Wiring aktual menghubungkan `5V/GND/RX33/TX32` (PLN) & `RX17/TX16` (Load) langsung **tanpa BSS138**; BSS138 hanya sebagai opsi tambahan proteksi/isolasi level `3.3 V ↔ 5 V`. |
| **`Catu DC 5 V eksternal (>100 mA)` untuk port RS485 PZEM-017** | **Cek ketersediaan** | **WAJIB** | Port RS485 PZEM-017 bersifat **pasif** (tidak mengeluarkan daya dari sisi PV DC). Tanpa `+5V` / `−GND` dari adaptor eksternal di terminal RS485, transceiver di dalam PZEM-017 mati. |
| **`Adaptor 5 V 2 A floating` + kabel Micro-USB (bila PV uji < 7 V)** | **Disarankan cek** | **WAJIB saat bench < 7 V** | Catu `5 V` ESP32 B (`VCC` XY-K485 & header `5V` PZEM-004T). Untuk uji meja PZEM-017 dengan sumber DC `< 7 V` (atau tanpa DC), port Micro-USB PZEM-017 wajib diberi 5 V terpisah agar MCU ukur hidup. |
| **`1× Waveshare TTL TO RS485 (C)` (terisolasi 2500 Vrms)** | **Belum ada** | **Sangat Direkomendasikan (Panel PV 24/7)** | `XY-K485` bersifat *non-isolated*. Pada string PV DC tegangan tinggi (hingga ratusan volt), lonjakan *common-mode* atau gangguan tanah bisa merusak ESP32 lewat kabel data bila tidak diisolasi galvanik. |
| **Alternatif kabel PLN jarak jauh (`>1–2 m`): `PZEM-016` (native RS485)** | **Opsional** | **Opsional** | UART TTL PZEM-004T rentan *noise* di atas 1–2 m. Jika panel MCB PLN jauh dari box ESP32, `PZEM-016` langsung RS485 jauh lebih bersih daripada rangkaian `2× XY-K485 + isolator`. |

> **Peringatan Batas Tegangan PV (`PZEM-017` vs `IHF6200`):**
> `PZEM-017` hanya berating **maksimal `300 V DC`**, sedangkan MPPT `Samoto IHF6200` menerima hingga **`500 V DC`** (`ILS6300` hingga `245 V DC`). Hitung **`Voc` string pada suhu terendah** sebelum memasang PZEM-017 ke string PV aktual! Jika `Voc` dingin $\ge 300\text{ V DC}$, **JANGAN** pasang PZEM-017 ke string tersebut.

## Komisioning bertahap

Mulai dengan **ESP32 B monitor dan kabel USB saja** (`115200 baud`). Gunakan Serial Monitor CLI (`help`, `pins`, `grid`, `gridswap`, `gridburst`, `load`, `loadpoll`, `loaddbg`, `loadswap`, `loadburst`, `pv`, `scan`, `diag`, `raw`) untuk verifikasi bertahap. Kanal PLN (`RX33/TX32`) dan beban AC OUT (`RX17/TX16`) lewat **`UART1 MUX`** (`Serial1.setPins()`, direct tanpa isolator/BSS138) kini aktif default untuk beban (`ENERGY_ENABLE_LOAD 1` sejak `v2.4.0`; pin `GRID <> LOAD` ditukar pada `v2.4.7`; lihat [Tahap 5](#tahap-5--pasang-dan-uji-pzem-004t-kedua-untuk-beban-ac-out) atau [opsi RS485 terisolasi](#beban-inverter-dengan-satu-xy-k485)).

| Tahap | Sambungan ESP32 | `ENERGY_ENABLE_GRID` | `ENERGY_ENABLE_PV` | `ENERGY_ENABLE_LOAD` |
|---|---|---:|---:|---:|
| 1. MQTT Discovery | USB saja | 0 | 0 | 0 |
| 2. Paket dan dashboard HA | USB saja | 0 | 0 | 0 |
| 3. PV | USB dan PZEM-017 melalui RS485 | 0 | 1 | 0 |
| 4. PLN | Pertahankan PV, tambah PZEM-004T PLN melalui TTL | 1 | 1 | 0 |
| 5. Beban AC OUT | Pertahankan PV & PLN, tambah PZEM-004T #2 via `UART1 MUX` (`32/33`) | 1 | 1 | 1 |

### Tahap 1 — Verifikasi ESP32 dan MQTT Discovery

1. Buka sketch [IHF6200](../../ihf6200/firmware/samoto_energy_monitor_ihf6200/samoto_energy_monitor_ihf6200.ino) atau [ILS6300](../../ils6300/firmware/samoto_energy_monitor_ils6300/samoto_energy_monitor_ils6300.ino) di Arduino IDE sesuai board yang akan dipakai. Edit `energy_local.h` **di folder sketch itu**. Isi SSID Wi-Fi 2,4 GHz dan kredensial broker di LAN. Broker instalasi proyek memakai `192.168.10.250:1883`. Biarkan kedua macro `ENERGY_SITE_*` berupa komentar dan set ketiga sakelar meter ke 0. Jika sakelar GRID/LOAD belum ada pada file lokal versi lama, keduanya default ke 0.
2. Ikuti [pengaturan Arduino IDE](#c-build-dan-instal-firmware). Pasang ESP32 monitor via USB, cocokkan port, pilih **Verify** lalu **Upload**. Buka **Serial Monitor 115200** dan tekan **EN** sekali jika log startup terlewat.
3. Untuk IHF6200, pastikan muncul urutan log ini. ILS6300 menggunakan suffix `ils6300` pada identitas dan topik.

   ```text
   [ENERGY] Monitor samoto-energy-ihf6200 prefix=samoto_energy/ihf6200 ...
   [PZEM] grid disabled UART1 RX=33 TX=32 addr=0xF8
   [PZEM] load enabled UART1 mux RX=17 TX=16 addr=0xF8 poll=2000ms
   [PZEM] pv disabled
   [WiFi] Connected IP=... RSSI=... dBm
   [MQTT] Connected to 192.168.10.250:1883 client=samoto-energy-ihf6200
   [MQTT] Published samoto_energy/ihf6200/status=online (retained)
   [MQTT] Discovery published topic=homeassistant/binary_sensor/samoto_energy_ihf6200/connectivity/config (retained)
   ```

4. Buka **Settings → Devices & services → MQTT → Devices**. Cari **Monitoring Energi IHF6200**. Di **Developer Tools → States**, verifikasi `binary_sensor.samoto_energy_ihf6200_connectivity = on`. Untuk tahap ini, firmware mendaftarkan entitas konektivitas lewat MQTT Discovery. Paket YAML pengukuran dipasang pada tahap 2. [Dokumentasi MQTT Discovery](https://www.home-assistant.io/integrations/mqtt/#mqtt-discovery)
5. Bila perangkat belum muncul, gunakan **MQTT → Configure → Listen to a topic** untuk memeriksa `samoto_energy/ihf6200/status` dan topic discovery di log. Status `online` saja menunjukkan koneksi broker. Jika konfigurasi discovery belum diterima HA, periksa apakah discovery aktif dengan prefix `homeassistant` dan akun monitor boleh menerbitkan topic discovery. Jika log berhenti sebelum MQTT terhubung, ikuti [tabel diagnostik](#verifikasi-broker-setelah-upload). [Listener MQTT](https://www.home-assistant.io/integrations/mqtt/#testing-your-setup)

**Lulus tahap 1** jika satu perangkat monitor muncul, log `[HEALTH]` berlanjut tanpa reset berulang selama uji awal sekitar 10 menit, dan entitas kembali `on` setelah ESP32 monitor dicabut lalu disambung ulang. Saat ESP32 dicabut, beri broker waktu mendeteksi putus koneksi dan menerbitkan LWT `offline`. Kanal `grid`, `load`, dan `pv` melaporkan `disabled` di tahap USB.

### Tahap 2 — Muat paket dan dashboard energi

1. Salin paket **untuk satu inverter yang sudah lulus** ke `/config/packages/` di HAOS. [Paket IHF6200](../../ihf6200/homeassistant/packages/samoto_energy_ihf6200.yaml) · [Paket ILS6300](../../ils6300/homeassistant/packages/samoto_energy_ils6300.yaml)
2. Pastikan `homeassistant.packages` di `/config/configuration.yaml` memuat folder tersebut. Ikuti [cara memasang paket](#instalasi-paket-dan-dashboard), jalankan **Check configuration**, lalu restart HA jika konfigurasi valid.
3. Tambahkan dashboard **baru** bernama **Energi IHF6200** atau **Energi ILS6300**. Tempel YAML model yang sesuai di **Raw configuration editor**. [Dashboard IHF6200](../../ihf6200/homeassistant/dashboards/samoto_energy_ihf6200_dashboard.yaml) · [Dashboard ILS6300](../../ils6300/homeassistant/dashboards/samoto_energy_ils6300_dashboard.yaml)
4. Buka tampilan **Langsung** dan **Energi**. Periksa kartu **Status pengukuran** dan entitas `sensor.samoto_energy_ihf6200_pv_status` atau varian ILS6300. Status tampil **PV belum diaktifkan**. Nilai meter fisik masih `unavailable` sampai meter merespons. Data baterai dapat tampil dari bridge Shoto bila bank valid. Abaikan kartu beban pada tahap ini.

**Lulus tahap 2** jika dashboard terbuka, entitas dari paket terdaftar, status PV tampil sesuai konfigurasi, dan entitas konektivitas kembali `on` setelah restart HA. Pendaftaran device dan sensor monitor berada pada perangkat MQTT dengan identitas yang sama.

### Tahap 3 — Pasang dan uji PZEM-017 untuk PV

1. **Tentukan kelayakan string sebelum memasang meter pada panel.** Teknisi perlu memverifikasi Voc maksimum pada suhu terendah, margin terhadap batas meter, rating isolasi, proteksi DC, dan kapasitas shunt (`50`/`100`/`200`/`300 A`, aktual **`200 A / 75 mV`**) yang cocok. PZEM-017 berating hingga 300 V DC. IHF6200 menerima hingga 500 V DC dan vendor mencantumkan Vmp optimal 300–400 V DC. ILS6300 memiliki Voc maksimum 245 V DC menurut vendor. Jika Voc string belum diketahui atau berada di luar batas dengan margin yang ditetapkan teknisi, hentikan tahap PV pada string itu. [Peacefair PZEM-017](https://en.peacefair.cn/product/786.html) · [Samoto IHF6200](https://samoto.co.id/products/ihf-6200/) · [Samoto ILS6300](https://samoto.co.id/products/ils-6300/)
2. **Untuk konfigurasi `XY-K485 ↔ ESP32` dan `PZEM-017 ↔ XY-K485` aktual (terverifikasi `pvswap` pada `ILS6300`):** hubungkan `XY-K485` ke ESP32 B dengan **`RX ↔ GPIO19 (TX2)`**, **`TX ↔ GPIO18 (RX2)`** (`ENERGY_PV_RX=18 / ENERGY_PV_TX=19`) untuk kedua model, **`VCC ↔ 3.3V` (atau `5V`)**, dan **`GND ↔ GND`** (`ENERGY_PV_DE_PIN = -1`; default pin PV di `profiles/<site>.h`: `RX=18/TX=19` di kedua model sejak `v2.4.6`, mengikuti hasil uji live `ILS6300`; `v2.4.5+` juga menyertakan auto-recovery UART2). Pada sisi `PZEM-017`, hubungkan **`A ↔ A+`**, **`B ↔ B−`**, **`5V ↔ +5V (adaptor eksternal)`**, **`GND ↔ −GND (adaptor eksternal)`**, dan **`SHUNT ↔ PV`** sesuai dokumentasi standar PZEM-017 (shunt `200 A / 75 mV` seri di `PV−`, `U+` ke `PV+`, `U−` ke `PV−` sisi string). Jika DC uji `< 7 V`, beri daya kerja via port Micro-USB PZEM-017. Ikuti [peta pin di bawah](#wiring-uji-meja-pzem-017-dengan-xy-k485) dan diagram ([IHF6200](../../ihf6200/docs/diagrams/ihf6200-pzem-017-bench-xy-k485.svg) · [ILS6300](../../ils6300/docs/diagrams/ils6300-pzem-017-bench-xy-k485.svg)).
3. Anda bisa menguji baca meter **seketika di Serial Monitor (`115200 baud`) dengan perintah `pv`, `pvburst`, `pvswap`, atau `scan pv` bahkan sebelum `ENERGY_ENABLE_PV 1` diaktifkan**. Bila siap menerbitkan ke MQTT, set `ENERGY_ENABLE_PV 1`, isi `ENERGY_PV_DESIGN_VOC_V`, dan biarkan `ENERGY_PV_DE_PIN -1` untuk XY-K485 auto-direction (atau `23` untuk transceiver manual). Upload ulang sketch model yang sama.
4. Cek log boot `pv UART2 RX=18 TX=19 DE=-1` pada kedua model (atau `DE=23` bila manual). Bila log boot menampilkan kebalikannya, ketik `pvswap`; firmware `v2.4.5+` juga menjalankan auto-recovery UART2 (`Serial2.end()` → re-init) otomatis setelah 2× timeout beruntun. Periksa topik `samoto_energy/ihf6200/pv` atau `samoto_energy/ils6300/pv` dan cari `"ok":true`. Firmware `v2.4.2+` membaca kode shunt pada register `0x0003` (`100A`/`50A`/`200A`/`300A`) secara read-only lalu menskalakan `A/W/Wh` otomatis agar cocok dengan `ENERGY_PV_SHUNT_AMPS` (default **`200 A`**).
5. **Untuk string PV di panel (WAJIB TERISOLASI — bukti lapangan `2026-12-13`):** gunakan jalur RS485 terisolasi galvanik (`Waveshare TTL TO RS485 (C)` atau IC terisolasi `2500 Vrms`) dengan catu `5 V` sisi lapangan yang terpisah (`GND` sisi RS485 `PZEM-017` **TIDAK** disambung ke `GND` ESP32). Pengujian lapangan pada 2 rangkaian identik membuktikan **`XY-K485` non-isolated hanya bekerja di daya PV rendah (`~37–50 W`) lalu langsung gagal (`shunt_unreadable` / `Pembacaan gagal`) begitu PV naik tinggi (`> 800 W`)** dan berisiko membuat sisi komunikasi `PZEM-017` *lockup*/rusak. Teknisi menentukan proteksi, verifikasi bebas tegangan pada bagian yang dikerjakan, dan penempatan shunt. Diagram panel PV: [IHF6200](../../ihf6200/docs/diagrams/ihf6200-pzem-017-pv.svg) · [ILS6300](../../ils6300/docs/diagrams/ils6300-pzem-017-pv.svg) · [Manual PZEM-017](https://www.rcscomponents.kiev.ua/datasheets/pzem-017%20-datasheet.pdf)

**Lulus uji meja** jika perintah `pv` / MQTT membalas selama beberapa siklus dan tegangannya sesuai sumber uji. **Lulus tahap 3 pada instalasi** jika pembacaan PV dari string yang sudah lolos verifikasi sesuai acuan dan MQTT stabil. Jika `shunt_unreadable`, periksa catu 5 V port RS485, Micro-USB (bila `<7 V`), A/B, dan fungsi TX/RX. Jika `shunt_mismatch`, register `0x0003` meter mengembalikan kode di luar `0..3` (`100/50/200/300 A`); periksa koneksi/register meter (atau sesuaikan `ENERGY_PV_SHUNT_AMPS` di `energy_local.h` bila memakai shunt fisik selain `200 A`). Jika `above_design_voc`, hentikan pengukuran pada string dan minta teknisi memeriksa desain serta hasil ukur. GPIO32/33 tetap kosong.

#### Panduan Tes Malam `PZEM-017` (Saat Panel PV `0 V` / `< 7 V DC`)

Pada malam hari (atau saat MCB PV dimatikan), tegangan panel surya turun di bawah `7 V DC` sehingga MCU utama di dalam `PZEM-017` padam total dan akan selalu melaporkan `rx=0/7 detail=timeout`. Karena `PZEM-017` memisahkan catu sisi ukur dan sisi komunikasi dengan isolator internal, tes malam **wajib menyalakan kedua sisi sekaligus** serta menjaga referensi **`GND` sisi RS485** (hanya pin `GND` pada konektor 4-pin RS485 ke `XY-K485 GND` — **jangan pernah** hubungkan ke `PV−` / `U−`):

- **Metode Paling Bersih & Terbukti Normal (Direkomendasikan): Catu DC Eksternal (`9–24 V DC`) pada Terminal `U+` / `U−`:**
  1. **Matikan MCB/isolator DC PV dan lepas kabel PV dari `U+` / `U−`** terlebih dahulu demi keselamatan.
  2. Beri tegangan simulasi **`9–24 V DC`** dari adaptor/power supply bench ke terminal `U+` (`+`) dan `U−` (`−`) agar MCU utama `PZEM-017` aktif normal (`>= 7 V DC`).
  3. Pastikan **4-pin RS485** terhubung lengkap: `5V` (dari adaptor `5 V`), `A`, `B`, dan **`GND` terhubung ke `GND` `XY-K485`** (tanpa `GND` RS485 ini, `A` dan `B` mengambang sama-sama `~2.5 V` / beda `0 V`; setelah `GND` RS485 tersambung normal, terukur `A > B`, mis. `A ≈ 2.9 V` & `B ≈ 2.2 V`). Catatan: untuk `XY-K485` dengan ESP32 `GPIO19`, gunakan `VCC XY-K485 = 3.3 V` agar tidak terjadi kebocoran tegangan `5 V → 3.3 V` yang membuat LED `RX` menyala redup/terus-menerus.
  4. Setelah selesai tes malam, **matikan catu DC simulasi & lepas kabelnya**, baru sambungkan kembali `U+` / `U−` ke string PV dengan MCB PV dalam kondisi `OFF`.

- **Alternatif Bench (Tanpa Melepas Terminal Ukur, Memakai Port Micro-USB `5 V`):**
1. **Siapkan dua sumber 5 V terpisah (keselamatan utama):**
   - **Catu #1 (Port 4-pin RS485 `5V` & `GND` pada `PZEM-017`):** adaptor `5 V DC (>100 mA)` eksternal untuk menghidupkan rangkaian komunikasi RS485 di sisi luar isolator.
   - **Catu #2 (Port Micro-USB `5 V` pada bodi `PZEM-017`):** gunakan **power bank 5 V yang terisolasi (*floating*)** atau adaptor USB 5 V terpisah — **jangan** memakai port USB laptop yang terhubung ke *ground* listrik rumah bila shunt/`U+`/`U−` masih menempel ke string PV atap. Jika ragu, **matikan MCB/isolator DC PV terlebih dahulu** sebelum mencolokkan Micro-USB, dan **cabut kembali Micro-USB** setelah tes selesai.
2. **Pastikan mapping pin UART2 (`v2.1.2`):**
   - Buka Serial Monitor (`115200 baud`, akhiran *Newline*), cocokkan log boot `[PZEM] pv UART2 RX=18 TX=19 DE=-1`. Jika terbalik, ketik **`pvswap`** satu kali dulu.
3. **Jalankan urutan perintah diagnosa Serial CLI:**
   - Ketik **`pvburst`** → pastikan **LED `TX`** di `XY-K485` berkedip cepat 25× dan amati apakah **LED `RX`** ikut menyala singkat.
   - Ketik **`pv`** (lalu **`scan pv`** bila perlu) untuk membaca register shunt `0x0003` dan telemetri DC `0x0004`.
4. **Arti hasil & tindakan cepat:**

| Gejala saat Tes Malam | Arti | Langkah Perbaikan |
|---|---|---|
| `[PZEM] pv addr=0xF8 shunt=100A (0x0000)->200A (x2.00) ... {"voltage_v":0.00,...}` | **Lulus 100%** — wiring & auto-scale shunt `200 A` valid! | Cabut Micro-USB; saat matahari terbit (`≥ 7 V`), meter otomatis hidup dan melapor. |
| `reason=shunt_mismatch` | Komunikasi normal, tetapi register shunt `0x0003` tidak valid (di luar `0x0000..0x0003`). | Periksa register holding `0x0003` `PZEM-017` (`50/100/200/300 A`), lalu cocokkan `ENERGY_PV_SHUNT_AMPS` dengan shunt fisik `75 mV`. |
| **LED `TX` berkedip, LED `RX` mati (`rx=0/7 timeout`)** | Request terkirim dari ESP32, tetapi `PZEM-017` tidak membalas. | (1) **Cek log boot `RX=18 TX=19`** pada kedua model — bila terbalik, `pvswap` atau flash `v2.4.6`; (2) Pastikan **kedua** port aktif (Micro-USB `5 V` **+** `5 V/GND` port 4-pin RS485); (3) **Tukar `A+` ↔ `B−`** di sekrup `XY-K485`; (4) Jika `XY-K485` dicatu `3.3 V`, uji kembalikan `VCC` ke **`5 V`**; (5) Jalankan `scan pv` jika alamat bukan `0xF8`. |
| **LED `TX` & `RX` berkedip, tapi Serial tetap `rx=0/7`** | `PZEM-017` sudah membalas, sinyal balik tidak terbaca ESP32. | Periksa solderan kabel **`TX XY-K485` → `GPIO19`** (`RX2`) dan common `GND`, serta coba `VCC = 5 V` / `3.3 V`. |
| **LED `TX` mati total saat `pvburst`** | Pulsa `TX2` ESP32 tidak masuk ke input modul `XY-K485`. | Ketik **`pvswap`**, cek LED `PWR` & solderan `VCC`/`GND`/`GPIO18`/`GPIO19`. |
| **PV normal kemarin, pagi ini `func=0x03 rx=0/7 timeout` (malam `<7 V` juga timeout)** | (1) Malam hari `PZEM-017` mati di `<7 V DC` (normal); (2) Bila setelah reboot/OTA pin PV tidak cocok dengan wiring unit (mis. `v2.4.4` memaksa `RX19/TX18`), PV tidak pernah membalas sampai `pvswap`. | Flash **`v2.4.6`** (default `RX18/TX19` kedua model + auto-recovery UART2) atau ketik `pvswap`; cek `pins`/`diag` dan pastikan `pv` mengembalikan `"ok":true` saat tegangan PV `≥ 7 V`. |

### Tahap 4 — Pasang dan uji PZEM-004T untuk PLN

1. Siapkan **PZEM-004T V3.0 100 A dengan CT** (wiring aktual **tanpa BSS138**). Untuk kabel sangat jauh (`>1–2 m`), lihat [opsi dua XY-K485 dan isolator UART](#opsi-pln-dengan-dua-xy-k485) atau gunakan `PZEM-016` (native RS485). Hubungkan referensi `L ↔ +220 V` dan `N ↔ −220 V` pada cabang **PLN masuk/AC IN** (wajib aktif AC 220 V agar MCU PZEM menyala!) serta **`SHUNT/CT ↔ L (PLN)`**. Diagram PLN aktual: [IHF6200](../../ihf6200/docs/diagrams/ihf6200-pzem-004t-pln.svg) · [ILS6300](../../ils6300/docs/diagrams/ils6300-pzem-004t-pln.svg) · [Manual PZEM-004T V3.0](https://arduino.ua/files/PZEM-004T-V3_0-Datasheet-User-Manual.pdf)
2. Pada sisi data **wiring aktual (tanpa BSS138, pasca swap `v2.4.7`)**, hubungkan langsung `PZEM-004T ↔ ESP32`:
   - `5V` PZEM ↔ `5V` ESP32
   - `GND` PZEM ↔ `GND` ESP32
   - `RX` PZEM ↔ `GPIO32` (`TX1 MUX` ESP32)
   - `TX` PZEM ↔ `GPIO33` (`RX1 MUX` ESP32)
   - *(Opsional)* Modul **BSS138 Level Shifter (`3.3 V ↔ 5 V`)** dapat ditambahkan jika ingin membatasi tegangan logika ke `GPIO33`. **Dilarang** menyambung terminal `A+/B−` XY-K485 ke header TTL PZEM-004T.
3. Anda dapat mengetes langsung via Serial CLI **`grid`**, **`gridburst`**, **`gridswap`**, atau **`scan grid`** di `115200 baud` tanpa menunggu Wi-Fi/MQTT. Untuk publish otomatis ke HA, set `ENERGY_ENABLE_GRID 1`, pertahankan setelan PV yang lulus, lalu upload ulang. Cek log boot `grid enabled UART1 RX=33 TX=32` dan cari `"ok":true` di log maupun topik `samoto_energy/<site>/grid`.
4. Bandingkan `V` dan `Hz` dengan acuan pada titik yang sama. Dalam kondisi konsumsi wajar, cek `A`, `W`, `PF`, dan kenaikan total `kWh` PLN. Cek juga pembaruan PV tetap masuk. Di HA, pilih sensor total `kWh` PLN dan PV sebagai sumber **Energy Dashboard** setelah keduanya tervalidasi. [Energy Dashboard Home Assistant](https://www.home-assistant.io/docs/energy/)

**Lulus tahap 4** jika PLN dan PV sama-sama melaporkan nilai valid dan dashboard memperbarui kedua kanal.

### Tahap 5 — Pasang dan uji PZEM-004T kedua untuk beban AC OUT (tanpa isolator / BSS138)

1. Siapkan **PZEM-004T V3.0 100 A + CT kedua** pada cabang **AC OUT inverter** (`L ↔ +220 V AC OUT`, `N ↔ −220 V AC OUT`, `CT 100 A ↔ L (AC OUT)`). Pastikan AC 220 V AC OUT menyala agar MCU pengukur PZEM hidup. Diagram beban aktual: [IHF6200 Load AC OUT](../../ihf6200/docs/diagrams/ihf6200-pzem-004t-load.svg) · [ILS6300 Load AC OUT](../../ils6300/docs/diagrams/ils6300-pzem-004t-load.svg).
2. Hubungkan langsung sisi TTL **tanpa isolator & tanpa BSS138** ke **`UART1 MUX` ESP32 B** (pasca swap `v2.4.7`):
   - `5V` PZEM ↔ `5V` ESP32
   - `GND` PZEM ↔ `GND` ESP32
   - `RX` PZEM ↔ `GPIO16` (`TX1 MUX` ESP32)
   - `TX` PZEM ↔ `GPIO17` (`RX1 MUX` ESP32)
3. Uji baca langsung via Serial Monitor atau View 3 HA dengan **`load`**, **`loadpoll`**, **`loaddbg`**, **`loadburst`**, **`loadswap`**, atau **`scan load`**. Kanal beban aktif default (**`#define ENERGY_ENABLE_LOAD 1`** sejak `v2.4.0`). Cek log `[PZEM] load enabled UART1 mux RX=17 TX=16 addr=0xF8` dan status **`Aktif`** di `sensor.samoto_energy_<site>_load_status`.
4. Di dashboard Energi HA (`samoto_energy_{ihf6200,ils6300}_dashboard.yaml`), kartu `custom:power-flow-card-plus` (`entities.home`) sudah membaca langsung `sensor.samoto_energy_<site>_load_power` (`override_state: true`) dengan info sekunder tegangan beban (`load_voltage`).

Jika Serial Monitor menunjukkan `grid enabled` dan `rx=0/25 detail=timeout`:
1. Jalankan perintah **`diag`** dan **`grid`** (yang mencetak `[RAW TX]` dan `[RAW RX]`).
2. Pastikan terminal **`L` dan `N` PZEM-004T benar-benar mendapat tegangan AC 220 V** (`L ↔ +220 V`, `N ↔ −220 V`, karena memberi `5 V` di header TTL saja tidak menghidupkan MCU ukur PZEM).
3. Cek sambungan aktual PLN `5V ↔ 5V`, `GND ↔ GND`, `GPIO32 (TX1) ↔ RX PZEM`, dan `GPIO33 (RX1) ↔ TX PZEM` (atau beban `GPIO16 (TX1) ↔ RX PZEM`, `GPIO17 (RX1) ↔ TX PZEM`; uji `gridswap`/`loadswap` bila hanya LED TX PZEM yang berkedip).
4. Bila optocoupler `PC817` mengalami kebocoran tegangan idle (`5.0 − 3.3 = 1.7 V > Vf`), pasang **BSS138 Level Shifter** (`LV=3.3V`, `HV=5V`) di antara `GPIO16/17` dan PZEM-004T. [Batas tegangan GPIO dari Espressif](https://docs.espressif.com/projects/esp-faq/en/latest/hardware-related/hardware-design.html#what-is-the-voltage-tolerance-of-gpios-of-esp-chips)

Jika desain UART memakai GND bersama, satu sumber DC 5 V stabil boleh mencatu ESP32 dan header komunikasi `5V` PZEM (+ pin `HV` BSS138). Gunakan satu jalur catu masuk ke ESP32. Saat USB komputer memberi daya ke ESP32 untuk Serial Monitor, pisahkan VBUS komputer dari keluaran 5 V adaptor eksternal. [Panduan catu ESP32-DevKitC sebagai rujukan](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32/esp32-devkitc/user_guide.html#power-supply-options)

## A. Titik ukur dan batas penggunaan

| Pengukuran | Data | Sumber |
|---|---|---|
| PLN masuk | V, A, W, Hz, faktor daya, total kWh dan periode | PZEM-004T V3.0 100 A + CT, pada cabang AC input inverter |
| Beban inverter | V, A, W, Hz, faktor daya, total kWh dan periode | PZEM-004T V3.0 100 A + CT kedua, pada keluaran AC yang dipilih |
| Panel surya | V DC, A DC, W, total kWh dan periode | PZEM-017 RS485 + shunt `200 A / 75 mV` (`ENERGY_PV_SHUNT_AMPS=200` `v2.4.2`), satu input PV yang lolos verifikasi |
| Baterai Shoto | SOC, V, A dan W bertanda, arah serta daya charge/discharge | MQTT bridge yang sudah ada, `shoto_bridge/<site>/bank` |

PZEM-004T di jalur input mengukur konsumsi PLN pada cabang inverter yang hanya mengimpor. PZEM-004T melaporkan besaran daya tanpa arah. Instalasi yang dapat mengekspor ke PLN memerlukan meter dua arah untuk memisahkan impor dan ekspor. Meter keluaran mengukur energi yang diterima beban dari semua sumber. Titik keluaran kedua pada inverter dengan lebih dari satu output perlu meter tersendiri bila ingin mengukur keduanya secara independen. Pada dua cabang PLN terpisah, dua counter cabang bisa dipakai untuk total kedua inverter. Jika sudah memakai meter PLN utama untuk total rumah, gunakan angka cabang untuk rincian agar pengukuran yang sama tidak dihitung dua kali.

**PZEM-017 dibatasi hingga 300 V DC.** Datasheet Samoto mencantumkan batas input PV **500 V DC untuk IHF6200** dan **245 V DC untuk ILS6300**. Rating inverter menunjukkan batas desain inverter. Voc string pada suhu terendah yang diperkirakan harus dihitung dari modul dan konfigurasi yang benar-benar terpasang. Profil standar kedua model menonaktifkan PV. Aktifkan hanya setelah teknisi memverifikasi Voc dengan margin terhadap batas meter, rating keseluruhan instalasi, isolasi, proteksi, serta persyaratan PV pada manual Samoto. Untuk string IHF6200 di luar rentang PZEM-017, gunakan sumber read-only dari inverter atau meter DC industri dengan rating yang memadai. Sumber alternatif tersebut perlu integrasi tersendiri.

Pekerjaan PLN dan PV DC dilakukan teknisi panel. Diagram menunjukkan titik ukur dan pin data. Pin terminal daya, proteksi, dan rangkaian shunt mengikuti manual meter serta desain panel untuk unit yang dipasang.

[Samoto IHF6200](https://samoto.co.id/products/ihf-6200/) · [Samoto ILS6300](https://samoto.co.id/products/ils-6300/) · [Peacefair PZEM-017](https://en.peacefair.cn/product/786.html) · [Manual PZEM-017](https://www.rcscomponents.kiev.ua/datasheets/pzem-017%20-datasheet.pdf) · [Manual PZEM-004T V3.0](https://arduino.ua/files/PZEM-004T-V3_0-Datasheet-User-Manual.pdf)

## B. Kebutuhan hardware dan wiring

| Komponen | Per inverter | Untuk dua inverter |
|---|---:|---:|
| ESP32 Dev Kit WROOM-32 untuk monitoring dan catu 5 V stabil | 1 | 2 |
| PZEM-004T **V3.0 100 A** dengan CT bawaan yang cocok untuk PLN | 1 | 2 |
| Antarmuka UART 3,3 V ↔ 5 V yang sesuai per PZEM-004T PLN | 1 | 2 |
| PZEM-017 RS485 dengan shunt `200 A / 75 mV` (atau sesuai string) | 1 jika PV memenuhi syarat | Maksimum 2 |
| XY-K485 auto-direction untuk uji PZEM-017 dengan sumber DC meja tegangan rendah | 1 modul uji | Dapat dipakai bergantian |
| Transceiver RS485 terisolasi dengan kontrol DE dan /RE, sisi logika 3,3 V, serta catu sisi lapangan untuk panel PV | 1 set jika PV aktif | Maksimum 2 set |
| Opsi beban AC OUT dengan RS485 khusus | 1 PZEM-004T V3.0 100 A + CT, 1 XY-K485, 1 Waveshare TTL TO RS485 (C), 1 catu 5 V sisi meter | 2 rangkaian terpisah |
| Enclosure, proteksi, terminal, isolasi dan catu antarmuka sesuai manual | Sesuai panel | Sesuai panel |

Gunakan PZEM-004T pada tahap PLN setelah tahap PV lulus. Kanal beban tetap nonaktif dan tampil `unavailable` di HA. GPIO32/33 disediakan untuk tahap mendatang.

### Lembar wiring

Semua diagram memakai **ESP32 B monitor terpisah** (`samoto_energy_monitor`) yang telah **dipisah dedicated per inverter** (`ihf6200/docs/diagrams/` dan `ils6300/docs/diagrams/`), sementara diagram opsi generik tetap berada di `docs/diagrams/`.

| Lembar | Yang diperlihatkan |
|---|---|
| **Arsitektur lengkap 2 ESP32 (`IHF6200` & `ILS6300`)** | [IHF6200 Energy Monitor](../../ihf6200/docs/diagrams/ihf6200-energy-monitor.svg) · [ILS6300 Energy Monitor](../../ils6300/docs/diagrams/ils6300-energy-monitor.svg) |
| **Wiring utama PLN: PZEM-004T ↔ ESP32 B (Tanpa BSS138)** | [IHF6200 PLN](../../ihf6200/docs/diagrams/ihf6200-pzem-004t-pln.svg) · [ILS6300 PLN](../../ils6300/docs/diagrams/ils6300-pzem-004t-pln.svg) |
| **Wiring beban AC OUT aktual: PZEM-004T #2 ↔ ESP32 B (Tanpa Isolator / BSS138)** | [IHF6200 Load AC OUT](../../ihf6200/docs/diagrams/ihf6200-pzem-004t-load.svg) · [ILS6300 Load AC OUT](../../ils6300/docs/diagrams/ils6300-pzem-004t-load.svg) |
| **Uji meja PV: PZEM-017 ↔ 1× XY-K485 ↔ ESP32 B** | [IHF6200 Uji Meja PV](../../ihf6200/docs/diagrams/ihf6200-pzem-017-bench-xy-k485.svg) · [ILS6300 Uji Meja PV](../../ils6300/docs/diagrams/ils6300-pzem-017-bench-xy-k485.svg) |
| **Wiring panel PV permanen: PZEM-017 + Shunt 200 A** | [IHF6200 Panel PV](../../ihf6200/docs/diagrams/ihf6200-pzem-017-pv.svg) · [ILS6300 Panel PV](../../ils6300/docs/diagrams/ils6300-pzem-017-pv.svg) |
| [Opsi PLN jarak jauh (`>1–2 m`): 2× XY-K485 + Isolator](../diagrams/samoto-energy-pzem-004t-pln-dua-xy-k485.svg) | Opsi generik memakai spare XY-K485 untuk bus RS485 jarak jauh ke PZEM-004T (atau ganti ke PZEM-016). |
| [Opsi beban AC OUT RS485 terisolasi (`1× XY-K485` + Waveshare C)](../diagrams/samoto-energy-pzem-004t-xy-k485.svg) | Opsi alternatif terisolasi galvanik pada kabel beban panjang (wiring aktual langsung tanpa isolator ada pada diagram Load per situs). |

> Panduan & diagram spesifik per unit: **[GUIDE-IHF6200.md](../../ihf6200/docs/GUIDE-IHF6200.md)** · **[GUIDE-ILS6300.md](../../ils6300/docs/GUIDE-ILS6300.md)**

Lembar utama di atas menggambarkan **wiring aktual saat ini (pasca swap `v2.4.7`)**: PLN `PZEM-004T #1` langsung `5V/GND/RX33/TX32` tanpa BSS138, beban AC OUT `PZEM-004T #2` langsung `5V/GND/RX17/TX16` tanpa isolator/BSS138 via `UART1 MUX`, serta `XY-K485` PV `RX←GPIO19 (TX2)`, `TX→GPIO18 (RX2)` pada kedua model dengan adaptor 5 V eksternal di `PZEM-017`.

### Pin komunikasi dan catu

| Titik | Port ESP32 | Pin data | Antarmuka |
|---|---|---|---|
| PZEM-004T PLN | UART1 (MUX), 9600 8N1 | RX GPIO33, TX GPIO32, 5V, GND | Direct TTL aktual **tanpa BSS138** (`5V↔5V`, `GND↔GND`, `TX PZEM↔GPIO33 (RX1)`, `RX PZEM↔GPIO32 (TX1)`, `SHUNT/CT↔L`) + AC 220 V L/N aktif (`v2.4.7`) |
| PZEM-004T beban AC OUT (aktual) | UART1 (MUX), 9600 8N1 | RX GPIO17, TX GPIO16, 5V, GND | Direct TTL aktual **tanpa isolator / BSS138** (`5V↔5V`, `GND↔GND`, `TX PZEM↔GPIO17 (RX1)`, `RX PZEM↔GPIO16 (TX1)`, `CT↔L AC OUT`) + AC 220 V AC OUT aktif (`ENERGY_ENABLE_LOAD 1` default `v2.4.0+`, swap `v2.4.7`) |
| PZEM-017 melalui XY-K485, uji meja | UART2, 9600 8N2 | RX GPIO18, TX GPIO19 (`ENERGY_PV_DE_PIN = -1`, GPIO23 kosong) | RS485 half-duplex auto-direction + catu RS485 `5 V` eksternal |
| PZEM-017 melalui transceiver manual terisolasi, panel | UART2, 9600 8N2 | RX GPIO18, TX GPIO19, `DE+/RE = GPIO23` (`ENERGY_PV_DE_PIN = 23`) | RS485 terisolasi + catu sisi lapangan terpisah |
| Serial Monitor | UART0, 115200 8N1 | GPIO3/GPIO1 melalui USB bawaan board | CLI diagnosa interaktif utuh tidak terputus (`help`, `status`, `diag`, `grid`, `load`, `pv`, `scan`, `raw`, `pins`) |

Pada tiap PZEM-004T, pasang CT pada **satu konduktor fase** dari sirkuit yang sama dengan referensi tegangan meter. Panel bawah diagram memperlihatkan jalur L/N, cabang pengukuran tegangan, dan kabel CT. Proteksi cabang mengikuti rancangan panel. Jalur data membawa TX meter ke RX ESP32 dan TX ESP32 ke RX meter. Cocokkan terminal dan catu dengan manual antarmuka yang dipakai. Pasang CT sesuai prosedur pabrikan pada panel tanpa tegangan.

### Opsi PLN dengan dua XY-K485

Versi diagram PLN memakai `ESP32 UART1 → XY-K485 #1 → RS485 A/B → XY-K485 #2 → isolator UART TTL → PZEM-004T`. Modul kedua mengembalikan sinyal RS485 ke UART TTL. Pengaturan UART1 tetap 9600 8N1 dengan `GPIO17 TX` dan `GPIO16 RX`. [Diagram PLN versi XY-K485](../diagrams/samoto-energy-pzem-004t-pln-dua-xy-k485.svg) · [Manual PZEM-004T V3.0](https://arduino.ua/files/PZEM-004T-V3_0-Datasheet-User-Manual.pdf)

1. Di sisi ESP32, `GPIO17 TX` menuju input TTL XY-K485 #1. Output TTL modul menuju `GPIO16 RX`. Gunakan `3V3` dan `GND` sesuai varian yang sudah diverifikasi.
2. Hubungkan A ke A dan B ke B di antara kedua modul. Diagram memperlihatkan GND header sebagai referensi bus. Pastikan jalur referensi, terminasi, dan beda potensial sesuai desain kelistrikan. Terminal E dibiarkan kosong pada contoh ini. [Panduan desain RS485 Texas Instruments](https://www.ti.com/lit/an/slla272d/slla272d.pdf)
3. Di sisi meter, output TTL XY-K485 #2 lewat kanal isolator menuju RX meter. TX meter lewat kanal balik menuju input TTL XY-K485 #2. Contoh memakai catu lokal 3,3 V untuk modul #2 dan sisi bus isolator. Catu 5 V sisi meter dan GND-nya terpisah dari domain bus. Gunakan isolator, catu, dan proteksi yang dinilai sesuai oleh teknisi untuk instalasi panel.

Kedua XY-K485 memakai auto-direction. Rangkaian pasangan konverter dan isolator ini masih perlu diuji pada perangkat fisik sebelum dipakai untuk pengukuran PLN.

### Beban inverter dengan satu XY-K485

Buat satu rangkaian per inverter. Ambil referensi L/N dan pasang CT pada fase dari **satu cabang AC OUT** yang memberi daya ke beban. Keluaran IHF6200 dan ILS6300 tetap terpisah. [Diagram beban AC OUT](../diagrams/samoto-energy-pzem-004t-xy-k485.svg)

1. Hubungkan `TX GPIO33` ke input TTL XY-K485 dan output TTL-nya ke `RX GPIO32`. Pakai `3V3` dan `GND` dari ESP32 untuk varian XY-K485 yang mendukung logika 3,3 V.
2. Hubungkan `A+ ↔ A+` dan `B− ↔ B−` dari XY-K485 ke **Waveshare TTL TO RS485 (C)** melalui pasangan kabel pilin khusus beban. PZEM-004T V3.0 memakai UART TTL, sehingga konverter terisolasi tersebut mengubah RS485 kembali menjadi TTL. Gunakan bus point-to-point dan tentukan referensi bus serta terminasi sesuai modul dan rancangan panel. [Waveshare TTL TO RS485 (C)](https://www.waveshare.com/ttl-to-rs485-c.htm) · [Manual PZEM-004T V3.0](https://arduino.ua/files/PZEM-004T-V3_0-Datasheet-User-Manual.pdf)
3. Hubungkan `TXD Waveshare → RX PZEM` dan `TX PZEM → RXD Waveshare`. Beri `VCC/GND` Waveshare dan `5V/GND` PZEM dari catu 5 V sisi meter yang terpisah dari ESP32. Pertahankan isolasi dan ikuti label fisik setiap unit.
4. Saat hardware dan pemasangan sudah diverifikasi, `ENERGY_ENABLE_LOAD 1` mengaktifkan kanal `load`. Firmware `v2.3.0` memakai **`UART1 MUX`** di `9600 8N1` (`RX=32`, `TX=33`) bergantian dengan PLN (`16/17`) tanpa memutuskan `UART0` Serial Monitor `115200`. Cek log `load enabled UART1-MUX RX=32 TX=33` dan data valid di `samoto_energy/<site>/load`. Rangkaian ini belum diuji secara fisik.

### Panel PV PZEM-017

Pada sisi DC PZEM-017, diagram vendor menempatkan shunt seri di jalur negatif. Kedua lug besar membawa arus PV. Terminal tegangan `U+` membaca PV positif dan `U−` membaca sisi sumber pada jalur negatif. Kedua kabel sense arus menuju sekrup sense di ujung shunt yang sesuai. Nama terminal pada diagram menunjukkan fungsinya. Cocokkan urutan terminal dengan skema pada selubung unit dan pastikan teknisi menyetujui penempatan shunt pada topologi inverter.

Pada PZEM-017, hubungkan A/B ke pasangan bus transceiver sesuai label kedua modul. Port RS485 pasif dan memerlukan catu 5 V eksternal. Pilih sumber berkapasitas lebih dari 100 mA. Pada instalasi terisolasi, gunakan catu dan referensi GND sisi lapangan serta pertahankan pemisahannya dari GND host. Untuk tegangan ukur di bawah 7 V, vendor meminta catu kerja 5 V independen melalui micro-USB meter. Catu itu terpisah fungsinya dari catu port RS485. Gunakan adaptor yang sesuai untuk catu kerja meter, dengan USB komputer hanya untuk ESP32. [Katalog Peacefair, PZEM-017](https://www.paulobrites.com.br/wp-content/uploads/2021/05/Peacefair-catalogo.pdf#page=16)

Pada transceiver RS485 manual, hubungkan DI ke TX, RO ke RX, serta DE dan /RE ke GPIO23. Gunakan transceiver dengan kondisi menerima saat ESP32 reset. Pisahkan bus meter dari RS485 BMS dan Pylontech. PV memakai UART2 dengan urutan pin `RX GPIO18 / TX GPIO19` pada kedua model. Dalam tahap USB, PV dan PLN, UART0 terus menangani Serial Monitor 115200. GPIO23 kembali LOW setelah pengiriman permintaan.

### Wiring uji meja PZEM-017 dengan XY-K485

Gunakan varian XY-K485 auto-direction dengan logika 3,3 V yang sudah diverifikasi, seperti unit yang didokumentasikan untuk bridge. XY-K485 ini non-isolated. Untuk string PV aktual, teknisi menentukan isolasi dan proteksi seluruh jalur ukur dan komunikasi. [Referensi modul bridge](GUIDE-A-DIY.md#a011-peringatan-keras-khusus-xy-k485-jangan-dilanggar) · Diagram uji meja: [IHF6200](../../ihf6200/docs/diagrams/ihf6200-pzem-017-bench-xy-k485.svg) · [ILS6300](../../ils6300/docs/diagrams/ils6300-pzem-017-bench-xy-k485.svg)

| Dari | Ke | Fungsi |
|---|---|---|
| ESP32 `TX GPIO19` | `RX` (`RXD`) XY-K485 | Kirim permintaan Modbus |
| `TX` (`TXD`) XY-K485 | ESP32 `RX GPIO18` | Baca respons Modbus |
| ESP32 `3V3`/`5V` dan `GND` | `VCC` dan `GND` XY-K485 | Catu dan referensi XY-K485 (wiring aktual tersolder) |
| XY-K485 `A+` dan `B−` | `A` dan `B` port RS485 PZEM-017 | Pasangan diferensial |
| Adaptor 5 V eksternal (`+5V` / `−GND`) | `5V` dan `GND` port RS485 PZEM-017 | Catu komunikasi meter |
| `GPIO23` dan terminal `E` XY-K485 | Kosong pada uji meja | Arah ditangani modul. E adalah terminal opsional untuk shield/earth sesuai varian. |

Ikuti fungsi input dan output TTL pada papan yang dipakai. Sebagian varian menamai `TXD/RXD` dari sudut pandang MCU. Verifikasi pemetaan dan level keluaran sebelum menyambung ke GPIO. Gunakan referensi port RS485 sesuai manual modul. Terminal `E` dibiarkan kosong pada uji meja dan jalur catu 5 V kembali ke terminal `GND` port meter. Diagram ini berfokus pada data dan catu komunikasi. Terminal ukur DC serta sense shunt mengikuti manual PZEM-017.

### Satu ESP32 WROOM-32 dengan SC16IS752

Bagian ini hanya berlaku jika operator memilih menggabungkan bridge dan monitor ke satu ESP32. Instalasi dua ESP32 memakai dua UART hardware per board. SC16IS752, ISO3082DW, dan ISO7721D adalah komponen pilihan untuk rancangan migrasi ini. Untuk instalasi sekarang, ikuti pemetaan UART bridge dan monitor masing-masing. Pada WROOM-32 klasik, pasangan GPIO26/27 melayani inverter di ESP32 bridge, sedangkan di ESP32 monitor jalur PV memakai GPIO18 (RX) / GPIO19 (TX). Pasangan GPIO17/16 melayani Shoto di ESP32 bridge dan melayani PLN di ESP32 monitor.

Diagram ini mempertahankan pin **ESP32 DevKit WROOM-32 klasik** untuk kedua XY-K485. GPIO26 dan GPIO27 membentuk satu UART inverter. Pada ESP32-S3 DevKitC, GPIO26 dan GPIO27 umumnya dipakai untuk flash atau PSRAM, sehingga jalur ini perlu dipetakan ulang untuk varian S3. [GPIO ESP32-S3 dari Espressif](https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/api-reference/peripherals/gpio.html)

| Jalur | Kirim dari controller | Terima ke controller | Antarmuka ke perangkat |
|---|---|---|---|
| Samoto · UART1 | `GPIO26 TX → TXD/IN XY-K485 INV` | `RXD/OUT XY-K485 INV → GPIO27 RX` | A+ ke pin 2 dan B− ke pin 1 pada port BMS Samoto yang sudah dicocokkan |
| Shoto · UART2 | `GPIO17 TX → TXD/IN XY-K485 BAT` | `RXD/OUT XY-K485 BAT → GPIO16 RX` | A+ ke pin 1 dan B− ke pin 2 RS485A pack pertama pada SD-BA430 yang diverifikasi. Cek varian Shoto. |
| PV · UART A SC16IS752 | `TXDA → D ISO3082DW` | `R ISO3082DW → RXDA` | RS485 `A → A`, `B → B`, 9600 8N2, dengan GND referensi di sisi bus |
| PLN · UART B SC16IS752 | `TXDB → INB ISO7721D`, lalu `OUTB → RX PZEM` | `TX PZEM → INA ISO7721D`, lalu `OUTA → RXDB` | UART TTL, 9600 8N1, dengan level 3,3 V di sisi expander dan 5 V di sisi meter |

`TXD/IN` dan `RXD/OUT` mengacu pada unit XY-K485 dalam diagram bridge. Cocokkan fungsi pada varian yang dipakai sebelum memberi catu. Kedua modul memakai `3V3-L` dan `GND-L`. Terminal `E` kosong pada konfigurasi ini. Gunakan dua bus RS485 fisik terpisah untuk bridge. [Patch cord Samoto](../diagrams/patchcord-xy-k485-samoto.svg) · [Patch cord Shoto](../diagrams/patchcord-xy-k485-shoto.svg) · [Cascade Shoto](../diagrams/shoto-cascade.svg)

Komponen sesuai diagram dan harga acuan 30 November 2026. Harga belum termasuk ongkir, pajak, dan PCB untuk IC SMD.

| Fungsi | Barang yang dipesan | Listing |
|---|---|---|
| Dua UART tambahan | **Waveshare Serial Expansion HAT SKU 15667**, modul SC16IS752 dengan keluaran UART TTL | [Waveshare US$12,99](https://www.waveshare.com/product/serial-expansion-hat.htm) |
| Isolator TTL PLN | **TI ISO7721DR**, IC lepas SOIC-8 narrow, paket D, output default HIGH | [LCSC C366164 US$0,83 per buah](https://www.lcsc.com/product-image/C366164.html?whichImg=pcb) · [TI ISO7721DR](https://www.ti.com/product/ISO7721/part-details/ISO7721DR) |
| Transceiver RS485 PV | **TI ISO3082DWR**, IC lepas SOIC-16 wide, paket DW | [Shopee greenergy Rp25.000](https://shopee.co.id/ISO3082-ISO3082DWR-IS03082-SOIC-16-Transceivers-i.14976147.42058612556?extraParams=%7B%22display_model_id%22%3A285725251911%2C%22model_selection_logic%22%3A3%7D) · [TI ISO3082DWR](https://www.ti.com/product/ISO3082/part-details/ISO3082DWR) |

Huruf `R` di akhir nomor pemesanan menunjukkan kemasan tape-and-reel. Pinout tetap mengikuti paket D atau DW pada diagram. Untuk PLN, pilih ISO7721DR dengan output default HIGH dan dua arah berlawanan. Varian `ISO7721FDR` default LOW. Untuk PV, TI mencatat ISO3082DW sebagai obsolete dan ISO3082DWR sebagai aktif. Kedua IC perlu PCB dengan footprint sesuai dan pemisahan sisi isolasi. [Datasheet ISO7721](https://www.ti.com/lit/ds/symlink/iso7721.pdf) · [Status ISO3082DW](https://www.ti.com/product/ISO3082/part-details/ISO3082DW)

1. **ESP32 ke SC16IS752.** Diagram memakai Waveshare Serial Expansion HAT sebagai acuan konkret. Hubungkan `GPIO21 SDA → pin fisik 3`, `GPIO22 SCL → pin fisik 5`, `3V3-L → pin fisik 1`, dan `GND-L → pin fisik 6`. HAT bekerja pada 3,3 V dan memakai frekuensi kristal 14,7456 MHz. Untuk HAT dengan A0/A1 default ke 3,3 V, pindai alamat I²C `0x48` dalam format 7-bit. Mulai dari 100 kHz dengan kabel pendek dan pull-up HAT ke 3,3 V. Diagram memakai polling, sehingga IRQ kosong. Untuk papan SC16IS752 lain, ikuti label dan skema unit untuk mode I²C, catu, pull-up, alamat, dan frekuensi kristal. Pin fisik HAT dan nomor kaki IC mengacu pada dua hal berbeda. [Manual HAT Waveshare](https://files.waveshare.com/upload/7/78/Serial_Expansion_HAT_User_Manual_EN.pdf) · [Datasheet SC16IS752](https://www.nxp.com/docs/en/data-sheet/SC16IS752_SC16IS762.pdf)
2. **Kanal A untuk PV.** Gunakan ISO3082DW sebagai transceiver RS485 half-duplex terisolasi. Hubungkan GPIO23 ke `DE` pin 5 dan `/RE` pin 4, dengan pull-down 10 kΩ ke `GND-L` agar mulai dalam mode terima. Hubungkan `VCC1` pin 1 ke `3V3-L`, dan kaki `GND1` 2, 7, 8 ke `GND-L`. Hubungkan `VCC2` pin 16 dan pin `5V` komunikasi PZEM-017 ke **5V-PV**. Kaki `GND2` 9, 10, 15 dan `GND` komunikasi PZEM-017 memakai **GND-PV**. Gunakan kapasitas catu yang mencakup kebutuhan port meter dan transceiver. Pasang 100 nF dari tiap VCC ke GND sisinya, dekat IC. Pin 11 dan 14 NC. Gunakan pasangan pilin A/B dan cocokkan polaritas serta terminasi dengan modul fisik. Firmware mengaktifkan GPIO23 hanya saat mengirim dan menunggu FIFO **serta register geser TX** kosong sebelum kembali menerima. [ISO3082DW](https://www.ti.com/lit/ds/symlink/iso3082.pdf) · [Manual PZEM-017](https://downloads.vodnici.net/uploads/wpforo/attachments/214/6221-Peacefair-PZEM-003-DC-elektromr.pdf)
3. **Kanal B untuk PLN.** Pada ISO7721D paket SOIC-8, sambungkan `TXDB → INB` pin 3, `OUTB` pin 6 ke `RX` meter, `TX` meter ke `INA` pin 7, dan `OUTA` pin 2 ke `RXDB`. `VCC1` pin 1 dan `GND1` pin 4 memakai `3V3-L`/`GND-L`. `VCC2` pin 8 dan `GND2` pin 5 memakai **5V-PLN/GND-PLN**, bersama header `5V/GND` meter. Pasang 100 nF pada masing-masing sisi. Pilih ISO7721D dengan output default HIGH agar UART idle HIGH. [ISO7721D](https://www.ti.com/lit/ds/symlink/iso7721.pdf) · [Manual PZEM-004T](https://arduino.ua/files/PZEM-004T-V3_0-Datasheet-User-Manual.pdf)
4. **Catu dan pengujian.** `GND-L`, `GND-PV`, dan `GND-PLN` adalah tiga domain. Gunakan catu meter terisolasi dengan keluaran yang independen. Catu 5 V pada USB hanya untuk ESP32. Verifikasi kapasitas regulator 3,3 V untuk semua modul sisi logika. Teknisi memeriksa instalasi, isolasi, proteksi dan rating sebelum memasang rangkaian di panel. Untuk pengukuran, ikuti titik ukur PV dan shunt ([IHF6200](../../ihf6200/docs/diagrams/ihf6200-pzem-017-pv.svg) · [ILS6300](../../ils6300/docs/diagrams/ils6300-pzem-017-pv.svg)) dan [AC IN PLN dan CT](../diagrams/samoto-energy-pzem-004t-pln-dua-xy-k485.svg). Kedua lembar titik ukur memakai antarmuka komunikasi masing-masing. Untuk rancangan gabungan 1-MCU dengan SC16IS752, ikuti spesifikasi pin I²C di atas pada sisi data.

Mulai dengan uji I²C dan baca kedua meter di meja. Gunakan firmware gabungan yang memprioritaskan respons inverter, menjaga fungsi bridge tetap read-only ke Shoto, dan mempertahankan fail-closed saat data BMS kedaluwarsa. Uji timeout meter dan reconnect MQTT sambil memantau latensi bridge. Firmware monitor yang ada memakai UART ESP32 langsung. Rancangan SC16IS752 ini belum diterapkan dan belum diuji fisik.

## C. Build dan instal firmware

1. Untuk **Arduino IDE**, pilih sketch sesuai inverter dari tabel di bawah. Di folder sketch yang dipilih, siapkan **`energy_local.h`** dari `energy_local.example.h`. Gunakan file lokal tiap sketch untuk setelan meter, PV, Wi-Fi/MQTT, serta OTA (`ENERGY_ENABLE_OTA = 1`, `ENERGY_OTA_PORT = 3232`, `ENERGY_OTA_PASSWORD`) masing-masing inverter. Git mengabaikan semua file `energy_local.h` tersebut.
2. Biarkan kedua baris `ENERGY_SITE_*` dalam `energy_local.h` berupa komentar. Sketch bernama menentukan profil. Instal **PubSubClient**, pilih **ESP32 Dev Module**, **DIO**, **40 MHz**, upload **115200**, dan pilih port USB ESP32 monitor untuk upload pertama (atau pilih **Network Port** `samoto-energy-ihf6200 at <IP>` / `samoto-energy-ils6300 at <IP>` untuk upload **OTA** berikutnya setelah `v2.1.0`+ terpasang).
3. Untuk **PlatformIO**, gunakan folder sketch masing-masing model (`ihf6200/firmware/samoto_energy_monitor_ihf6200` atau `ils6300/firmware/samoto_energy_monitor_ils6300`) dan siapkan `energy_local.h` di folder tersebut. Biarkan kedua baris `ENERGY_SITE_*` berupa komentar. Gunakan environment USB (`energy_ihf6200` / `energy_ils6300`) untuk flash awal atau environment OTA (`energy_ihf6200_ota` / `energy_ils6300_ota`) untuk upload lewat Wi-Fi LAN:

   ```bash
   # Upload USB awal
   pio run -d ihf6200/firmware/samoto_energy_monitor_ihf6200 -e energy_ihf6200 -t upload
   pio run -d ils6300/firmware/samoto_energy_monitor_ils6300 -e energy_ils6300 -t upload

   # Upload OTA LAN-only (setelah v2.1.0 berjalan di Wi-Fi yang sama)
   pio run -d ihf6200/firmware/samoto_energy_monitor_ihf6200 -e energy_ihf6200_ota -t upload
   pio run -d ils6300/firmware/samoto_energy_monitor_ils6300 -e energy_ils6300_ota -t upload
   ```

   **Troubleshooting OTA Arduino IDE 2.x Windows (`espota.exe: invalid int value: '{upload.port.properties.port}'`):** Jika Arduino IDE 2.x gagal mengisi `{upload.port.properties.port}` pada `tools.esp_ota.upload.pattern` (`platform.txt`):
   - Pastikan **Tools → Port** memilih **COMx** bila ingin upload kabel USB, atau memilih **Network port (`at <IP>`)** aktif bila ingin upload OTA.
   - Untuk langsung mem-flash `.bin` hasil compile sekarang juga via CMD/PowerShell, jalankan `espota.exe -r -i <IP_ESP32> -p 3232 -f "<path_ke_sketch.ino.bin>"` (atau pakai `pio run -e energy_*_ota -t upload --upload-port <IP_ESP32>`).
   - Untuk perbaikan permanen di Arduino IDE 2.x Windows, tambahkan file `platform.local.txt` di folder core ESP32 (`C:\Users\<USER>\AppData\Local\Arduino15\packages\esp32\hardware\esp32\<VERSI>\platform.local.txt`) berisi `tools.esp_ota.upload.pattern={cmd} -i {upload.port.address} -p 3232 --auth={upload.field.password} -f "{build.path}/{build.project_name}.bin"` lalu restart Arduino IDE (izinkan juga UDP `5353` mDNS di Windows Firewall & pastikan 1 subnet Wi-Fi).
   - **Untuk macOS terminal tanpa bergantung mDNS:** jalankan `./tools/ota_upload_mac.sh <energy-ils6300|energy-ihf6200> <IP_ESP32>` (gunakan `--no-compile` untuk langsung upload `.bin` cache).
   - **Statistik Hemat Biaya Rupiah (Daily & Monthly):** Atur `input_number.samoto_energy_<site>_pln_tariff_rp` (default `1444.7 Rp/kWh` resmi R-1/TR `1.300–2.200 VA`, dapat disesuaikan ke tarif efektif PPJ/admin) pada Tab **Energi** dashboard HA; perhitungan memakai `max(Load AC − Grid AC, 0)` agar rugi inverter/baterai tidak dihitung ganda.

4. Setelan default `0xF8` adalah alamat umum Peacefair untuk **satu meter pada satu jalur**. Jika meter unit tertentu memerlukan alamat unicast, isi `ENERGY_GRID_ADDR` atau `ENERGY_PV_ADDR` sesuai alamat aktual. Firmware membaca register meter tanpa mengatur alamat atau shunt.
5. Dengan PV aktif, build menolak Voc kosong, 300 V atau lebih, serta nilai di atas batas input model. Validasi firmware berlaku pada konfigurasi dan telemetri. Proteksi elektrik berada pada desain instalasi. Meter perlu melaporkan kode shunt valid (`50`/`100`/`200`/`300 A`) pada register holding `0x0003`, dan firmware `v2.4.2+` otomatis menskalakan arus, daya, dan energi terhadap `ENERGY_PV_SHUNT_AMPS` (default **`200 A`**) tanpa menulis EEPROM meter.
6. Saat malam hari, pembacaan PV 0 W tampil bila meter masih mengirim pengukuran valid. Ketika meter kehilangan catu dan berhenti melapor, kanal menjadi `unavailable`. Pada kondisi sumber = PLN (`Battery = 0 W`, `PV = 0 W`), selisih `PLN > Beban` sebesar `~20–60 W` adalah fisik konsumsi internal/rugi bypass inverter + toleransi CT (`v2.4.3` menambahkan `grid_status`, `grid_load_gap_power`, `grid_load_balance_status`, `1×` retry transien `UART1 MUX`, serta opsi `ENERGY_GRID_CT_SCALE` / `ENERGY_LOAD_CT_SCALE` di `energy_local.h`). Jangan menempel entitas `pv_status`/`pv_power`/`pv_current` ke kartu `Power Grid`.

| Profil | Sketch Arduino IDE | MQTT client ID | Prefix meter | Sumber baterai |
|---|---|---|---|---|
| IHF6200 | [samoto_energy_monitor_ihf6200.ino](../../ihf6200/firmware/samoto_energy_monitor_ihf6200/samoto_energy_monitor_ihf6200.ino) | `samoto-energy-ihf6200` | `samoto_energy/ihf6200` | `shoto_bridge/ihf6200/bank` |
| ILS6300 | [samoto_energy_monitor_ils6300.ino](../../ils6300/firmware/samoto_energy_monitor_ils6300/samoto_energy_monitor_ils6300.ino) | `samoto-energy-ils6300` | `samoto_energy/ils6300` | `shoto_bridge/ils6300/bank` |

**Jika kompilasi berhenti pada `ENERGY_SITE`**, sketch umum `samoto_energy_monitor.ino` memerlukan satu macro profil aktif di `energy_local.h` saat dibuka langsung di Arduino IDE. Pesan lama `Select exactly one ENERGY_SITE profile` muncul ketika kedua macro berupa komentar atau keduanya aktif. Pindah ke sketch bernama dan biarkan kedua macro di file lokal tetap dikomentari.

Firmware membaca input register meter dengan `04H` dan memeriksa setelan shunt PZEM-017 dengan `03H`. Pemeriksaan alamat, panjang data, CRC, dan rentang dilakukan sebelum publish. Topik MQTT memakai `<prefix>/status`, `<prefix>/grid`, `<prefix>/load`, dan `<prefix>/pv`. Telemetri dikirim secara non-blocking setiap sekitar 2 detik (`ENERGY_POLL_MS`, default `2000 ms` sejak `v2.1.1`) tanpa retensi. Status perangkat memakai LWT retained. Ketika pembacaan gagal, meter dikirim dengan `ok=false` dan alasan. HA menandai meter unavailable dan memakai expiry 20 detik bila pesan berhenti. Untuk data baterai, HA memakai `valid`, `has_telem`, LWT bridge dan expiry 15 detik. Daya (+) berarti charge, daya (−) berarti discharge. Kode monitor hanya mengirim telemetri MQTT.

### Verifikasi broker & Serial Monitor CLI (`115200 baud`) setelah upload

Buka **Serial Monitor 115200** (akhiran baris Newline / Both NL & CR) pada ESP32 B monitor. Saat boot, `[ENERGY]` menampilkan Client ID, versi firmware (`v2.1.1`), prefix MQTT dan kode reset. `[PZEM]` menampilkan pin UART, alamat meter, serta status kanal. Saat Wi-Fi tersambung, `[OTA] Ready host=samoto-energy-<site>.local ip=... port=3232` muncul otomatis. **Mulai `v2.1.1`, `runPollCycle()` berjalan non-blocking sehingga Serial CLI dan OTA tetap responsif `< 5 ms` meski ada kanal PZEM yang sedang timeout.**

#### Daftar Perintah Serial CLI (`samoto_energy_monitor`)

| Perintah | Fungsi |
|---|---|
| `help` | Menampilkan daftar semua perintah CLI dan ringkasan pemakaian. |
| `status` | Ringkasan profil site, versi, uptime, heap, status Wi-Fi/MQTT, serta metrik & counter `ok/err` untuk `GRID`, `PV`, dan `LOAD`. |
| `diag` | Diagnosa mendalam per kanal: UART, pin, `DE`, jumlah `timeout`/`crc`/`other`, `rtt_ms`, `age_ms`, kode shunt PV, frame `TX`/`RX` hex terakhir, plus checklist hardware otomatis bila `timeout`. |
| `grid [addr]` | Uji baca 1× seketika ke **PZEM-004T PLN** (`UART1 MUX`, `RX=33`, `TX=32`, 9600 8N1) beserta frame `[RAW TX]`/`[RAW RX]` hex dan hasil dekode `V/A/W/Wh/Hz/PF/alarm` (bisa dipakai meski `ENERGY_ENABLE_GRID 0`). |
| `gridswap` | Menukar pin `RX↔TX` PLN (`GPIO33↔GPIO32`) di software secara live **tanpa melepas solderan**, lalu menguji baca `PLN`. |
| `gridburst` | Mengirim 25× request *read-only* `AC 0x04` pada kanal **PLN** beruntun untuk memeriksa kabel TX/RX, kedipan LED RX/TX, dan respons meter. |
| `load [addr]` | Uji baca 1× seketika ke **PZEM-004T Beban AC OUT** (`UART1 MUX`, `RX=17`, `TX=16`, 9600 8N1) beserta frame `[RAW TX]`/`[RAW RX]` hex & `[LOAD DBG]`. |
| `loadpoll` | Poll **LOAD power** sekarang lewat `UART1 MUX` + publish ke MQTT `samoto_energy/<site>/load` + cetak frame raw & `[LOAD DBG]`. |
| `loaddbg` | Toggle mode **debug LIVE khusus LOAD power** (`ON`/`OFF`): setiap siklus poll `2000 ms` mencetak `[RAW TX]`/`[RAW RX]` + `[LOAD DBG]` tanpa membanjiri kanal GRID/PV. |
| `loadswap` | Menukar pin `RX↔TX` LOAD (`GPIO17↔GPIO16`) di software secara live **tanpa melepas solderan**, lalu menguji baca `LOAD`. |
| `loadburst` | Mengirim 25× request *read-only* `AC 0x04` pada kanal **LOAD** beruntun untuk memeriksa kabel TX/RX, optocoupler `PC817`, dan respons meter. |
| `pv [addr]` | Uji baca 1× seketika ke **PZEM-017 PV** (`UART2` 9600 8N2) membaca register shunt `0x0003` + telemetri DC (`V/A/W/Wh/ovAlarm/uvAlarm`) beserta `[RAW TX]`/`[RAW RX]` (bisa dipakai meski `ENERGY_ENABLE_PV 0`). |
| `pvswap` | Menukar pin `RX↔TX` UART2 (`GPIO18↔GPIO19`) di software secara live **tanpa melepas solderan**, lalu menguji baca `PV` (jika berhasil, balikkan urutan `ENERGY_PV_RX`/`ENERGY_PV_TX` di `energy_local.h`). |
| `pvburst` | Mengirim 25× request *read-only* `PvShunt` beruntun (~1,5 detik) agar kedipan LED `TX` pada `XY-K485` mudah terlihat saat diagnosa. |
| `poll` | Memaksa 1 siklus polling penuh + publish MQTT seketika. |
| `scan [grid\|load\|pv]` | Memindai alamat Modbus *read-only* (`0xF8` dan `0x01..0x10`) di UART1 MUX (`grid`/`load`) dan/atau UART2 (`pv`) untuk menemukan meter yang merespons. |
| `raw` | Toggle log heksadesimal mentah `[RAW TX]` & `[RAW RX]` pada setiap transaksi Modbus. |
| `autolog` | Toggle log periodik `[PZEM]` tiap siklus poll (`ENERGY_POLL_MS`, default `2000 ms`) di Serial Monitor (`ON`/`OFF`). |
| `pins` | Mencetak peta pin ESP32 B, wiring langsung **PZEM-004T (PLN, tanpa BSS138)**, dan **XY-K485 / 5V RS485 (PV)** langsung di layar. |
| `net` / `mqtt` | Status Wi-Fi (`SSID`, `IP`, `RSSI`), MQTT (`host`, `client`, `online`, `rc`), dan OTA (`host`, `port`, `auth`, `ready`); `mqtt republish` mengirim ulang konfigurasi HA discovery. |
| `resetdiag` | Mengnolkan semua counter diagnostik (`ok/err/timeout/crc`) tanpa restart. |
| `reboot` | Merestart ESP32 B dengan bersih. |

```text
[WiFi] Connected IP=192.0.2.20 RSSI=-58 dBm
[MQTT] Connected to 192.168.10.250:1883 client=samoto-energy-ihf6200
[MQTT] Published samoto_energy/ihf6200/status=online (retained)
[MQTT] Discovery published topic=homeassistant/binary_sensor/samoto_energy_ihf6200/connectivity/config (retained)
[PZEM] grid addr=0xF8 func=0x04 rx=0/25 rtt=351ms reason=invalid_read detail=timeout
```

- `[WiFi]` mencatat status saat menunggu, lalu IP dan RSSI saat tersambung.
- `[MQTT]` mencatat percobaan koneksi, putus, koneksi ulang dan kegagalan publish. Contoh `rc=-2` menandakan koneksi TCP gagal, `rc=-3` koneksi ditutup broker (*sering karena ada perangkat/ESP32 kedua di jaringan yang memakai `client_id` sama* — *session takeover* setiap 5 detik), `rc=-4` timeout MQTT, dan `rc=4` atau `5` penolakan autentikasi atau izin. Firmware menampilkan `[MQTT] HINT` beserta MAC/IP bila putus `< 3 detik` setelah konek dan melanjutkan percobaan koneksi dengan interval minimum 5 detik sejak percobaan sebelumnya.
- `[PZEM]` mencetak nilai kanal aktif yang valid saat polling MQTT berjalan. Contoh terakhir menunjukkan kanal PLN sudah diaktifkan dan meter belum membalas. `short_frame` berarti jawaban terpotong. `address`, `function`, `byte_count`, `crc` dan `out_of_range` membantu menelusuri isi jawaban. Potongan respons yang diterima dicetak dalam heksadesimal pada kegagalan.
- `[HEALTH]` mencetak uptime, sisa heap, RSSI, dan jumlah koneksi MQTT berhasil setiap `30 detik` saat ada kanal aktif (atau setiap `15 detik` bila `GRID/PV/LOAD` seluruhnya nonaktif) agar Serial Monitor tetap terlihat hidup.

Untuk memeriksa koneksi dari Home Assistant, buka **Settings → Devices & services → MQTT → Configure → Listen to a topic**. Dengarkan `samoto_energy/ihf6200/#` atau `samoto_energy/ils6300/#` selama sekitar 10 detik. [Cara memakai listener MQTT](https://www.home-assistant.io/integrations/mqtt/#testing-your-setup)

| Pesan broker | Arti |
|---|---|
| `/status` berisi `online` dan `/grid`, `/load`, atau `/pv` terus masuk | ESP32 tersambung dan menerbitkan telemetri. Pesan status tersimpan di broker, sehingga pesan berkala memberi bukti pengiriman saat ini. |
| `homeassistant/binary_sensor/<id>/connectivity/config` berisi konfigurasi retained | HA dapat mendaftarkan perangkat dan entitas konektivitas meski ESP32 belum memiliki meter. |
| `/grid` atau `/load` berisi `{"ok":false,"reason":"invalid_read"}` | Pembacaan PZEM-004T pada kanal itu belum valid. Saat meter terpasang, cocokkan daya meter, kabel data dan alamat dengan diagram serta konfigurasi lokal. Entitas meter di HA tampil `unavailable` selama data invalid. |
| Kanal meter berisi `{"ok":false,"reason":"disabled"}` | Kanal belum diaktifkan pada firmware. Ini adalah kondisi yang diharapkan untuk ketiga kanal saat uji USB. |

Pada 29 November 2026 sekitar 19:28 WIB, build sebelum komisioning bertahap sudah mengirim `online` dan telemetri. Saat itu kanal PLN dan beban dipolling dan melaporkan `invalid_read`, sedangkan PV melaporkan `disabled`. Pengguna kemudian mengonfirmasi ESP32 masih tanpa sambungan PZEM.

## D. Tambahkan paket serta dashboard Home Assistant

Firmware mendaftarkan entitas konektivitas melalui MQTT Discovery pada tahap 1. Paket YAML pada tahap 2 menambahkan sensor dan Utility Meter. Keduanya memakai identitas perangkat MQTT yang sama. Sesudah memuat paket, cari `sensor.samoto_energy_ihf6200_pv_status` atau varian ILS6300 di **Developer Tools → States**.

Folder `homeassistant/packages/` di repositori adalah sumber file. Salin paket ke `/config/packages/` melalui File Editor atau akses berkas HAOS. Sensor dari paket akan bergabung ke perangkat MQTT tahap 1 setelah HA memuat konfigurasi.

| Unit | Paket HA | Dashboard |
|---|---|---|
| IHF6200 | [samoto_energy_ihf6200.yaml](../../ihf6200/homeassistant/packages/samoto_energy_ihf6200.yaml) | [samoto_energy_ihf6200_dashboard.yaml](../../ihf6200/homeassistant/dashboards/samoto_energy_ihf6200_dashboard.yaml) |
| ILS6300 | [samoto_energy_ils6300.yaml](../../ils6300/homeassistant/packages/samoto_energy_ils6300.yaml) | [samoto_energy_ils6300_dashboard.yaml](../../ils6300/homeassistant/dashboards/samoto_energy_ils6300_dashboard.yaml) |

### Tampilan dashboard

PNG berikut dirender dari YAML di atas menggunakan kartu dan tab bawaan Home Assistant, pada lebar desktop 1440 piksel dengan tema terang. Angka dan histori menggunakan data simulasi.

| Dashboard | Langsung | Energi |
|---|---|---|
| IHF6200 | [Buka PNG Langsung](../../ihf6200/docs/screenshots/samoto-energy-ihf6200-langsung.png) | [Buka PNG Energi](../../ihf6200/docs/screenshots/samoto-energy-ihf6200-energi.png) |
| ILS6300 | [Buka PNG Langsung](../../ils6300/docs/screenshots/samoto-energy-ils6300-langsung.png) | [Buka PNG Energi](../../ils6300/docs/screenshots/samoto-energy-ils6300-energi.png) |

### Instalasi paket dan dashboard

1. Salin paket inverter yang sedang dikerjakan ke **`/config/packages/`** pada HA yang sudah memiliki integrasi MQTT. Di konfigurasi instalasi HA Anda, aktifkan package include bila belum ada. Jika sudah ada blok `homeassistant:`, gabungkan kunci `packages` ke blok itu.

   ```yaml
   homeassistant:
     packages: !include_dir_named packages
   ```

2. Jalankan **Developer Tools → YAML → Check configuration**. Setelah hasil valid, **Restart Home Assistant** penuh (wajib agar paket MQTT & `utility_meter` termuat; bila hanya mengandalkan MQTT Discovery, HA hanya membuat `binary_sensor.samoto_energy_<site>_connectivity` / `Koneksi monitor: Connected` sedangkan seluruh sensor & kartu dashboard akan menampilkan ***Entity not found***). Paket memakai `default_entity_id` untuk nama dashboard, jadi pastikan versi HA mendukung kunci tersebut. Periksa sensor dengan prefix `samoto_energy_ihf6200_` dan `samoto_energy_ils6300_` di Developer Tools → States.
3. Di **Settings → Dashboards**, buat dashboard manual baru untuk inverter yang sedang diuji. Buka **Edit → Raw configuration editor**, tempel YAML dashboard yang sesuai, lalu simpan. View **Langsung** berisi meter dan grafik daya 24 jam. View **Energi** berisi kWh total, harian, bulanan dan tahunan. View **Serial Monitor** (sejak firmware **`v2.2.0`**) menyediakan kontrol *Maintenance Unlock* 300 s, input perintah CLI (`text.*_serial_cmd`), dropdown preset cepat (`select.*_serial_preset`), switch `Live Stream`, tombol `Clear`, dan layar terminal `markdown` dari topik `samoto_energy/<site>/console` (pastikan `recorder.exclude.entity_globs` memuat `sensor.*_serial_console`).
4. Opsional untuk Energy Dashboard bawaan. Tambahkan `sensor.samoto_energy_<site>_grid_energy` sebagai impor PLN dan `sensor.samoto_energy_<site>_pv_energy` sebagai produksi surya setelah masing-masing sumber tervalidasi. Gunakan sensor `*_energy` dari counter kumulatif. Entity periode dari Utility Meter dipakai di dashboard per inverter. Gunakan satu sumber untuk satu batas pengukuran dan pertahankan Recorder untuk sensor energi.

[Home Assistant Packages](https://www.home-assistant.io/docs/configuration/packages/) · [MQTT Sensor](https://www.home-assistant.io/integrations/sensor.mqtt/) · [Utility Meter](https://www.home-assistant.io/integrations/utility_meter/) · [Home Assistant Energy](https://www.home-assistant.io/docs/energy/)

## E. Checklist verifikasi

- [ ] MQTT memperlihatkan dua prefix dan Client ID terpisah. Dashboards membuka unit masing-masing dan data BMS sesuai bank yang terpasang.
- [ ] Cocokkan V, A, W, faktor daya dan Hz meter PLN dan beban AC OUT (`PZEM-004T #2`) dengan alat acuan pada saat konsumsi stabil. Jika beban belum dipasang atau gagal terbaca, periksa **Status pengukuran** (`sensor.samoto_energy_<site>_load_status`).
- [ ] Bandingkan PV V/A/W pada siang hari dan kWh meter dengan sumber acuan untuk PV yang telah divalidasi. Jika PV ditolak atau belum diaktifkan, periksa **Status pengukuran**.
- [ ] Cocokkan arah daya baterai. Charge menghasilkan W positif dan discharge menghasilkan W negatif pada histori. Dashboard menampilkan besaran charge dan discharge secara terpisah.
- [ ] Putuskan komunikasi satu meter pada uji commissioning dan periksa hanya kanal tersebut menjadi unavailable. Uji pemulihan. Daya dan energi telemetri yang gagal terbaca tidak diisi dengan nol.
- [ ] Cek Utility Meter pada pergantian periode sesuai zona waktu HA. Nilai dimulai saat paket dipasang dan periode pertama bisa parsial. `periodically_resetting: false` memungkinkan HA memakai selisih terhadap pembacaan valid terakhir setelah offline. Bila meter mati selama pergantian periode, data agregat saat tersambung kembali tidak bisa direkonstruksi per timestamp.
- [ ] Pantau **Total meter** ketika mendekati batas datasheet sekitar 10.000 kWh. Kolom ini mengikuti counter fisik. Perilaku meter di ujung rentang perlu diperiksa pada unit. Catat angka terakhir sebelum perawatan atau penggantian meter untuk audit statistik.
- [ ] Periksa firmware existing tetap memakai profil bridge semula. Pantau polling PYL/RS485 ketika ESP32 monitoring dimatikan dan dihidupkan.

**Status proyek.** Firmware dan paket ini diverifikasi melalui build serta tes host. Komisioning meter, pengujian dashboard pada instalasi HA, dan rating string aktual masih menunggu uji fisik.
