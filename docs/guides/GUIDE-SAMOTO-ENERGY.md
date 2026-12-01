# Panduan monitor energi Samoto IHF6200 dan ILS6300

Instalasi sekarang memakai dua ESP32 per inverter. ESP32 bridge menjalankan komunikasi Shoto dan Samoto. ESP32 monitor membaca PZEM-017 PV melalui RS485 dan PZEM-004T PLN melalui UART TTL. Home Assistant memakai data dari keduanya. Wiring pada kedua model sama. Mulai dari IHF6200 yang sedang diuji, lalu ulangi untuk ILS6300 dengan profilnya sendiri.

## Komisioning bertahap

Mulai dengan **ESP32 monitor dan kabel USB saja**. Biarkan seluruh pin kosong sampai tahap pemasangan meter. Selesaikan kriteria lulus tiap tahap sebelum mengaktifkan kanal berikutnya. GPIO32/33 dicadangkan untuk [meter beban pada AC OUT](#beban-inverter-dengan-satu-xy-k485).

| Tahap | Sambungan ESP32 | `ENERGY_ENABLE_GRID` | `ENERGY_ENABLE_PV` | `ENERGY_ENABLE_LOAD` |
|---|---|---:|---:|---:|
| 1. MQTT Discovery | USB saja | 0 | 0 | 0 |
| 2. Paket dan dashboard HA | USB saja | 0 | 0 | 0 |
| 3. PV | USB dan PZEM-017 melalui RS485 | 0 | 1 | 0 |
| 4. PLN | Pertahankan PV, tambah PZEM-004T PLN melalui TTL | 1 | 1 | 0 |

### Tahap 1 — Verifikasi ESP32 dan MQTT Discovery

1. Buka sketch [IHF6200](../../firmware/samoto_energy_monitor_ihf6200/samoto_energy_monitor_ihf6200.ino) atau [ILS6300](../../firmware/samoto_energy_monitor_ils6300/samoto_energy_monitor_ils6300.ino) di Arduino IDE sesuai board yang akan dipakai. Edit `energy_local.h` **di folder sketch itu**. Isi SSID Wi-Fi 2,4 GHz dan kredensial broker di LAN. Broker instalasi proyek memakai `192.168.10.250:1883`. Biarkan kedua macro `ENERGY_SITE_*` berupa komentar dan set ketiga sakelar meter ke 0. Jika sakelar GRID/LOAD belum ada pada file lokal versi lama, keduanya default ke 0.
2. Ikuti [pengaturan Arduino IDE](#c-build-dan-instal-firmware). Pasang ESP32 monitor via USB, cocokkan port, pilih **Verify** lalu **Upload**. Buka **Serial Monitor 115200** dan tekan **EN** sekali jika log startup terlewat.
3. Untuk IHF6200, pastikan muncul urutan log ini. ILS6300 menggunakan suffix `ils6300` pada identitas dan topik.

   ```text
   [ENERGY] Monitor samoto-energy-ihf6200 prefix=samoto_energy/ihf6200 ...
   [PZEM] grid disabled UART1 RX=16 TX=17 addr=0xF8
   [PZEM] load reserved RX=32 TX=33 addr=0xF8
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

1. Salin paket **untuk satu inverter yang sudah lulus** ke `/config/packages/` di HAOS. [Paket IHF6200](../../homeassistant/packages/samoto_energy_ihf6200.yaml) · [Paket ILS6300](../../homeassistant/packages/samoto_energy_ils6300.yaml)
2. Pastikan `homeassistant.packages` di `/config/configuration.yaml` memuat folder tersebut. Ikuti [cara memasang paket](#instalasi-paket-dan-dashboard), jalankan **Check configuration**, lalu restart HA jika konfigurasi valid.
3. Tambahkan dashboard **baru** bernama **Energi IHF6200** atau **Energi ILS6300**. Tempel YAML model yang sesuai di **Raw configuration editor**. [Dashboard IHF6200](../../homeassistant/dashboards/samoto_energy_ihf6200_dashboard.yaml) · [Dashboard ILS6300](../../homeassistant/dashboards/samoto_energy_ils6300_dashboard.yaml)
4. Buka tampilan **Langsung** dan **Energi**. Periksa kartu **Status pengukuran** dan entitas `sensor.samoto_energy_ihf6200_pv_status` atau varian ILS6300. Status tampil **PV belum diaktifkan**. Nilai meter fisik masih `unavailable` sampai meter merespons. Data baterai dapat tampil dari bridge Shoto bila bank valid. Abaikan kartu beban pada tahap ini.

**Lulus tahap 2** jika dashboard terbuka, entitas dari paket terdaftar, status PV tampil sesuai konfigurasi, dan entitas konektivitas kembali `on` setelah restart HA. Pendaftaran device dan sensor monitor berada pada perangkat MQTT dengan identitas yang sama.

### Tahap 3 — Pasang dan uji PZEM-017 untuk PV

1. **Tentukan kelayakan string sebelum memasang meter pada panel.** Teknisi perlu memverifikasi Voc maksimum pada suhu terendah, margin terhadap batas meter, rating isolasi, proteksi DC, dan shunt 100 A yang cocok. PZEM-017 berating hingga 300 V DC. IHF6200 menerima hingga 500 V DC dan vendor mencantumkan Vmp optimal 300–400 V DC. ILS6300 memiliki Voc maksimum 245 V DC menurut vendor. Jika Voc string belum diketahui atau berada di luar batas dengan margin yang ditetapkan teknisi, hentikan tahap PV pada string itu. [Peacefair PZEM-017](https://en.peacefair.cn/product/786.html) · [Samoto IHF6200](https://samoto.co.id/products/ihf-6200/) · [Samoto ILS6300](https://samoto.co.id/products/ils-6300/)
2. **Untuk uji meja dengan tipe modul yang sama seperti bridge**, gunakan satu XY-K485 tambahan pada ESP32 monitor. Panduan mengasumsikan tulisan `XY-K845` merujuk pada `XY-K485` yang sudah didokumentasikan. Cocokkan silkscreen unit sebelum menyambung. Gunakan sumber DC uji bertegangan rendah yang terisolasi dan dibatasi arus. Lepaskan rangkaian uji dari string PV, inverter, dan PLN. Ikuti [peta pin di bawah](#wiring-uji-meja-pzem-017-dengan-xy-k485) dan [diagram uji meja](../diagrams/samoto-energy-pzem-017-xy-k485.svg).
3. Set `ENERGY_ENABLE_PV 1` dan biarkan GRID/LOAD di 0. Isi `ENERGY_PV_DESIGN_VOC_V` dengan batas sumber DC uji yang sudah diverifikasi selama uji meja. Sebelum pindah ke string, isi ulang dengan Voc desain maksimum aktual yang disetujui teknisi, dibulatkan ke atas dalam volt. Upload ulang sketch model yang sama.
4. Cek log boot `pv UART2 RX=27 TX=26 DE=23`. Pada XY-K485 auto-direction, **GPIO23 dibiarkan kosong**. Angka di log menunjukkan pin firmware untuk transceiver manual. Periksa topik `samoto_energy/ihf6200/pv` atau `samoto_energy/ils6300/pv` dan cari `"ok":true`. Firmware memeriksa setelan shunt 100 A sebelum menerima data ukur. Bandingkan tegangan dengan sumber uji dan periksa A serta W bila ada arus uji.
5. **Untuk string PV di panel**, gunakan jalur RS485 dan catu sisi lapangan dengan isolasi yang dinilai sesuai oleh teknisi. Diagram panel memakai transceiver terisolasi dengan kontrol arah manual. Teknisi menentukan proteksi, verifikasi bebas tegangan pada bagian yang dikerjakan, dan penempatan shunt. Saat PV berproduksi, periksa kenaikan energi total dan kartu status **Aktif**. [Diagram panel PV](../diagrams/samoto-energy-pzem-017.svg) · [Manual PZEM-017](https://www.rcscomponents.kiev.ua/datasheets/pzem-017%20-datasheet.pdf)

**Lulus uji meja** jika meter membalas selama beberapa siklus dan tegangannya sesuai sumber uji. **Lulus tahap 3 pada instalasi** jika pembacaan PV dari string yang sudah lolos verifikasi sesuai acuan dan MQTT stabil. Jika `shunt_unreadable`, periksa catu, A/B, dan fungsi input/output TTL. Pada transceiver manual, cek juga DE dan /RE. Jika `shunt_mismatch`, verifikasi setelan meter serta shunt fisik. Jika `above_design_voc`, hentikan pengukuran pada string dan minta teknisi memeriksa desain serta hasil ukur. GPIO32/33 tetap kosong.

### Tahap 4 — Pasang dan uji PZEM-004T untuk PLN

1. Siapkan **PZEM-004T V3.0 100 A dengan CT yang sesuai** dan antarmuka UART 3,3 V ↔ 5 V yang menjaga isolasi. Versi dengan jalur RS485 di antara ESP32 dan meter memakai [dua XY-K485 dan isolator UART](#opsi-pln-dengan-dua-xy-k485). Teknisi memasang referensi L/N pada cabang **PLN masuk/AC IN**, proteksi yang sesuai, serta CT pada **satu penghantar fase** cabang yang sama. Kerjakan pemasangan di panel dalam kondisi bebas tegangan dengan prosedur kelistrikan yang berlaku. [Diagram PZEM-004T](../diagrams/samoto-energy-pzem-004t-pln-dua-xy-k485.svg) · [Manual PZEM-004T V3.0](https://arduino.ua/files/PZEM-004T-V3_0-Datasheet-User-Manual.pdf)
2. Pada sisi data, hubungkan `TX meter → GPIO16` (RX ESP32) dan `RX meter ← GPIO17` (TX ESP32) melalui antarmuka UART TTL yang sesuai. Header PZEM-004T V3.0 memakai `5V / RX / TX / GND` dengan catu eksternal 5 V di sisi meter. GPIO ESP32 tetap pada level 3,3 V. Terminal A/B pada XY-K485 membawa sinyal RS485 dan tidak kompatibel dengan header TTL PZEM-004T. Cocokkan label terminal karena orientasi header dapat berbeda. [Manual PZEM-004T V3.0](https://arduino.ua/files/PZEM-004T-V3_0-Datasheet-User-Manual.pdf)
3. Set `ENERGY_ENABLE_GRID 1`, pertahankan setelan PV yang telah lulus, dan biarkan LOAD di 0. Upload ulang. Pada boot, cek `grid enabled UART1 RX=16 TX=17`, lalu cari `"ok":true` di log kanal `grid` dan topik `samoto_energy/<site>/grid`.
4. Bandingkan V dan Hz dengan acuan pada titik yang sama. Dalam kondisi konsumsi yang wajar, cek arus, W, faktor daya dan kenaikan total kWh PLN. Cek juga pembaruan PV tetap masuk. Pada HA, pilih counter total kWh PLN dan PV sebagai sumber **Energy Dashboard** hanya setelah keduanya tervalidasi. Gunakan meter utama atau cabang yang sesuai batas pengukuran agar energi yang sama tidak dihitung dua kali. [Energy Dashboard Home Assistant](https://www.home-assistant.io/docs/energy/)

**Lulus tahap 4** jika PLN dan PV sama-sama melaporkan nilai valid dan dashboard memperbarui kedua kanal. Kriteria ini tidak mencakup commissioning beban AC. Pertahankan GPIO32/33 kosong sampai hardware beban dipilih.

Jika serial menunjukkan `grid enabled` dan `rx=0/25 detail=timeout`, monitor sudah melakukan polling tetapi belum menerima byte balasan. Status `invalid_read` di `samoto_energy/<site>/grid` berarti hasil polling sudah sampai ke broker. Pada antarmuka komunikasi tegangan rendah, periksa catu 5 V sisi TTL meter dan jalur dua arah `GPIO17 TX → RX PZEM` serta `TX PZEM → GPIO16 RX` melalui antarmuka yang dipasang. Jika menggunakan segmen RS485, verifikasi bahwa kedua ujung A/B menuju konverter, termasuk konverter kembali ke TTL di sisi PZEM-004T. Meter PLN memakai GPIO16/17. GPIO32/33 untuk kanal beban.

Pada pemasangan IHF6200 yang dilaporkan, PZEM-004T memakai UART TTL tanpa XY-K485. Sambungan `GPIO16 → RX meter` mempertemukan dua input dan `GPIO17 → TX meter` mempertemukan dua output. Teknisi dapat menukar arah kedua jalur saat rangkaian bebas tegangan, dengan tetap memakai antarmuka UART yang menyesuaikan level 3,3 V dan 5 V. Catu 5 V masuk ke header sisi meter. Jaga sinyal ke GPIO ESP32 pada level logika 3,3 V. Firmware sudah memakai pemetaan yang benar dan melakukan polling otomatis. Setelah menyalakan kembali rangkaian, cari `"ok":true` di kanal `grid`. [Manual PZEM-004T V3.0](https://arduino.ua/files/PZEM-004T-V3_0-Datasheet-User-Manual.pdf) · [Batas tegangan GPIO dari Espressif](https://docs.espressif.com/projects/esp-faq/en/latest/hardware-related/hardware-design.html#what-is-the-voltage-tolerance-of-gpios-of-esp-chips)

Jika desain UART memakai GND bersama, satu sumber DC 5 V stabil boleh mencatu USB ESP32 dan header komunikasi PZEM melalui dua cabang. Gunakan satu jalur catu masuk ke ESP32. Saat USB komputer memberi daya ke ESP32, pisahkan VBUS komputer dari keluaran 5 V adaptor eksternal. Pada desain dengan isolator UART, ikuti pemisahan catu dan GND kedua sisi. [Panduan catu ESP32-DevKitC sebagai rujukan](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32/esp32-devkitc/user_guide.html#power-supply-options)

## A. Titik ukur dan batas penggunaan

| Pengukuran | Data | Sumber |
|---|---|---|
| PLN masuk | V, A, W, Hz, faktor daya, total kWh dan periode | PZEM-004T V3.0 100 A + CT, pada cabang AC input inverter |
| Beban inverter | V, A, W, Hz, faktor daya, total kWh dan periode | PZEM-004T V3.0 100 A + CT kedua, pada keluaran AC yang dipilih |
| Panel surya | V DC, A DC, W, total kWh dan periode | PZEM-017 RS485 + shunt 100 A yang sesuai, satu input PV yang lolos verifikasi |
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
| PZEM-017 RS485 dengan shunt 100 A yang dipasangkan pabrikan | 1 jika PV memenuhi syarat | Maksimum 2 |
| XY-K485 auto-direction untuk uji PZEM-017 dengan sumber DC meja tegangan rendah | 1 modul uji | Dapat dipakai bergantian |
| Transceiver RS485 terisolasi dengan kontrol DE dan /RE, sisi logika 3,3 V, serta catu sisi lapangan untuk panel PV | 1 set jika PV aktif | Maksimum 2 set |
| Opsi beban AC OUT dengan RS485 khusus | 1 PZEM-004T V3.0 100 A + CT, 1 XY-K485, 1 Waveshare TTL TO RS485 (C), 1 catu 5 V sisi meter | 2 rangkaian terpisah |
| Enclosure, proteksi, terminal, isolasi dan catu antarmuka sesuai manual | Sesuai panel | Sesuai panel |

Gunakan PZEM-004T pada tahap PLN setelah tahap PV lulus. Kanal beban tetap nonaktif dan tampil `unavailable` di HA. GPIO32/33 disediakan untuk tahap mendatang.

### Lembar wiring

Gambar memakai **ESP32 monitor tambahan** dengan sketch `samoto_energy_monitor`. Terapkan pemetaan yang sama pada kedua model inverter.

| Lembar | Yang diperlihatkan |
|---|---|
| [Wiring aktual dua ESP32 per inverter](../diagrams/samoto-energy-pzem.svg) | Topologi IHF6200 yang dilaporkan, tiga XY-K485, TTL PLN langsung, pin tiap board, catu monitor, titik ukur acuan dan MQTT. Pin menjadi acuan untuk ILS6300. |
| [Opsi migrasi ke satu ESP32 WROOM-32 dan SC16IS752](../diagrams/samoto-four-uart-sc16is752.svg) | Rancangan alternatif jika kedua fungsi dipindahkan ke satu board. Memerlukan firmware gabungan dan uji fisik. |
| [Wiring PZEM-004T V3.0 100 A dengan dua XY-K485](../diagrams/samoto-energy-pzem-004t-pln-dua-xy-k485.svg) | ESP32 → dua konverter dengan bus A/B → isolator UART TTL → meter. Catu 5 V berada pada sisi meter. CT dan L/N berada di panel bawah. |
| [Wiring beban AC OUT dengan satu XY-K485](../diagrams/samoto-energy-pzem-004t-xy-k485.svg) | Satu meter per inverter, bus A/B khusus, konverter RS485–TTL terisolasi di sisi meter, serta CT pada fase keluaran yang dipilih |
| [Uji meja PZEM-017 dengan XY-K485](../diagrams/samoto-energy-pzem-017-xy-k485.svg) | TTL sisi ESP32, port A/B, catu komunikasi 5 V dan GPIO23 kosong |
| [Wiring panel PZEM-017 dan shunt 100 A](../diagrams/samoto-energy-pzem-017.svg) | Shunt di jalur negatif PV, terminal sense, RS485 terisolasi, pin ESP32 dan catu terpisah |

![Wiring aktual dua ESP32, tiga XY-K485, PZEM-017 PV dan PZEM-004T PLN](../diagrams/samoto-energy-pzem.svg)

Lembar aktual mengikuti sambungan yang dilaporkan. ESP32 bridge memakai GPIO26 TX/GPIO27 RX untuk inverter dan GPIO17 TX/GPIO16 RX untuk Shoto. ESP32 monitor memakai pasangan yang sama untuk PV dan PLN pada board terpisah. Header PLN mendapat catu dari sumber 5 V yang juga memberi daya ke USB-C monitor. Diagram mencatat hubungan ground dan TX/RX yang dilaporkan. Level sinyal PLN dan sumber catu port RS485 PV belum diperiksa. Lembar AC IN dan PV tertaut pada bagian titik ukur di SVG. AC OUT dan GPIO32/33 dicadangkan untuk pengembangan beban.

### Pin komunikasi dan catu

| Titik | Port ESP32 | Pin data | Antarmuka |
|---|---|---|---|
| PZEM-004T PLN | UART1, 9600 8N1 | RX GPIO16, TX GPIO17 | TTL per port, TX berpasangan dengan RX melalui penyesuai level |
| PZEM-017 melalui XY-K485, uji meja | UART2, 9600 8N2 | RX GPIO27, TX GPIO26. GPIO23 kosong. | RS485 half-duplex dengan arah otomatis |
| PZEM-017 melalui transceiver manual terisolasi, panel | UART2, 9600 8N2 | RX GPIO27, TX GPIO26, DE + /RE GPIO23 | RS485 half-duplex dengan kontrol arah aktif HIGH |
| PZEM-004T beban, cadangan | UART0, 9600 8N1 saat polling | RX GPIO32, TX GPIO33 | Bus khusus lewat XY-K485 dan konverter terisolasi. Biarkan kosong sampai kanal beban dikomisioning. |
| Serial Monitor | UART0, 115200 8N1 | GPIO3/GPIO1 melalui USB bawaan board | Boot, koneksi, dan diagnostik |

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
4. Saat hardware dan pemasangan sudah diverifikasi, `ENERGY_ENABLE_LOAD 1` mengaktifkan kanal `load`. Firmware memakai UART0 di 9600 8N1 saat polling, lalu mengembalikannya ke Serial Monitor 115200. Cek log `load enabled RX=32 TX=33` dan data valid di `samoto_energy/<site>/load`. Rangkaian ini belum diuji secara fisik.

### Panel PV PZEM-017

Pada sisi DC PZEM-017, diagram vendor menempatkan shunt seri di jalur negatif. Kedua lug besar membawa arus PV. Terminal tegangan `U+` membaca PV positif dan `U−` membaca sisi sumber pada jalur negatif. Kedua kabel sense arus menuju sekrup sense di ujung shunt yang sesuai. Nama terminal pada diagram menunjukkan fungsinya. Cocokkan urutan terminal dengan skema pada selubung unit dan pastikan teknisi menyetujui penempatan shunt pada topologi inverter.

Pada PZEM-017, hubungkan A/B ke pasangan bus transceiver sesuai label kedua modul. Port RS485 pasif dan memerlukan catu 5 V eksternal. Pilih sumber berkapasitas lebih dari 100 mA. Pada instalasi terisolasi, gunakan catu dan referensi GND sisi lapangan serta pertahankan pemisahannya dari GND host. Untuk tegangan ukur di bawah 7 V, vendor meminta catu kerja 5 V independen melalui micro-USB meter. Catu itu terpisah fungsinya dari catu port RS485. Gunakan adaptor yang sesuai untuk catu kerja meter, dengan USB komputer hanya untuk ESP32. [Katalog Peacefair, PZEM-017](https://www.paulobrites.com.br/wp-content/uploads/2021/05/Peacefair-catalogo.pdf#page=16)

Pada transceiver RS485 manual, hubungkan DI ke TX, RO ke RX, serta DE dan /RE ke GPIO23. Gunakan transceiver dengan kondisi menerima saat ESP32 reset. Pisahkan bus meter dari RS485 BMS dan Pylontech. PV memakai UART2 di GPIO27/26. Dalam tahap USB, PV dan PLN, UART0 terus menangani Serial Monitor 115200. GPIO23 kembali LOW setelah pengiriman permintaan.

### Wiring uji meja PZEM-017 dengan XY-K485

Gunakan varian XY-K485 auto-direction dengan logika 3,3 V yang sudah diverifikasi, seperti unit yang didokumentasikan untuk bridge. XY-K485 ini non-isolated. Untuk string PV aktual, teknisi menentukan isolasi dan proteksi seluruh jalur ukur dan komunikasi. [Referensi modul bridge](GUIDE-A-DIY.md#a011-peringatan-keras-khusus-xy-k485-jangan-dilanggar) · [Diagram fisik uji meja](../diagrams/samoto-energy-pzem-017-xy-k485.svg)

| Dari | Ke | Fungsi |
|---|---|---|
| ESP32 `TX GPIO26` | Input TTL XY-K485 (`TXD` pada diagram bridge) | Kirim permintaan Modbus |
| Output TTL XY-K485 (`RXD` pada diagram bridge) | ESP32 `RX GPIO27` | Baca respons Modbus |
| ESP32 `3V3` dan `GND` | `VCC` dan `GND` XY-K485 | Catu dan referensi untuk varian 3,3 V |
| XY-K485 `A+` dan `B−` | `A` dan `B` port RS485 PZEM-017 | Pasangan diferensial |
| Catu meja 5 V eksternal | `5V` dan `GND` port RS485 PZEM-017 | Catu komunikasi meter |
| `GPIO23` dan terminal `E` XY-K485 | Kosong pada uji meja | Arah ditangani modul. E adalah terminal opsional untuk shield/earth sesuai varian. |

Ikuti fungsi input dan output TTL pada papan yang dipakai. Sebagian varian menamai `TXD/RXD` dari sudut pandang MCU. Verifikasi pemetaan dan level keluaran sebelum menyambung ke GPIO. Gunakan referensi port RS485 sesuai manual modul. Terminal `E` dibiarkan kosong pada uji meja dan jalur catu 5 V kembali ke terminal `GND` port meter. Diagram ini berfokus pada data dan catu komunikasi. Terminal ukur DC serta sense shunt mengikuti manual PZEM-017.

### Satu ESP32 WROOM-32 dengan SC16IS752

Bagian ini hanya berlaku jika operator memilih menggabungkan bridge dan monitor ke satu ESP32. Instalasi dua ESP32 memakai dua UART hardware per board. SC16IS752, ISO3082DW, dan ISO7721D adalah komponen pilihan untuk rancangan migrasi ini. Untuk instalasi sekarang, ikuti pemetaan UART bridge dan monitor masing-masing. Pada WROOM-32 klasik, pasangan GPIO26/27 melayani inverter di ESP32 bridge dan melayani PV di ESP32 monitor. Pasangan GPIO17/16 melayani Shoto di ESP32 bridge dan melayani PLN di ESP32 monitor.

Diagram ini mempertahankan pin **ESP32 DevKit WROOM-32 klasik** untuk kedua XY-K485. GPIO26 dan GPIO27 membentuk satu UART inverter. Pada ESP32-S3 DevKitC, GPIO26 dan GPIO27 umumnya dipakai untuk flash atau PSRAM, sehingga jalur ini perlu dipetakan ulang untuk varian S3. [Diagram lengkap empat jalur](../diagrams/samoto-four-uart-sc16is752.svg) · [GPIO ESP32-S3 dari Espressif](https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/api-reference/peripherals/gpio.html)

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
4. **Catu dan pengujian.** `GND-L`, `GND-PV`, dan `GND-PLN` adalah tiga domain. Gunakan catu meter terisolasi dengan keluaran yang independen. Catu 5 V pada USB hanya untuk ESP32. Verifikasi kapasitas regulator 3,3 V untuk semua modul sisi logika. Teknisi memeriksa instalasi, isolasi, proteksi dan rating sebelum memasang rangkaian di panel. Untuk pengukuran, ikuti [titik ukur PV dan shunt](../diagrams/samoto-energy-pzem-017.svg) dan [AC IN PLN dan CT](../diagrams/samoto-energy-pzem-004t-pln-dua-xy-k485.svg). Kedua lembar titik ukur memakai antarmuka komunikasi masing-masing. Untuk rancangan gabungan ini, ikuti lembar SC16IS752 pada sisi data.

Mulai dengan uji I²C dan baca kedua meter di meja. Gunakan firmware gabungan yang memprioritaskan respons inverter, menjaga fungsi bridge tetap read-only ke Shoto, dan mempertahankan fail-closed saat data BMS kedaluwarsa. Uji timeout meter dan reconnect MQTT sambil memantau latensi bridge. Firmware monitor yang ada memakai UART ESP32 langsung. Rancangan SC16IS752 ini belum diterapkan dan belum diuji fisik.

## C. Build dan instal firmware

1. Untuk **Arduino IDE**, pilih sketch sesuai inverter dari tabel di bawah. Di folder sketch yang dipilih, siapkan **`energy_local.h`** dari `energy_local.example.h`, atau salin pengaturan Wi‑Fi dan MQTT dari [folder monitor umum](../../firmware/samoto_energy_monitor/). Gunakan file lokal tiap sketch untuk setelan meter dan PV masing-masing inverter. Git mengabaikan semua file `energy_local.h` tersebut. Pertahankan struktur repositori karena sketch memakai symlink ke kode bersama.
2. Biarkan kedua baris `ENERGY_SITE_*` dalam `energy_local.h` berupa komentar. Sketch bernama menentukan profil. Instal **PubSubClient**, pilih **ESP32 Dev Module**, **DIO**, **40 MHz**, upload **115200**, dan pilih port USB ESP32 monitor.
3. Untuk **PlatformIO**, gunakan [folder monitor umum](../../firmware/samoto_energy_monitor/) dan siapkan `energy_local.h` di folder tersebut. Biarkan kedua baris `ENERGY_SITE_*` berupa komentar. Environment memilih profil. Gunakan satu environment per board.

   ```bash
   pio run -d firmware/samoto_energy_monitor -e energy_ihf6200 -t upload
   pio run -d firmware/samoto_energy_monitor -e energy_ils6300 -t upload
   ```

4. Setelan default `0xF8` adalah alamat umum Peacefair untuk **satu meter pada satu jalur**. Jika meter unit tertentu memerlukan alamat unicast, isi `ENERGY_GRID_ADDR` atau `ENERGY_PV_ADDR` sesuai alamat aktual. Firmware membaca register meter tanpa mengatur alamat atau shunt.
5. Dengan PV aktif, build menolak Voc kosong, 300 V atau lebih, serta nilai di atas batas input model. Validasi firmware berlaku pada konfigurasi dan telemetri. Proteksi elektrik berada pada desain instalasi. Meter perlu melaporkan setelan shunt **100 A** pada register holding `0x0003`.
6. Saat malam hari, pembacaan PV 0 W tampil bila meter masih mengirim pengukuran valid. Ketika meter kehilangan catu dan berhenti melapor, kanal menjadi `unavailable`.

| Profil | Sketch Arduino IDE | MQTT client ID | Prefix meter | Sumber baterai |
|---|---|---|---|---|
| IHF6200 | [samoto_energy_monitor_ihf6200.ino](../../firmware/samoto_energy_monitor_ihf6200/samoto_energy_monitor_ihf6200.ino) | `samoto-energy-ihf6200` | `samoto_energy/ihf6200` | `shoto_bridge/ihf6200/bank` |
| ILS6300 | [samoto_energy_monitor_ils6300.ino](../../firmware/samoto_energy_monitor_ils6300/samoto_energy_monitor_ils6300.ino) | `samoto-energy-ils6300` | `samoto_energy/ils6300` | `shoto_bridge/ils6300/bank` |

**Jika kompilasi berhenti pada `ENERGY_SITE`**, sketch umum `samoto_energy_monitor.ino` memerlukan satu macro profil aktif di `energy_local.h` saat dibuka langsung di Arduino IDE. Pesan lama `Select exactly one ENERGY_SITE profile` muncul ketika kedua macro berupa komentar atau keduanya aktif. Pindah ke sketch bernama dan biarkan kedua macro di file lokal tetap dikomentari.

Firmware membaca input register meter dengan `04H` dan memeriksa setelan shunt PZEM-017 dengan `03H`. Pemeriksaan alamat, panjang data, CRC, dan rentang dilakukan sebelum publish. Topik MQTT memakai `<prefix>/status`, `<prefix>/grid`, `<prefix>/load`, dan `<prefix>/pv`. Telemetri dikirim setiap sekitar 5 detik tanpa retensi. Status perangkat memakai LWT retained. Ketika pembacaan gagal, meter dikirim dengan `ok=false` dan alasan. HA menandai meter unavailable dan memakai expiry 20 detik bila pesan berhenti. Untuk data baterai, HA memakai `valid`, `has_telem`, LWT bridge dan expiry 15 detik. Daya (+) berarti charge, daya (−) berarti discharge. Kode monitor hanya mengirim telemetri MQTT.

### Verifikasi broker setelah upload

Buka **Serial Monitor 115200** pada ESP32 monitor. Saat boot, `[ENERGY]` menampilkan Client ID, prefix MQTT dan kode reset. `[PZEM]` menampilkan pin UART, alamat meter serta status PV. `[CONFIG]` menunjukkan setelan SSID atau host yang kosong. Log mencetak IP, port broker dan Client ID tanpa menyertakan kata sandi.

```text
[WiFi] Connected IP=192.0.2.20 RSSI=-58 dBm
[MQTT] Connected to 192.168.10.250:1883 client=samoto-energy-ihf6200
[MQTT] Published samoto_energy/ihf6200/status=online (retained)
[MQTT] Discovery published topic=homeassistant/binary_sensor/samoto_energy_ihf6200/connectivity/config (retained)
[PZEM] grid addr=0xF8 func=0x04 rx=0/25 reason=invalid_read detail=timeout
```

- `[WiFi]` mencatat status saat menunggu, lalu IP dan RSSI saat tersambung.
- `[MQTT]` mencatat percobaan koneksi, putus, koneksi ulang dan kegagalan publish. Contoh `rc=-2` menandakan koneksi TCP gagal, `rc=-4` timeout MQTT, dan `rc=4` atau `5` penolakan autentikasi atau izin. Firmware melanjutkan percobaan koneksi dengan interval minimum 5 detik sejak percobaan sebelumnya.
- `[PZEM]` mencetak nilai kanal aktif yang valid saat polling MQTT berjalan. Contoh terakhir menunjukkan kanal PLN sudah diaktifkan dan meter belum membalas. `short_frame` berarti jawaban terpotong. `address`, `function`, `byte_count`, `crc` dan `out_of_range` membantu menelusuri isi jawaban. Potongan respons yang diterima dicetak dalam heksadesimal pada kegagalan.
- `[HEALTH]` mencetak uptime, sisa heap, RSSI, dan jumlah koneksi MQTT berhasil setiap sekitar satu menit selama jaringan dan broker terhubung.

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
| IHF6200 | [samoto_energy_ihf6200.yaml](../../homeassistant/packages/samoto_energy_ihf6200.yaml) | [samoto_energy_ihf6200_dashboard.yaml](../../homeassistant/dashboards/samoto_energy_ihf6200_dashboard.yaml) |
| ILS6300 | [samoto_energy_ils6300.yaml](../../homeassistant/packages/samoto_energy_ils6300.yaml) | [samoto_energy_ils6300_dashboard.yaml](../../homeassistant/dashboards/samoto_energy_ils6300_dashboard.yaml) |

### Tampilan dashboard

PNG berikut dirender dari YAML di atas menggunakan kartu dan tab bawaan Home Assistant, pada lebar desktop 1440 piksel dengan tema terang. Angka dan histori menggunakan data simulasi.

| Dashboard | Langsung | Energi |
|---|---|---|
| IHF6200 | [Buka PNG Langsung](../screenshots/samoto-energy-ihf6200-langsung.png) | [Buka PNG Energi](../screenshots/samoto-energy-ihf6200-energi.png) |
| ILS6300 | [Buka PNG Langsung](../screenshots/samoto-energy-ils6300-langsung.png) | [Buka PNG Energi](../screenshots/samoto-energy-ils6300-energi.png) |

### Instalasi paket dan dashboard

1. Salin paket inverter yang sedang dikerjakan ke **`/config/packages/`** pada HA yang sudah memiliki integrasi MQTT. Di konfigurasi instalasi HA Anda, aktifkan package include bila belum ada. Jika sudah ada blok `homeassistant:`, gabungkan kunci `packages` ke blok itu.

   ```yaml
   homeassistant:
     packages: !include_dir_named packages
   ```

2. Jalankan **Developer Tools → YAML → Check configuration**. Setelah hasil valid, restart Home Assistant. Paket memakai `default_entity_id` untuk nama dashboard, jadi pastikan versi HA mendukung kunci tersebut. Periksa sensor dengan prefix `samoto_energy_ihf6200_` dan `samoto_energy_ils6300_` di Developer Tools → States.
3. Di **Settings → Dashboards**, buat dashboard manual baru untuk inverter yang sedang diuji. Buka **Edit → Raw configuration editor**, tempel YAML dashboard yang sesuai, lalu simpan. View **Langsung** berisi meter dan grafik daya 24 jam. View **Energi** berisi kWh total, harian, bulanan dan tahunan.
4. Opsional untuk Energy Dashboard bawaan. Tambahkan `sensor.samoto_energy_<site>_grid_energy` sebagai impor PLN dan `sensor.samoto_energy_<site>_pv_energy` sebagai produksi surya setelah masing-masing sumber tervalidasi. Gunakan sensor `*_energy` dari counter kumulatif. Entity periode dari Utility Meter dipakai di dashboard per inverter. Gunakan satu sumber untuk satu batas pengukuran dan pertahankan Recorder untuk sensor energi.

[Home Assistant Packages](https://www.home-assistant.io/docs/configuration/packages/) · [MQTT Sensor](https://www.home-assistant.io/integrations/sensor.mqtt/) · [Utility Meter](https://www.home-assistant.io/integrations/utility_meter/) · [Home Assistant Energy](https://www.home-assistant.io/docs/energy/)

## E. Checklist verifikasi

- [ ] MQTT memperlihatkan dua prefix dan Client ID terpisah. Dashboards membuka unit masing-masing dan data BMS sesuai bank yang terpasang.
- [ ] Cocokkan V, A, W, faktor daya dan Hz meter PLN dengan alat acuan atau LCD pada saat konsumsi stabil. Kanal beban tetap ditunda.
- [ ] Bandingkan PV V/A/W pada siang hari dan kWh meter dengan sumber acuan untuk PV yang telah divalidasi. Jika PV ditolak atau belum diaktifkan, periksa **Status pengukuran**.
- [ ] Cocokkan arah daya baterai. Charge menghasilkan W positif dan discharge menghasilkan W negatif pada histori. Dashboard menampilkan besaran charge dan discharge secara terpisah.
- [ ] Putuskan komunikasi satu meter pada uji commissioning dan periksa hanya kanal tersebut menjadi unavailable. Uji pemulihan. Daya dan energi telemetri yang gagal terbaca tidak diisi dengan nol.
- [ ] Cek Utility Meter pada pergantian periode sesuai zona waktu HA. Nilai dimulai saat paket dipasang dan periode pertama bisa parsial. `periodically_resetting: false` memungkinkan HA memakai selisih terhadap pembacaan valid terakhir setelah offline. Bila meter mati selama pergantian periode, data agregat saat tersambung kembali tidak bisa direkonstruksi per timestamp.
- [ ] Pantau **Total meter** ketika mendekati batas datasheet sekitar 10.000 kWh. Kolom ini mengikuti counter fisik. Perilaku meter di ujung rentang perlu diperiksa pada unit. Catat angka terakhir sebelum perawatan atau penggantian meter untuk audit statistik.
- [ ] Periksa firmware existing tetap memakai profil bridge semula. Pantau polling PYL/RS485 ketika ESP32 monitoring dimatikan dan dihidupkan.

**Status proyek.** Firmware dan paket ini diverifikasi melalui build serta tes host. Komisioning meter, pengujian dashboard pada instalasi HA, dan rating string aktual masih menunggu uji fisik.
