# Kartu INHIBIT IHF6200 menunjukkan NONE dan 0/4 pack

**28 November 2026, WIB.** Ekspor Activity HA menunjukkan dua sumber telemetri bergantian mengisi identitas IHF6200. Sumber yang melaporkan IP `192.168.31.137` berkaitan dengan bank invalid. Bridge IHF yang sehat melaporkan `192.168.31.141`. Pemetaan `.137` ke board fisik dan Client ID MQTT aktual masih terbuka.

## Gejala dan sumber data

- Kartu Peringatan INHIBIT / FAIL-CLOSED pada dashboard HA menampilkan alasan `NONE`, 0/4 pack, delta sel 0 mV, `prot=0` dan `fault=0`. Pengguna mengonfirmasi kartu masih tampil setelah dashboard dimuat ulang dan `binary_sensor.shoto_ihf6200_bank_valid` terbaca `off` di Developer Tools.
- Angka sekitar 79% SOC dan 49 V saat foto berasal dari Siseli. Bandingkan Siseli dan HA pada waktu yang sama karena keduanya membawa jalur data yang berbeda. Waktu tepat foto serta histori broker saat foto belum tersedia.
- Pengguna kemudian melaporkan kondisi HA sudah pulih dengan sendirinya. Keluaran listener MQTT internal HA saat state masih `off` belum tercatat.

## Bukti live dari IHF6200

Broker menerima sembilan pesan `bank` terbaru pada 21:10:53–21:11:17 WIB dan delapan pesan `diag`. Watch berlangsung tanpa publish perintah atau aksi perubahan pada bridge.

| Data | Hasil |
|---|---|
| `shoto_bridge/ihf6200/status` | `online` retained. Pesan bank dan diagnostik terpisah masuk secara live. |
| `bank` | `valid=true`, `has_telem=true`, 3 pack, 49,71–49,73 V, SOC bank 77,0%, `prot=0`, `fault=0`, `inh=NONE`. |
| Pack 1–3 | Alamat 1, 2, 3, ketiganya online, `miss=0` pada sampel terakhir. SOC per pack 78,5%, 73,1%, dan 79,3%. Slot 4 kosong. |
| `diag` | `TBD_BINARY`, `PYL_FULL`. Respons inverter `inv_tx` naik 395338 → 395422. `inh_cnt=0`, `bat_err=27` tetap selama sampel. |
| Respons Pylontech `63H` | Payload `D160 B3B0 0384 04B0 C0`. CVL 53,6 V, DVL 46,0 V, CCL 90 A, DCL 120 A dan bit izin charge/discharge aktif. |
| Konfigurasi discovery retained untuk `bank_valid` | Mengacu ke `shoto_bridge/ihf6200/bank` dengan template `valid → ON/OFF`. ID yang diiklankan sesuai IHF6200. |
| Uji ulang 21:14:08–21:14:20 WIB | Lima pesan bank berturut-turut masih valid, 3 pack, 49,74 V, SOC 76,8%. Konfigurasi retained untuk `bank_valid`, `bank_pack_count` dan `bank_inhibit_reason` semuanya memakai topik bank IHF6200. |

Entitas HA yang sempat terbaca `off` berbeda dari payload bridge yang menunjukkan valid saat observasi. Kartu sesuai kondisi pada entitas HA. Setelah dua pengamatan broker, pengguna melaporkan HA kembali normal. Waktu foto dan saat HA menyelaraskan state kembali masih terbuka.

## Rekonstruksi dari Activity dan History HA

Ekspor `activity.csv` berisi 52.004 baris untuk 49 entitas IHF6200, dengan timestamp UTC yang dikonversi ke WIB (UTC+7). Kolom yang terisi hanya `time`, `entity_id` dan `state`. Hitungan di bawah adalah perubahan state yang dicatat HA.

| Jam WIB | Observasi |
|---|---|
| Sebelum 20:49 | Grafik `Bank Online Packs` stabil di 3. Sepanjang bagian CSV sebelum episode, `.141` adalah satu-satunya IP yang tercatat. |
| 20:49:33.267 | `Bank Valid` menjadi `unavailable`. |
| 20:49:53.188–20:49:53.205 | `Bank Valid` dan izin charge/discharge berubah ke `off`. Diagnostik yang tercatat bersamaan menampilkan `.137` dan `IDLE_OTHER` untuk pertama kali dalam file. |
| 20:49:54.611–20:49:54.617 | `Bank Valid` dan kedua izin kembali `on`. Diagnostik kembali menunjukkan `.141` dan `PYL_FULL`. |
| Sampai 21:10:44 | HA mencatat 394 pergantian antara `.137` dan `.141` setelah baris `unavailable` dikeluarkan dari hitungan IP. Grafik `Bank Online Packs` berganti antara 3 dan 0. |
| 21:10:34.230–21:10:44.362 | Catatan terakhir `.137` diikuti `.141` dan bank `on` pada akhir ekspor. Grafik menunjukkan `Bank Valid` stabil kembali sekitar 21:11. Broker menerima data bank 3 pack valid mulai 21:10:53 WIB. |

