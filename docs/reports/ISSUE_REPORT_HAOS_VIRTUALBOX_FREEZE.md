# HAOS VirtualBox kehilangan koneksi sampai Enter ditekan

**28 November 2026, WIB.** Status investigasi terbuka.

## Kondisi yang dilaporkan

- Home Assistant OS berjalan di Oracle VirtualBox pada host Windows 11, Intel Core i3 generasi ke-6, RAM 12 GB. VM memakai 2 vCPU, RAM 4 GB, dan disk virtual 32 GB.
- Adaptor VM terhubung Bridged melalui LAN kabel. IP HAOS `192.168.10.250` melayani UI, Observer dan broker MQTT proyek.
- Saat kejadian, akses remote gagal dan ping ke IP HAOS timeout. Waktu terjadinya tidak menentu. Untuk memulihkan akses, pengguna menekan Enter pada prompt kosong `ha >` di konsol VirtualBox.

## Observasi jaringan dari workstation

| Waktu WIB | Hasil |
|---|---|
| Sekitar 20:54 | Ping 3/3, rerata 5,23 ms. Pada 20:54:24 HTTP `8123` dan `4357` mengembalikan 200, serta port MQTT `1883` menerima koneksi TCP. Observer menampilkan Supervisor Connected, Supported, dan Healthy. |
| 20:54:48–20:55:33 | Sepuluh sampel setiap lima detik. Ping dan koneksi TCP ke `8123`, `4357` serta `1883` berhasil pada semua sampel. |
| Sekitar 20:58:43 | Setelah foto konsol dibagikan, ping 2/2, rerata 4,77 ms. UI HA HTTP 200, Observer menunjukkan Connected, Supported, Healthy, dan TCP MQTT menerima koneksi. |

Workstation mengakses subnet HA lewat router. Bukti ini menggambarkan kondisi normal pada waktu pemeriksaan. Status VM, log Windows dan log HAOS pada saat gangguan masih perlu dicocokkan.

## Bukti dari foto konsol setelah Enter

```text
[31887.251882] systemd[1]: systemd-logind.service: Watchdog timeout (limit 3min)!
[31887.388071] systemd-coredump[32162]: Process 111 (systemd-journal) of user 0 terminated abnormally without generating a coredump.
```

