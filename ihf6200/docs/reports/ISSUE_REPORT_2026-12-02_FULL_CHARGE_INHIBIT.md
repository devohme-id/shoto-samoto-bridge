# IHF6200 berpindah otomatis ke PLN saat SOC 100%

Pada 2 Desember 2026 operator melaporkan IHF6200 berpindah otomatis ke PLN saat gejala on/off pada baterai penuh. Tangkapan layar Activity HA `SCR-20261202-tgqp.png` memperlihatkan perubahan `Bank Inhibit Reason` pada `PLTS Samoto IHF6200`. Waktu berikut mengikuti tampilan HA dengan asumsi WIB. Detik perpindahan, status komunikasi BMS, dan versi ESP32 saat kejadian masih perlu dicocokkan dengan histori.

## Riwayat Home Assistant

| Waktu | Perubahan yang tampil |
|---|---|
| 08:07:17 | `Unavailable` → `NONE` pada detik yang sama |
| 11:31:54 | `CRITICAL` |
| 12:12:56 | `DELTA_V` |
| 15:48:44 | `CRITICAL` |
| 15:50:14 | `DELTA_V` |
| 17:24:46 | `Unavailable` |
| 17:24:48 | `DELTA_V` → `NONE` pada detik yang sama |

`Bank Inhibit Reason` membaca `inh`, yaitu alasan inhibit terakhir yang disimpan ESP32. Pada `v3.2.2`, bridge mencatat alasan ketika bank dengan pack aktif masuk kondisi invalid dari valid, atau saat pencatatan inhibit pertama. Bank yang kembali valid tetap menerbitkan alasan sebelumnya. Dalam satu sesi dengan pengirim yang sama dan tanpa reset diagnostik, pergantian alasan menunjukkan ada kondisi valid di antara trip yang dicatat. Jeda 90 detik dari `CRITICAL` ke `DELTA_V` pada pukul 15:48–15:50 hanya mengukur interval antara dua perubahan yang tampil di HA. Durasi inhibit perlu dibaca dari `Bank Valid` dan izin charge/discharge. [Pencatatan trip](../../../ihf6200/firmware/shoto_samoto_bridge_ihf6200/bridge_source.hpp#L1093) · [Payload MQTT](../../../ihf6200/firmware/shoto_samoto_bridge_ihf6200/ha_mqtt_codec.hpp#L522)

`Unavailable` mengikuti availability MQTT. Saat availability pulih, HA dapat menampilkan kembali nilai terakhir sebelum payload bank baru masuk. Ini cocok dengan `DELTA_V` yang muncul lagi pukul 17:24:48. Pada pengirim yang sama, boot atau `reset_diag` dapat mengembalikan alasan ke `NONE`. Reconnect biasa mempertahankan alasan yang disimpan firmware. Cocokkan uptime, IP, counter dan log broker untuk membedakan reset ESP32, reset diagnostik, pergantian pengirim, dan gangguan sesi MQTT. [MQTT Home Assistant](https://www.home-assistant.io/integrations/mqtt/#using-availability-topics) · [Penanganan availability di HA Core](https://github.com/home-assistant/core/blob/2026.11.3/homeassistant/components/mqtt/entity.py#L731-L775) · [Reset diagnostik](../../../ihf6200/firmware/shoto_samoto_bridge_ihf6200/bridge_source.hpp#L1328)

## Respons firmware pada SOC penuh

Uji host C++11 dan C++17 pada `v3.2.2` (`16adc16`) menggunakan tiga frame Shoto SD-BA430 TLV Format B yang disesuaikan dari fixture 140 byte. Frame melewati parser, agregasi dan responder Pylontech. Konfigurasi uji memakai kebijakan bawaan tiga pack IHF6200. Data tabel adalah hasil simulasi.

| Kondisi sampel | Bank valid | SOC `61H` | Payload `62H` | Izin `63H` | CCL / DCL |
|---|---|---|---|---|---|
| Sel normal, SOC 100,00% | Ya | 100% | `00000000` | `0xC0` | 90 / 120 A |
| Satu sel 3650 mV | Ya | 100% | `20000000` | `0x40` | 0 / 120 A |
| Satu sel 3750 mV | Ya | 100% | `20002000` | `0x40` | 0 / 120 A |
| Satu sel 2550 mV | Ya | 100% | `10001000` | `0x80` | 90 / 0 A |
| Satu pack melaporkan 65 °C | Invalid (`CRITICAL`) | 0% | `08000808` | `0x00` | 0 / 0 A |
| Proteksi OV dan UV pada pack yang sama | Invalid (`CRITICAL`) | 0% | `30003008` | `0x00` | 0 / 0 A |
| Tegangan pack 52,30 / 53,40 / 53,40 V | Invalid (`DELTA_V`) | 0% | `00000008` | `0x00` | 0 / 0 A |

SOC 99,49% dikirim sebagai 99% dan 99,50% sebagai 100%. Izin serta alarm tetap sama pada sampel sehat. CCL adalah batas arus yang diizinkan. Arus charge aktual dapat mencapai 0 A saat penuh meski izin `0xC0` tetap aktif. Pada inhibit penuh dengan telemetri tersedia, HA tetap dapat menampilkan SOC mentah 100% sementara respons `61H` ke inverter berisi 0%. Uji codec juga menghasilkan `valid=true` dan izin discharge aktif dengan `inh=DELTA_V` setelah sampel pulih. [Agregasi dan responder](../../../ihf6200/firmware/shoto_samoto_bridge_ihf6200/bridge_protocols.hpp#L1191) · [Codec bank](../../../ihf6200/firmware/shoto_samoto_bridge_ihf6200/ha_mqtt_codec.hpp#L493)

### Pemicu yang perlu diperiksa

- **`CRITICAL` pada Format B `v3.2.2`.** Bridge menandai pack kritis bila suhu terlapor `>= 65 °C` atau `<= −10 °C`, atau proteksi OV dan UV muncul pada pack yang sama. OV sel saja memblokir charge mulai 3650 mV. Pada 3750 mV bit proteksi OV ikut aktif. UV sel saja memblokir discharge. Gunakan `Prot Flags` per pack untuk mencari bit termal (`512` / `1024`) atau kombinasi OV (`1` / `2`) dan UV (`4` / `8`). Flag tingkat bank menggabungkan bit semua pack. Pada revisi sebelum proteksi per arah, satu flag OV atau UV sudah bisa memicu inhibit penuh. [Parser SD-BA430](../../../ihf6200/firmware/shoto_samoto_bridge_ihf6200/bridge_protocols.hpp#L448) · [Uji revisi lama](ISSUE_REPORT_2026-11-27.md)
- **`DELTA_V`.** Bridge membandingkan tegangan pack tertinggi dan terendah ketika sedikitnya dua pack aktif. Selisih harus melebihi `Policy Max Delta V`, yang secara bawaan bernilai `1,0 V`. Firmware membaca ulang pack aktif sebelum menerbitkan inhibit ini. Bila baca ulang gagal, slot mempertahankan sampel sebelumnya untuk agregasi. Pembacaan berurutan saat arus berubah atau umur sampel yang berbeda dapat menghasilkan delta terlapor. Verifikasi tegangan, arus, usia dan `miss` tiap pack di sekitar trip sebelum menyimpulkan ada selisih fisik. [Klasifikasi bank](../../../ihf6200/firmware/shoto_samoto_bridge_ihf6200/bridge_protocols.hpp#L991) · [Baca ulang pack](../../../ihf6200/firmware/shoto_samoto_bridge_ihf6200/bridge_source.hpp#L1012)
- **Pemulihan izin.** Bridge dapat kembali mengirim `0xC0` pada siklus valid berikutnya. Ambang OV charge 3650 mV juga memakai pembanding yang sama pada saat masuk dan pulih. Jika pembacaan mendekati ambang berulang kali, izin charge dapat beralih `0x40` ↔ `0xC0` dengan discharge tetap aktif. Inhibit penuh berulang dapat menarik dan mengembalikan izin discharge. Kedua pola perlu dicocokkan dengan mode keluaran, kode fault dan kejadian AC di inverter. [Ambang sel](../../../ihf6200/firmware/shoto_samoto_bridge_ihf6200/bridge_protocols.hpp#L448) · [Commit snapshot bank](../../../ihf6200/firmware/shoto_samoto_bridge_ihf6200/bridge_source.hpp#L1085)

## Bukti yang menentukan pemicu transfer ke PLN

Dalam mode PYL, bridge mengirim limit arus, izin, SOC dan alarm. IHF6200 memilih sumber keluaran. Catat awal `Mains/Bypass` atau aliran daya PLN yang memasok beban di LCD/Siseli, lalu lihat kondisi tepat sebelumnya. [Uji jalur PYL pada insiden sebelumnya](ISSUE_REPORT_2026-11-27.md)

| Kondisi sebelum transfer | Interpretasi dan pemeriksaan |
|---|---|
| `Bank Valid=off`, `63H=0x00` dan `62H` menandai System Fault | Inhibit penuh menutup discharge dan mengirim SOC 0% melalui `61H`. Cocokkan kenaikan `Inhibit Count` dan alasan aktif dengan waktu transfer. |
| DCL 0 A dengan bank valid, misalnya `63H=0x80` | Discharge dibatasi. Periksa tegangan sel minimum dan flag UV per pack. Kondisi dua pembatasan per arah pada pack berbeda bisa menghasilkan `0x00` dengan bank valid. |
| `BMS Communication Normal=No` dan balasan PYL berhenti | Periksa usia TX `61H/62H/63H`, penghitung RX/TX, uptime ESP32 dan pack online untuk menemukan putus jalur komunikasi. |
| Discharge tetap aktif dengan `0x40` atau `0xC0` dan komunikasi normal | Periksa alarm `62H`, prioritas sumber, daya PV dan beban, serta status dan setelan transfer inverter. `0x40` tetap mengizinkan discharge. |

1. Mulai dari histori 15:48:44 dan 15:50:14 karena dua alasan berubah dalam 90 detik. Cocokkan `Bank Valid`, `Bank Allow Discharge`, DCL, kenaikan `Inhibit Count`, SOC pada LCD dan frame TX dengan timestamp perpindahan ke PLN. Konfirmasikan Menu 05 dan versi ESP32 saat kejadian.
2. Untuk trip yang waktunya cocok, ambil tegangan, arus, `Cell Min/Max`, suhu min/maks, `Prot Flags`, usia sampel dan `miss` pack 1–3. Cocokkan `last_inh_dv` dan `dv_retry_fail` dari `shoto_bridge/ihf6200/diag` dengan `pol_dv` dari `/bank`. Serial `diag`, `packs` dan `cells` pada 115200 baud beserta log `[INHIBIT]`/`[RETRY]` memberi data per pack dan umur frame terakhir.
3. Untuk 08:07:17 dan 17:24:46–17:24:48, bandingkan `uptime_s`, `mqtt_reconn`, `ip` dan log broker dengan status komunikasi PYL. Uptime ESP32 yang turun menunjukkan boot bridge. Bila uptime berlanjut, periksa sesi MQTT/HA atau reset counter. Saat ini belum ada timestamp yang menghubungkan `Unavailable` dengan perpindahan keluaran.

## Prioritas perbaikan firmware

Uji host C++11 dan C++17 dengan `PackState` simulasi menelusuri cabang baca ulang dan jalur balasan `63H` di `v3.2.2`.

| Skenario simulasi | Hasil kode sekarang |
|---|---|
| Delta awal 1,10 V. Pack 1 gagal dibaca ulang dan tetap 52,30 V. Pack 2 dan 3 terbaca 52,80 V dan 52,90 V | Agregasi campuran kembali valid dan mengirim `0xC0`. Penghitung retry dapat menganggap kondisi pulih walaupun satu pembacaan ulang gagal. |
| Sampel tertua melewati batas umur ketika balasan masih memakai snapshot sebelumnya | Agregasi ulang pada waktu tersebut menghasilkan `STALE` dan `0x00`. Responder dengan snapshot lama yang masih bertanda valid menghasilkan `0xC0`. |
| Satu pack membatasi charge dan pack lain membatasi discharge | `Bank Valid` tetap aktif. Kedua izin arus ditutup dan `63H` berisi `0x00`. |

Hasil tersebut membuktikan jalur kode pada host. Kaitan masing-masing dengan kejadian fisik IHF6200 masih terbuka. [Baca ulang dan commit snapshot](../../../ihf6200/firmware/shoto_samoto_bridge_ihf6200/bridge_source.hpp#L1056) · [Snapshot saat inverter meminta data](../../../ihf6200/firmware/shoto_samoto_bridge_ihf6200/bridge_source.hpp#L1255)

1. **Periksa kesegaran data saat mengirim balasan.** Sertakan waktu sampel tertua dari pack yang digunakan dalam snapshot bank. Periksa usia sampel sebelum membalas permintaan inverter. Snapshot yang melewati `POLICY_FRESHNESS_MS` harus menahan kedua izin. Gunakan status yang sama untuk encoding `61H/62H/63H` pada snapshot yang kedaluwarsa. Jalur tanpa telemetri mengikuti aturan diam saat boot atau nol pack.
2. **Bedakan hasil baca ulang dari hasil agregasi.** Catat keberhasilan dan umur sampel per pack. Konfirmasi `DELTA_V` atau pemulihannya dari putaran baca ulang yang berhasil untuk setiap pack aktif dalam jendela waktu yang sama. Jika bank melampaui ambang delta dan ada timeout pada konfirmasi, tahan kedua izin tertutup sampai putaran baru lulus atau aturan offline mengeluarkan pack yang gagal dan bank dinilai ulang. Uji beban bus agar jendela waktu cukup untuk polling normal. Ambang trip dan batas 15S LFP yang berlaku menjadi acuan uji.
3. **Rekam transisi kedua izin arus.** Publikasikan alasan inhibit sekarang dan alasan trip terakhir. Rekam waktu, boot ID, versi firmware, alasan reset ESP32, voltase dan umur sampel per pack, sel min/maks, suhu, `Prot Flags`, hasil retry dan CCL/DCL. Kaitkan catatan itu dengan byte izin `63H` yang terkirim. Gunakan satu catatan saat izin berubah agar siklus singkat dapat terlihat di Serial/MQTT walaupun publikasi berkala HA melewatkannya. Boot ID dan alasan reset membantu menelusuri `Unavailable`. [API reset Espressif](https://docs.espressif.com/projects/esp-idf/en/v4.4.8/esp32/api-reference/system/system.html#reset-reason)
4. **Uji histeresis pada pemulihan izin yang berulang.** Trip yang sah menutup izin sesuai proteksi saat ini. Jika IHF6200 kembali ke baterai lalu pindah lagi ke PLN mengikuti izin discharge yang berubah, uji pembukaan kembali izin setelah dua putaran sampel sehat berturut-turut sebagai kandidat bench. Ukur jeda *return to battery*. Jika rekaman menunjukkan `0x40` ↔ `0xC0` dekat 3650 mV dengan discharge tetap aktif, cocokkan alarm `62H` dengan keputusan inverter sebelum mengubah pemulihan charge.

Urutan implementasi yang diusulkan dimulai dari validasi umur, hasil retry, dan pencatatan transisi. Uji replay harus mencakup SOC 100% sehat, timeout satu pack saat retry, snapshot lewat batas umur sebelum balasan, sel yang berulang melintasi ambang, serta `CRITICAL` dan `DELTA_V` yang bertahan. Uji fisik berikutnya perlu mencocokkan transisi `63H` dengan status keluaran IHF6200.

---

## Implementasi Perbaikan `v3.3.0` (`2026-12-03`)

Bukti lanjutan operator pada `2026-12-03` (`11:37:34–11:40:32 WIB`) mengonfirmasi dua gejala serempak pada 100% SOC (`IHF6200` & `ILS6300` berbagi core yang sama):
1. **`Bank Allow Charge` bolak-balik `Off ↔ On` setiap 3–30 detik** (karena pemutus charge `>= 3650 mV` langsung pulih di `3649 mV` tanpa histeresis maupun penurunan arus bertahap).
2. **`INHIBIT: DELTA_V`** saat `Delta V Bank = 254 mV` (sel tidak seimbang sehingga 1 pack menyentuh cut-off MOSFET charge internal lebih dulu → tegangan antar-pack berbeda `> 1,0 V`, memicu `63H = 0x00` & `SOC = 0%` dan membuat inverter on/off switch ke PLN).

Perbaikan 3-lapis pada **`v3.3.0`** ([`config.h`](../../../ihf6200/firmware/shoto_samoto_bridge_ihf6200/config.h), [`bridge_protocols.hpp`](../../../ihf6200/firmware/shoto_samoto_bridge_ihf6200/bridge_protocols.hpp), [`ha_mqtt_codec.hpp`](../../../ihf6200/firmware/shoto_samoto_bridge_ihf6200/ha_mqtt_codec.hpp), [`shoto_samoto_bridge.ino`](../../../ihf6200/firmware/shoto_samoto_bridge_ihf6200/bridge_source.hpp)):
1. **Dynamic CCL Tapering (`compute_tapered_ccl()`):** Menurunkan batas `CCL` secara bertahap berdasarkan `max_cell_mv` (`>= 3450 mV → max 20 A` / `10 A` untuk 1 pack; `>= 3520 mV → max 10 A` / `5 A` 1 pack; `>= 3580 mV → max 5 A`; `>= 3650 mV → 0 A`) agar balancer internal Shoto sempat meratakan sel tanpa menabrak cut-off.
2. **Histeresis Izin Charge (`ChargeGateState` / `apply_bank_charge_control()`):** Begitu sel menyentuh `>= 3650 mV` (dikonfirmasi `1×` retry `150 ms` untuk menapis glitch AFE), `Allow Charge` dikunci OFF (`63H = 0x40`, `CCL = 0 A`, **`Allow Discharge` tetap `YES` & `SOC` asli**) dan baru diizinkan kembali setelah semua sel turun ke **`<= 3450 mV`** (histeresis `200 mV`).
3. **Top-of-Charge `DELTA_V` Charge-Only Block (`is_top_of_charge_delta_v()`) + Default `CVL = 53.2 V`:**
   - Saat selisih antar-pack `> POLICY_MAX_DELTA_V` (`1,0 V`) pada zona penuh (`min_v >= 50.5 V` dan selisih `<= 2.5 V`), baik pada **2 pack (`ILS6300`)** maupun **3–4 pack (`IHF6200`)**, bridge tetap `bank.valid = true` (**`Allow Discharge = YES`, `DCL` penuh, `SOC = 100%`**, `63H = 0x40`) sambil mengunci **`Allow Charge = OFF`** hingga selisih menyempit ke `<= 0,5 × POLICY_MAX_DELTA_V`. Selisih di zona discharge (`min_v < 50.5 V`) atau selisih ekstrem (`> 2.5 V`) tetap *fail-closed* `INHIBIT_DELTA_V` (`0 A / 0 A`).
   - `POLICY_CVL_MAX_V` & `HA_POLICY_CVL_DEFAULT_V` diturunkan dari `53.6f` ke **`53.2f`** (`3,547 V/sel`) untuk mencegah sel *runner* melonjak ke `3650 mV`.
   - Diverifikasi lewat **Suite 14** di [`tests/bridge_test.cpp`](../../../tests/bridge_test.cpp) (C++11 & C++17), `tests/ha_mqtt_test.cpp`, 4 stub build `.ino`, dan `tests/test_ha_artifacts.py`.

## Batas Pengisian 99% pada `v3.4.0` (2026-12-03)

Firmware bersama IHF6200 dan ILS6300 kini menjeda pengisian saat pack online dengan SOC tertinggi mencapai 99%. Kriteria per pack memberi margin ketika salah satu pack mendekati penuh lebih cepat dari yang lain. Pada bank sehat dengan discharge diizinkan, balasan tetap memuat SOC bank asli (`61H`), status proteksi (`62H`), `CCL = 0 A`, DCL sesuai proteksi dan byte izin `0x40` (`63H`). Pada setelan bawaan, pengisian bisa diizinkan kembali saat SOC tertinggi turun ke 97% dan proteksi mengizinkan.

Uji host bank 1–4 pack memverifikasi ambang, histeresis, serta isi frame. Validasi unit fisik perlu mengorelasikan batas CCL dengan arus charge terukur, status baterai/BMS dan mode keluaran inverter, terutama jika IHF6200 kembali berpindah ke PLN. [Pengaturan dan kriteria uji di Home Assistant](../../../docs/guides/GUIDE-HOME-ASSISTANT.md#batas-pengisian-soc-untuk-ihf6200-dan-ils6300)