Pada 20:49:33–21:10:44, HA mencatat `Bank Valid` 492 kali `unavailable`, 465 kali `off`, dan 431 kali `on`. Kedua entitas izin mempunyai jumlah yang sama. `off` berasal dari template payload bank, sedangkan `unavailable` menunjukkan availability entitas. Angka 492 menghitung state HA. Jumlah reconnect per klien memerlukan log broker. [Template bank](../../../ihf6200/firmware/shoto_samoto_bridge_ihf6200/ha_mqtt_codec.hpp#L779) · [MQTT binary sensor](https://www.home-assistant.io/integrations/binary_sensor.mqtt/)

`sys_ip` dan `diag_inv_mode` membaca payload `diag` yang sama. Firmware mengisi `ip` dari `WiFi.localIP()`. Setelah baris `unavailable` dikeluarkan, urutan dua entitas ini berpasangan tepat sebanyak 463 kali untuk `.137 / IDLE_OTHER` dan 423 kali untuk `.141 / PYL_FULL`. Jarak median pencatatan antarpasangan 6 ms. Pada interval antarstatus IP `unavailable` dengan tepat satu state tersedia per entitas, ada 61 pasangan `.137` dengan bank dan kedua izin `off`, serta 27 pasangan `.141` dengan ketiganya `on`. Kategori `inv_mode` berasal dari penghitung respons protokol bridge. [Penerbit diag](../../../ihf6200/firmware/shoto_samoto_bridge_ihf6200/bridge_source.hpp#L1747) · [Codec diag](../../../ihf6200/firmware/shoto_samoto_bridge_ihf6200/ha_mqtt_codec.hpp#L540)

### Konflik sumber dan batas kesimpulan

- Home Assistant menerima diagnostik dengan dua IP dan status bank yang saling menimpa pada identitas MQTT IHF6200. Dalam jalur polling normal, satu pack menjadi offline setelah dua poll gagal. Total `bat_err=27` pada bridge `.141` segera setelah gangguan hanya cukup untuk empat kejadian kehilangan tiga pack lewat jalur itu. `reset_diag` juga mengosongkan `inv_tx`, yang sudah mencapai 395338 dan terlalu besar untuk dibangun ulang dalam 21 menit melalui UART 9600 baud. [Batas offline](../../../ihf6200/firmware/shoto_samoto_bridge_ihf6200/config.h#L38) · [Reset diagnostik](../../../ihf6200/firmware/shoto_samoto_bridge_ihf6200/bridge_source.hpp#L1277)
- Firmware membentuk Client ID dari identitas profil. Dua board dengan profil IHF6200 standar memakai `shoto_ihf6200_esp32`. Mosquitto memutus sesi lama jika klien dengan ID sama masuk. Pergantian itu menjelaskan pola availability dan sesuai dengan konflik yang tertangkap langsung pada 27 November. CSV episode 28 November hanya mengandung state HA. Log Mosquitto dari waktu kejadian masih diperlukan untuk mengonfirmasi pengambilalihan sesi, karena dua Client ID berbeda juga bisa menulis ke topik yang sama. [Riwayat proyek](../../../PROJECT_CONTEXT.md) · [Client ID di firmware](../../../ihf6200/firmware/shoto_samoto_bridge_ihf6200/bridge_source.hpp#L1416) · [Penanganan koneksi Mosquitto](https://github.com/eclipse-mosquitto/mosquitto/blob/master/src/handle_connect.c#L88-L98)
- CSV hanya mencakup entitas IHF6200. Grafik History menyediakan angka 3 dan 0 pack. Keadaan keluaran inverter dan kaitan dengan freeze VirtualBox masih memerlukan log tersendiri. Cuplikan broker mulai 21:10:53 WIB menunjukkan `63H` mengizinkan kedua arah pada saat pengecekan.
- Uji ulang 21:30:45–21:31:07 WIB menerima 7 paket IHF6200 dari `.141` dengan 3 pack valid dan 8 paket ILS6300 dari `.159` dengan 2 pack valid pada topik masing-masing. IHF mencatat `bat_err=27` dan `mqtt_reconn=353`. ILS6300 mencatat `mqtt_reconn=0` dan uptime sekitar 1 jam 32 menit. Status saat itu menunjukkan kedua profil yang aktif sudah terpisah.

Untuk menelusuri board kedua, cocokkan `192.168.31.137` pada DHCP lease atau log MikroTik dengan MAC board pada jam kejadian. Di **Settings → Apps/Add-ons → Mosquitto Broker → Log** untuk 20:49–21:11 WIB, cari `shoto_ihf6200_esp32`, `already connected`, atau `session taken over`. Jika board teridentifikasi, pilih profil sesuai inverter yang terhubung atau hentikan publikasi board cadangan. Pemulihan sementara terlihat setelah `.137` berhenti muncul di Activity. Alasan berhentinya belum tercatat.

Operator kemudian mengingat bahwa sebuah ESP32 cadangan sempat di-flash dan terhubung ke MQTT untuk disiapkan sebagai pengganti ILS6300. Board itu belum terpasang, sementara bridge IHF6200 dan ILS6300 lama aktif. Jika upload memakai konfigurasi bawaan, spare memilih IHF6200 dan berebut sesi dengan bridge IHF6200. Ini cocok dengan jejak `.137` pada identitas IHF6200. Kecocokan MAC atau log broker diperlukan untuk mengaitkan alamat itu dengan spare secara pasti. [Prosedur penggantian ILS6300](../../../docs/guides/GUIDE-HOME-ASSISTANT.md#5-ganti-esp32-pada-ils6300)

## Mengapa NONE dapat muncul bersama 0/4

- Kartu YAML muncul saat `binary_sensor.shoto_ihf6200_bank_valid` berstatus `off`. Judul tersebut tidak memeriksa langsung byte izin pada frame `63H`. [Dashboard IHF6200](../../homeassistant/dashboards/shoto_ihf6200_dashboard.yaml)
- Field `inh` MQTT mengirim **alasan terakhir yang dicatat**. Counter dan field terakhir diperbarui untuk kondisi invalid tertentu ketika `active_count > 0`. Untuk nol pack, klasifikasi internal `NO_PACKS` bisa muncul dengan catatan terakhir tetap `NONE`. Nilai delta sel dan flag dapat nol karena snapshot bank kosong. [Task agregasi bridge](../../../ihf6200/firmware/shoto_samoto_bridge_ihf6200/bridge_source.hpp#L1076) · [Codec bank dan diagnostik](../../../ihf6200/firmware/shoto_samoto_bridge_ihf6200/ha_mqtt_codec.hpp#L482)
- Uji host mereproduksi `valid=false`, `has_telem=false`, 0 pack dan field riwayat `inh=NONE`. Dalam keadaan tersebut kode fail-closed tidak membalas permintaan Pylontech. Saat bank aktif dan valid seperti pada uji live, payload `63H` mengizinkan kedua arah. [Agregasi dan handler Pylontech](../../../ihf6200/firmware/shoto_samoto_bridge_ihf6200/bridge_protocols.hpp#L1035)

## Pembeda di Home Assistant jika terulang

1. Di **Developer Tools → States**, cek `binary_sensor.shoto_ihf6200_bank_valid` dan `sensor.shoto_ihf6200_bank_pack_count`. Buat pembacaan pada waktu yang sama dengan uji MQTT. Cari varian ID seperti `*_2` dan periksa apakah kartu bergantung pada ID entitas lama.
2. Di **Settings → Devices & services → MQTT → Configure → Listen to a topic**, dengarkan `shoto_bridge/ihf6200/bank` dan tunggu beberapa siklus sekitar 3 detik. Pastikan waktu pengujian dan broker sama. [Integrasi MQTT Home Assistant](https://www.home-assistant.io/integrations/mqtt/)
3. Jika listener menerima `valid=true` dan tiga pack, namun entitas yang dirujuk kartu tetap `off` atau 0, periksa pemetaan entitas/discovery dan entitas duplikat di HA. Jika entitas sudah `on` dan tiga pack sementara kartu tetap tampil, baca kondisi kartu dari **Raw configuration editor** dan cocokkan ID persis.
4. Jika HA tidak menerima pesan IHF6200 ketika subscriber pembanding masih menerimanya, periksa koneksi integrasi MQTT, konfigurasi broker dan log HA saat kejadian. Gangguan VirtualBox sebelumnya dapat dicocokkan dengan waktu kartu mulai berbeda. Hubungan kausal masih terbuka. [Investigasi freeze HAOS](../../../docs/reports/ISSUE_REPORT_HAOS_VIRTUALBOX_FREEZE.md)
5. Jika broker mengirim snapshot kosong, dengarkan juga `shoto_bridge/ihf6200/diag` dan `shoto_bridge/ihf6200/status`. Bila IP berganti, identifikasi pengirim lewat lease dan log broker. Bila `.141` tetap menjadi satu-satunya sumber, periksa RS485 dengan serial read-only `diag` dan `packs`, perubahan `bat_err`, serta usia sampel pack.