- `systemd-logind` adalah layanan sesi dan daya di guest HAOS. Pengawas layanan mendeteksi bahwa notifikasi periodiknya tidak diterima dalam batas 3 menit. Angka itu adalah ambang watchdog. Durasi putusnya jaringan perlu diukur sendiri. [systemd.service](https://www.freedesktop.org/software/systemd/man/251/systemd.service.html)
- `systemd-journal` adalah nama proses `systemd-journald` yang tampil dipendekkan. Layanan pencatatan log guest berhenti abnormal dan pesan tersebut mencatat bahwa core dump tidak dihasilkan. Baris foto tidak memperlihatkan sinyal, alasan terminasi, atau status penyimpanan. [systemd-coredump](https://www.freedesktop.org/software/systemd/man/latest/systemd-coredump.html)
- Kedua pesan muncul sekitar 0,14 detik terpisah pada timestamp monotonic sekitar 31.887 detik sejak boot. Waktu WIB kejadian belum diketahui. Bukti menunjukkan layanan sistem guest ikut terdampak. Urutan tampil setelah Enter belum menjelaskan pemicu atau ketergantungan antarkedua layanan.

Prioritas bergeser ke stall guest/VirtualBox, I/O disk virtual atau disk Windows, serta tekanan memori bila ada bukti OOM. Gangguan Ethernet tetap dapat menjelaskan timeout jaringan dan perlu dibandingkan dengan tanda link-down. Gangguan Ethernet semata kurang menjelaskan kedua pesan systemd. Status VM dan log menjelang angka 31.887 diperlukan untuk menetapkan akar masalah.

### Ambil log boot yang memuat kejadian

Di konsol VirtualBox, ketik `login` dari prompt `ha >` untuk membuka shell HAOS. Jalankan pembacaan berikut. Angka di filter merujuk pada timestamp di foto ini.

```sh
journalctl -b -o short-monotonic --no-pager |
  awk -F'[][]' '$2+0 >= 31500 && $2+0 <= 32000'
dmesg | awk -F'[][]' '$2+0 >= 31500 && $2+0 <= 32000'
df -h /mnt/data
free -m
```

Ring buffer `dmesg` dapat memuat pesan kernel dan konsol yang belum ditulis ke journal. Jika guest sudah reboot, lihat `journalctl --list-boots` dan pilih boot yang memuat kejadian dengan `-b -1` jika itu boot sebelumnya dan lognya masih tersedia. `dmesg` hanya membaca ring buffer boot berjalan. `df` dan `free` mengukur kondisi ketika perintah dijalankan. [Shell lokal HAOS](https://contributors.home-assistant.io/os/operating-system/debugging/) · [journalctl](https://www.freedesktop.org/software/systemd/man/latest/journalctl.html)

| Bukti yang dicari | Arti untuk langkah berikutnya |
|---|---|
| `I/O error`, `blocked for more than`, `EXT4-fs error` atau `No space left on device` | Periksa ruang guest dan volume VDI serta event `Disk`, `Ntfs`, atau driver storage di Windows. Pesan proses terblokir perlu dibaca bersama stack atau error yang mendahuluinya. |
| `Out of memory`, `oom-kill`, atau `Killed process` dengan jejak OOM | Identifikasi proses yang terbunuh dan konsumsi RAM. Gunakan bukti ini untuk menilai perubahan alokasi. |
| `soft lockup`, `RCU stall` atau jeda serentak pada banyak layanan tanpa I/O/OOM yang terlihat | Periksa status VM dan `VBox.log` pada jam Windows yang sama. Cari pause/resume, error hypervisor atau jeda penjadwalan. |

## Hipotesis dan pembeda

| Pengamatan ketika gangguan berlangsung | Penjelasan yang paling perlu diperiksa |
|---|---|
| IP host Windows dan HAOS gagal, sementara gateway dan perangkat LAN lain merespons | Periksa sleep atau gangguan NIC fisik host. Korelasikan log daya Windows dengan peristiwa link NIC/switch. |
| Gateway dan perangkat LAN lain ikut gagal | Periksa jalur jaringan bersama atau titik yang melakukan pengujian. |
| Windows aktif, status VM `Paused`, `Saved`, atau muncul pesan error | Periksa `VBox.log` dan dialog VirtualBox untuk transisi daya, penjadwalan VM, dan kegagalan I/O disk. |
| Windows aktif, VM `Running`, konsol HAOS lambat/tidak responsif, dan jaringan VM putus | Periksa stall guest/hypervisor serta penggunaan CPU, RAM, dan disk host. `Running` menunjukkan status VM di VirtualBox. Respons konsol diperlukan untuk menilai kesehatan guest. |
| Windows dan konsol HAOS responsif, tetapi ping dari host dan klien satu segmen ke HAOS gagal | Periksa adaptor Bridged yang dipilih, link Ethernet, IP guest dan pemetaan IP ke MAC di router. Periksa konflik DHCP/static hanya jika alamat/MAC tidak konsisten. |
| Observer `:4357` masih tampil saat UI `:8123` gagal | Jalur ke VM masih hidup. Fokus pada Home Assistant Core, Supervisor dan log aplikasi. |
| UI lokal berfungsi, akses domain publik gagal | Periksa jalur remote, reverse proxy, dan routing WAN. |

Di Windows, VirtualBox dapat menjeda VM ketika host suspend dan melanjutkannya saat host bangun. Keterangan bahwa Enter harus ditekan di prompt guest membuat verifikasi status VM dan jaringan Bridged lebih penting daripada mengasumsikan sleep host. Kaitan dengan Enter masih berupa urutan kejadian yang dilaporkan. Gangguan pada Core saja umumnya tidak membuat guest berhenti membalas ping. [Oracle VirtualBox 7.2](https://docs.oracle.com/en/virtualization/virtualbox/7.2/user/EN-VBOX-7-2-USER.pdf) · [Jaringan Bridged VirtualBox](https://docs.oracle.com/en/virtualization/virtualbox/7.2/user/networkingdetails.html) · [HAOS Observer](https://contributors.home-assistant.io/os/supervisor/plugins/)

## Bukti yang perlu dicatat sebelum menekan Enter

1. Catat jam WIB, termasuk menit dan detik. Dari perangkat LAN lain, bandingkan ping ke IP Windows, IP HAOS, dan gateway. Idealnya penguji berada satu subnet dengan HAOS. Gunakan perangkat yang sama untuk membuka `http://192.168.10.250:4357` dan `http://192.168.10.250:8123`.
2. Cek apakah Windows responsif. Di VirtualBox Manager, catat **Running**, **Paused** atau status lain, dan foto konsol serta dialog. Bandingkan ping ke HAOS dari host Windows dengan ping dari klien LAN. Catat apakah sesi pulih saat konsol mendapat fokus atau baru setelah Enter.
3. Simpan `VBox.log` dan, bila VM telah direstart, `VBox.log.1` melalui menu **Logs** di VirtualBox Manager. Cocokkan waktu Windows dengan waktu relatif pada `VBox.log` memakai waktu mulai log. Cari transisi suspend/resume dan pause, error disk/I/O, serta perubahan link virtual.
4. Pada Windows, buka **Event Viewer → Windows Logs → System** dan lihat `Kernel-Power`, `Power-Troubleshooter`, serta event driver Ethernet atau disk pada menit yang sama. Lihat CPU, memori, dan **Active time** disk pada Task Manager. Periksa ruang bebas pada volume Windows yang menyimpan VDI dan disk di HAOS secara terpisah.
5. Setelah pulih, di prompt lokal `ha >` ambil keluaran `host logs`, `supervisor logs`, `core logs` dan `network info`. Perhatikan pesan suspend/resume guest, kernel stall, reset/link-down NIC, I/O error atau OOM. Saat memakai terminal yang sudah berada di shell, awali tiap perintah dengan `ha`. [Log VirtualBox](https://docs.oracle.com/en/virtualization/virtualbox/7.2/user/Troubleshooting.html) · [HA CLI](https://www.home-assistant.io/common-tasks/os/)

### Pembacaan status VM dan log daya Windows

Jalankan di PowerShell pada host Windows. Ganti nama VM sesuai tampilan VirtualBox Manager.

```powershell
$vbox = Join-Path $env:ProgramFiles 'Oracle\VirtualBox\VBoxManage.exe'
& $vbox showvminfo '<nama VM>' --machinereadable |
  Select-String '^(VMState|VMStateChangeTime|nic1|bridgeadapter1|cableconnected1|macaddress1)='
Get-WinEvent -FilterHashtable @{
  LogName = 'System'
  ProviderName = @('Microsoft-Windows-Kernel-Power', 'Microsoft-Windows-Power-Troubleshooter')
  StartTime = (Get-Date).AddDays(-1)
} | Select-Object -First 20 TimeCreated, Id, ProviderName, Message
```

`powercfg /lastwake` dapat membantu setelah dugaan sleep. Jalankan `powercfg /systemsleepdiagnostics /output "$env:TEMP\ha-host-sleep.html"` dari PowerShell administrator untuk laporan lebih lengkap bila diperlukan. [VBoxManage showvminfo](https://docs.oracle.com/en/virtualization/virtualbox/7.2/user/vboxmanage.html) · [Get-WinEvent](https://learn.microsoft.com/en-us/powershell/scripting/samples/creating-get-winevent-queries-with-filterhashtable) · [Powercfg](https://learn.microsoft.com/en-us/windows-hardware/design/device-experiences/powercfg-command-line-options)

## Urutan tindakan berdasarkan bukti

1. Pertahankan 2 vCPU dan 4 GB sementara. HA mendokumentasikan minimum 2 vCPU dan 2 GB. Disk 32 GB adalah ukuran bawaan image VM. Evaluasi kapasitas dari beban aktual serta ruang kosong host dan guest. [Persyaratan Home Assistant OS](https://www.home-assistant.io/installation/windows)
2. Bila log menunjukkan sleep/hibernate host bertepatan dengan putusnya akses, uji **Sleep/Hibernate saat tercolok = Never** di pengaturan daya Windows. Monitor boleh tetap mati sesuai jadwal. Uji dengan durasi melebihi pola gangguan yang biasa diamati. [Pengaturan daya Windows 11](https://support.microsoft.com/en-us/windows/experience/power-battery/power-settings-in-windows-11)
3. Bila bukti mengarah ke jaringan, pastikan adaptor Bridged memilih Ethernet fisik yang aktif dan **Cable Connected** aktif. Cocokkan alamat `192.168.10.250` dengan MAC VM dari Manager dan entri router. Pertahankan alamat proyek untuk MQTT. Ubah satu pengaturan setiap kali uji.
4. Bila VM tetap `Running` tetapi guest stall, catat versi VirtualBox, HAOS, backend virtualisasi aktif dari log, serta beban disk/CPU. Oracle mencatat kemungkinan penurunan performa saat VirtualBox memakai Hyper-V pada host Windows. Dari log, bedakan penggunaan backend tersebut dari penyebab freeze yang masih belum terkonfirmasi. Bila log menunjukkan masalah penyimpanan, periksa kesehatan media, ruang bebas dan ukuran basis data Recorder sebelum mengubah retensi atau memperbesar disk. [Troubleshooting VirtualBox](https://docs.oracle.com/en/virtualization/virtualbox/7.2/user/Troubleshooting.html) · [Home Assistant Recorder](https://www.home-assistant.io/integrations/recorder/)
