# Shoto ↔ Samoto Bridge

Bridge ESP32 yang membaca BMS baterai Shoto dan menerjemahkan telemetrinya ke protokol Pylontech untuk inverter Samoto. Integrasi Home Assistant tersedia melalui MQTT.

## Pilih sketch bridge sebelum flashing

| Inverter | Buka di Arduino IDE | Topik MQTT |
|---|---|---|
| IHF6200 | [shoto_samoto_bridge_ihf6200.ino](firmware/shoto_samoto_bridge_ihf6200/shoto_samoto_bridge_ihf6200.ino) | `shoto_bridge/ihf6200` |
| ILS6300 | [shoto_samoto_bridge_ils6300.ino](firmware/shoto_samoto_bridge_ils6300/shoto_samoto_bridge_ils6300.ino) | `shoto_bridge/ils6300` |

Pilih sketch sesuai inverter dan port sesuai ESP32 yang akan di-flash. Kedua sketch memakai implementasi bridge yang sama dari folder `firmware/shoto_samoto_bridge` melalui symlink. Simpan struktur folder repositori dan gunakan satu bridge online per inverter. [Persiapan kredensial dan langkah flashing](docs/guides/GUIDE-HOME-ASSISTANT.md#bab-5-konfigurasi--flash-firmware-esp32-bridge-mode-home-assistant)

## Mulai dari sini

| Jika ingin… | Buka |
|---|---|
| Memilih antara rakitan DIY dan Waveshare | [Panduan utama](docs/guides/GUIDE.md) |
| Merakit ESP32 dengan modul XY-K485 | [Panduan DIY](docs/guides/GUIDE-A-DIY.md) · [PDF cetak](docs/guides/GUIDE-A-DIY-PRINT.pdf) |
| Merakit Waveshare ESP32-S3 | [Panduan Waveshare](docs/guides/GUIDE-B-WAVESHARE.md) |
| Menguji bridge dengan UNO R3 WiFi (ATmega328P + ESP8266) | [Panduan UNO R3 WiFi](docs/guides/GUIDE-UNO-R3-WIFI.md) |
| Menyiapkan MQTT dan dashboard | [Panduan Home Assistant](docs/guides/GUIDE-HOME-ASSISTANT.md) |
| Mengukur PLN, PV, beban, dan aliran daya baterai | [Panduan monitor energi PZEM](docs/guides/GUIDE-SAMOTO-ENERGY.md) · [Wiring aktual dua ESP32](docs/diagrams/samoto-energy-pzem.svg) · [Opsi PLN dua XY-K485](docs/diagrams/samoto-energy-pzem-004t-pln-dua-xy-k485.svg) · [Beban AC OUT satu XY-K485](docs/diagrams/samoto-energy-pzem-004t-xy-k485.svg) · [PZEM-017](docs/diagrams/samoto-energy-pzem-017.svg) |
| Mencari kode error, pinout, atau perintah serial | [Wiki offline](docs/WIKI-SHOTO-SAMOTO.html) · [Glosarium](docs/GLOSSARY.md) |
| Melihat temuan lapangan dan status verifikasi | [Konteks proyek](PROJECT_CONTEXT.md) · [Laporan troubleshooting 3-pack](docs/reports/ISSUE_REPORT_2026-11-24.md) |

> Untuk pemasangan, cek [diagram wiring](docs/diagrams/) dan [fakta hardware terverifikasi](PROJECT_CONTEXT.md#3-fakta-hardware--temuan-lapangan-terverifikasi-ground-truth). Panduan rakitan dan PDF masih memuat beberapa bagian lama.

Unduh atau clone repositori, lalu buka Wiki HTML di browser untuk memakai pencarian tanpa internet. Di Wiki, tekan `/` untuk fokus ke kolom pencarian.

## Monitor energi IHF6200 dan ILS6300

Mulai dari satu [ESP32 monitoring](firmware/samoto_energy_monitor/) per inverter dengan USB saja. MQTT Discovery mendaftarkan konektivitas sebelum pemasangan dashboard dan meter. Setelah dashboard lulus, pasang PZEM-017 untuk **PV** dan PZEM-004T V3.0 100 A untuk **PLN masuk**. GPIO32/33 dicadangkan untuk tahap beban. Home Assistant memakai telemetri bridge Shoto untuk SOC, tegangan dan arah daya baterai. [Urutan komisioning dan kriteria lulus](docs/guides/GUIDE-SAMOTO-ENERGY.md#komisioning-bertahap)

| Inverter | Sketch Arduino IDE | Paket Home Assistant | Dashboard |
|---|---|---|---|
| IHF6200 | [samoto_energy_monitor_ihf6200.ino](firmware/samoto_energy_monitor_ihf6200/samoto_energy_monitor_ihf6200.ino) | [Paket IHF6200](homeassistant/packages/samoto_energy_ihf6200.yaml) | [Energi IHF6200](homeassistant/dashboards/samoto_energy_ihf6200_dashboard.yaml) |
| ILS6300 | [samoto_energy_monitor_ils6300.ino](firmware/samoto_energy_monitor_ils6300/samoto_energy_monitor_ils6300.ino) | [Paket ILS6300](homeassistant/packages/samoto_energy_ils6300.yaml) | [Energi ILS6300](homeassistant/dashboards/samoto_energy_ils6300_dashboard.yaml) |

Pilih sketch monitor sesuai inverter dan isi `energy_local.h` di folder sketch tersebut. Pemilihan profil sudah dilakukan oleh sketch. [Pengaturan Arduino IDE dan PlatformIO](docs/guides/GUIDE-SAMOTO-ENERGY.md#c-build-dan-instal-firmware)

Untuk tahap 3, XY-K485 auto-direction dipetakan pada uji meja PZEM-017 dengan GPIO23 kosong. Gunakan jalur RS485 terisolasi yang sesuai untuk panel PV. Kanal PZEM-004T PLN memakai UART TTL di header meter. [Uji meja XY-K485](docs/diagrams/samoto-energy-pzem-017-xy-k485.svg) · [Panel PV](docs/diagrams/samoto-energy-pzem-017.svg) · [PLN dua XY-K485](docs/diagrams/samoto-energy-pzem-004t-pln-dua-xy-k485.svg)

Masing-masing dashboard memiliki tampilan **Langsung** dan **Energi** dengan total serta rekap harian, bulanan, dan tahunan untuk PLN, PV, dan beban. Ikuti [panduan pemasangan](docs/guides/GUIDE-SAMOTO-ENERGY.md) untuk provisioning, penambahan paket HA, dan komisioning.

**PV nonaktif pada kedua profil standar.** PZEM-017 berating 300 V DC, sedangkan input IHF6200 dapat menerima hingga 500 V DC menurut spesifikasi Samoto. Untuk kedua inverter, teknisi perlu memverifikasi Voc maksimum string pada suhu terendah dan margin terhadap rating meter sebelum pemasangan. Rating ILS6300 pada spesifikasi Samoto adalah 245 V DC. Wiring data sama pada kedua profil. Firmware lulus kompilasi untuk ESP32 Dev Module pada kedua profil. Validasi pemasangan meter dan Home Assistant berjalan dilakukan saat komisioning.

## Peta folder

| Folder | Isi |
|---|---|
| [`docs/`](docs/) | Wiki, glosarium, [panduan dan PDF](docs/guides/), [diagram PNG/SVG](docs/diagrams/), [laporan](docs/reports/), dan [rencana integrasi HA](docs/superpowers/plans/2026-11-25-home-assistant-integration.md) |
| [`firmware/`](firmware/) | [Bridge ESP32](firmware/shoto_samoto_bridge/), [monitor energi ESP32](firmware/samoto_energy_monitor/), dan konfigurasi pembaca ESPHome |
| [`homeassistant/`](homeassistant/) | Konfigurasi deployment, broker MQTT, [dashboard](homeassistant/dashboards/), [paket energi](homeassistant/packages/), otomasi, dan skrip |
| [`tools/`](tools/) | [CLI diagnostik serial](tools/serial_lab.py) |
| [`tests/`](tests/) | Pengujian host Python dan C++ |
| [`data/`](data/) | Capture serial dan log audit lapangan |
| [`reference/`](reference/) | Manual resmi dan arsip vendor |

Jalankan contoh perintah proyek dari root repositori kecuali panduan menyebut direktori lain. Untuk pengembangan, mulai dari [konteks proyek](PROJECT_CONTEXT.md) dan [aturan repositori](AGENTS.md).
