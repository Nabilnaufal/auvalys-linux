<h1 align="center">Auvalys For Linux</h1>

<p align="center">
  <img src="auvalys.png" alt="Auvalys" width="160">
</p>

<p align="center">
  Port Linux tidak resmi dari <strong>Auvalys 1.0.2</strong> (Windows x64).
  Berjalan native memakai Compose Desktop, JRE 21, Skiko Linux, JNA Linux, dan
  decoder audio <code>ffmpeg</code> — tanpa Wine atau Proton.
</p>

<p align="center">
  <a href="https://github.com/Nabilnaufal/auvalys-linux/releases/tag/v1.0.2">Release v1.0.2</a> ·
  <a href="LICENSE">Lisensi MIT</a> ·
  <a href="https://auvalys.id/">Situs resmi Auvalys</a>
</p>

> **Kredit:** Aplikasi asli **Auvalys** untuk **Android** dan **Windows** dibuat
> oleh **DAPZ.DEV** — situs resmi: [auvalys.id](https://auvalys.id/). Repo dan
> paket ini adalah port Linux tidak resmi dan tidak berafiliasi dengan DAPZ.DEV.

## Ringkasan

Repo ini menyediakan Auvalys 1.0.2 untuk Linux x86_64 dalam bentuk paket siap
pakai. Aplikasi asli tetap dipakai; shim API Win32 (`native/win_shim.c`),
decoder audio `ffmpeg`, dan trust store Linux ditambahkan di sekelilingnya agar
UI Compose Desktop berjalan native di Linux.

Paket rilis sudah membawa aplikasi, JRE 21, Skiko Linux, JNA Linux, dan native
shim. Java sistem tidak diperlukan.

## Fitur yang Berjalan

- UI Compose Desktop dengan jendela yang dikelola window manager (dekorasi native).
- Pencarian, streaming, unduh, dan pemutaran audio: MP3, M4A/AAC, FLAC, Opus,
  OGG, WAV, WMA, dan MP4 audio melalui `ffmpeg`.
- Login Google melalui browser sistem dan callback URI `auvalys://`.
- Integrasi desktop: launcher `auvalys`, ikon, menu aplikasi, handler URI, dan
  single-instance IPC.
- Uji mandiri 18 pemeriksaan melalui `auvalys --cek`.

## Tangkapan Layar

Tampilan asli Auvalys yang berjalan native di Linux. Klik gambar bersorotan untuk
membuka versi tanpa sorotan.

### Beranda

[![Beranda Auvalys](docs/screenshots/beranda-sorotan.png)](docs/screenshots/beranda.png)

1. **Sidebar navigasi** — Beranda, Cari, Pustaka, Dengar Bersama, Studio, Kamu, Pengaturan, dan playlist.
2. **Pencarian cepat** — cari lagu, artis, album, atau lirik dengan `Ctrl+K`.
3. **Sapaan & tombol Putar** — ringkasan lagu hari ini dan tombol putar cepat.
4. **Bilah pemutar** — lagu aktif, kontrol putar, lirik, antrean, volume, dan mode tampilan.

### Pencarian dan Pustaka

![Pencarian Auvalys](docs/screenshots/pencarian.png)

Hasil pencarian dengan saran cepat, tab Semua/Lagu/Album/Artis/Playlist, dan daftar
lagu dengan jumlah pemutaran.

![Pustaka Auvalys](docs/screenshots/pustaka.png)

Pustaka menyatukan playlist, album, artis, pencarian internal, dan filter konten.

### Pemutar Penuh dan Lirik

[![Pemutar penuh Auvalys](docs/screenshots/pemutar-sorotan.png)](docs/screenshots/pemutar.png)

1. **Lirik tersinkron** — tampil berdampingan dengan sampul dan latar yang mengikuti lagu.
2. **Info lagu** — judul, artis, tombol favorit, dan menu lainnya.
3. **Kontrol pemutaran** — acak, sebelumnya, putar/jeda, berikutnya, dan ulangi.
4. **Panel ekstra** — kontrol tambahan pemutar dan volume.

### Studio DJ

[![Studio Auvalys](docs/screenshots/studio-sorotan.png)](docs/screenshots/studio.png)

1. **Deck A** — pilih lagu, Sync, Key lock, pitch (±8%), loop, hot cue, sampler, dan Vokal.
2. **Mixer** — Gain, EQ High/Mid/Low, Filter, Master, transisi, dan crossfader A/B.
3. **Deck B** — kontrol setara untuk sisi B.

> Pemutar video dan fitur berbasis video mengikuti batasan kompatibilitas di bawah.

### Pengaturan Tampilan dan Suara

[![Pengaturan tampilan Auvalys](docs/screenshots/tampilan-sorotan.png)](docs/screenshots/tampilan.png)

1. **Tema** — Gelap, Terang, atau Ikuti Windows.
2. **Warna aksen** — ikuti sampul atau pilih warna manual.
3. **Liquid glass** — panel transparan dengan pengaturan Blur kaca dan Pembiasan kaca.

[![Pengaturan suara Auvalys](docs/screenshots/suara-sorotan.png)](docs/screenshots/suara.png)

1. **Gaya suara** — preset Asli, Bass tebal, Jernih, Lirih, Konser, 8D, Lo-fi, Slowed + reverb, Sped up, dan Nightcore.
2. **Efek** — Reverb dan Slowed/sped up.
3. **Kecepatan dan nada** — slider Kecepatan, Nada, dan Oktaf; Equalizer tersedia di bawahnya.

## Kompatibilitas dengan Versi Windows

### Tidak tersedia di Linux

| Fitur | Penyebab / catatan |
| --- | --- |
| Pemutaran video, klip/canvas video, dan ekspor/simpan MP4 | Jalur Media Foundation dan D3D11 tidak diemulasikan. Audio dan sampul statis tetap berjalan. |
| Dynamic Island (overlay melayang) | Memakai layered window Win32 (`AuvalysPulau`); overlay tidak dirender di Linux. |
| Hotkey global dan tombol media keyboard | `RegisterHotKey` tidak didukung; shortcut yang bekerja hanya saat jendela aplikasi aktif. |
| Autostart "Buka saat Windows dimulai" | Aplikasi menulis registry Windows dan tidak membuat entri startup Linux. |
| Update otomatis dalam aplikasi | Updater memakai endpoint Windows `pkg=com.auvalys.win`, mengunduh MSI, dan memanggil `msiexec`. Perbarui lewat paket rilis. |
| Integrasi volume sistem Windows | Core Audio (`IMMDeviceEnumerator`) tidak tersedia; volume internal Auvalys tetap berfungsi. |
| Efek kaca real-time dari wallpaper atau tangkapan jendela lain | Pembacaan wallpaper, foreground window, dan capture GDI/Win32 tidak berfungsi. |
| Notifikasi/overlay dan pengaturan posisi berbasis monitor Windows | Deteksi monitor, DPI, kursor, serta status daya/fullscreen memakai stub atau nilai tetap (1920×1080, 96 DPI). |

### Terbatas atau bergantung lingkungan

- **System tray:** memakai `java.awt.SystemTray` (XEmbed). Berfungsi bila tray
  host menyediakan slot XEmbed; di Wayland/Hyprland perilakunya bergantung pada
  tray host dan XWayland.
- **Pemutar mini:** jendela Compose dapat tampil, tetapi efek kaca, penangkapan
  jendela di belakangnya, dan perilaku kartu melayang bergantung pada window
  manager serta tidak mendapat capture Win32.
- **Buka folder:** membuka direktori melalui `xdg-open`; tidak memilih file di
  file manager seperti Explorer Windows.
- **Login Google:** browser dan callback URI sudah ditangani, tetapi login penuh
  tetap membutuhkan akun Google pengguna dan handler URI default yang benar.
- **Sesi grafis:** berjalan melalui X11 atau Wayland dengan XWayland (backend AWT);
  bukan klien Wayland native.

### Catatan keamanan

Penyimpanan token/login (`brankas`) tidak memakai DPAPI Windows. Di Linux, isi
brankas disalin lokal tanpa enkripsi OS; lindungi direktori data pengguna dan
jangan membagikan folder data Auvalys.

## Kebutuhan

- Linux **x86_64** dengan glibc dan sesi grafis X11 atau Wayland (XWayland).
- `ffmpeg` dan `ffprobe` tersedia di `PATH`. Contoh:
  - Arch: `sudo pacman -S ffmpeg`
  - Debian/Ubuntu: `sudo apt install ffmpeg`
- `xdg-utils` untuk membuka browser dan file.
- Koneksi internet untuk fitur online.
- Java 21 sudah dibundel di paket rilis.

## Instalasi

Pilih salah satu metode di bawah. Semua aset rilis tersedia di halaman
[Release v1.0.2](https://github.com/Nabilnaufal/auvalys-linux/releases/tag/v1.0.2)
beserta `SHA256SUMS`.

| Metode | Cocok untuk | Lokasi pemasangan |
| --- | --- | --- |
| Installer curl | Semua distro Linux x86_64 glibc | `~/.local/opt/auvalys` + `~/.local/bin/auvalys` |
| Paket `.deb` | Debian, Ubuntu, turunannya | `/opt/auvalys` + `/usr/bin/auvalys` |
| Paket Arch | Arch Linux dan turunannya | `/opt/auvalys` + `/usr/bin/auvalys` |
| Arsip `.tar.gz` | Semua distro, instalasi manual | folder pilihan |

### 1. Installer curl

Installer ini memasang untuk pengguna saat ini (tanpa `sudo`), memverifikasi
checksum SHA-256 sebelum ekstrak, membuat symlink `auvalys`, serta mendaftarkan
desktop entry dan handler URI. Data pengguna di `~/.local/share/auvalys` tidak
disentuh, sehingga menjalankan ulang installer juga berfungsi sebagai upgrade.

```bash
curl -fsSL https://github.com/Nabilnaufal/auvalys-linux/releases/download/v1.0.2/install.sh | sh
```

Jika `~/.local/bin` belum ada di `PATH`, tambahkan direktori tersebut atau
panggil `~/.local/bin/auvalys`.

### 2. Debian / Ubuntu (`.deb`)

Unduh `auvalys_1.0.2_amd64.deb` dan `SHA256SUMS` dari halaman release, lalu
verifikasi checksum:

```bash
sha256sum -c SHA256SUMS --ignore-missing
```

Pasang paket (APT akan menyelesaikan dependensi):

```bash
sudo apt install ./auvalys_1.0.2_amd64.deb
```

Alternatif tanpa APT:

```bash
sudo dpkg -i ./auvalys_1.0.2_amd64.deb
sudo apt -f install
```

Paket memasang aplikasi di `/opt/auvalys`, launcher `/usr/bin/auvalys`, desktop
entry, ikon, dan handler `x-scheme-handler/auvalys`. Jika callback login Google
belum diarahkan ke Auvalys, jalankan sekali sebagai pengguna:

```bash
xdg-mime default auvalys.desktop x-scheme-handler/auvalys
```

### 3. Arch Linux dan turunan Arch

#### Paket rilis Arch (`.pkg.tar.zst`)

Unduh `auvalys-bin-1.0.2-1-x86_64.pkg.tar.zst` dan `SHA256SUMS`, verifikasi
checksum, lalu pasang:

```bash
sha256sum -c SHA256SUMS --ignore-missing
sudo pacman -U ./auvalys-bin-1.0.2-1-x86_64.pkg.tar.zst
```

Paket akan menarik dependensi yang dibutuhkan dari repo resmi (termasuk
`ffmpeg`, `xdg-utils`, dan library X11/audio). Jika callback login Google belum
terarah, jalankan:

```bash
xdg-mime default auvalys.desktop x-scheme-handler/auvalys
```

#### Build dari resep AUR lokal

Resep paket AUR `auvalys-bin` sudah tersedia di repo (`aur/auvalys-bin/`).
Paket AUR belum dipublikasikan ke AUR; sampai publikasi selesai, gunakan paket
rilis di atas atau build resep lokal:

```bash
git clone https://github.com/Nabilnaufal/auvalys-linux.git
cd auvalys-linux/aur/auvalys-bin
makepkg -si
```

Setelah paket AUR dipublikasikan, pengguna Arch dapat memasang dengan
`yay -S auvalys-bin` atau `paru -S auvalys-bin`.

### 4. Arsip `.tar.gz` manual

Cocok untuk instalasi portabel atau distro selain Debian/Ubuntu/Arch.

```bash
# Unduh Auvalys-1.0.2-linux-x64.tar.gz dan SHA256SUMS terlebih dahulu
sha256sum -c SHA256SUMS --ignore-missing
tar -xzf Auvalys-1.0.2-linux-x64.tar.gz
cd Auvalys-1.0.2-linux-x64
./auvalys
```

Opsional, pasang shortcut menu aplikasi untuk pengguna saat ini:

```bash
./install-desktop.sh
```

Folder arsip bersifat relocatable dan dapat dipindahkan; jangan pindahkan
`install-desktop.sh` tanpa menjalankannya ulang setelah lokasi berubah.

## Verifikasi dan Uji Mandiri

Setelah instalasi, jalankan pemeriksaan bawaan (18 pemeriksaan; membutuhkan
`ffmpeg` dan koneksi internet):

```bash
auvalys --cek
```

Keluaran akhir `SEMUA BERES` menandakan pemeriksaan lulus. Baris `video` dapat
menampilkan `Windows ini tidak bisa menulis video` karena encoder video Windows
tidak tersedia di Linux; ini bukan kegagalan pemeriksaan.

Verifikasi checksum aset rilis:

```bash
sha256sum -c SHA256SUMS --ignore-missing
```

## Data dan Konfigurasi

- Data aplikasi: `AUVALYS_HOME` jika diset, atau
  `${XDG_DATA_HOME:-$HOME/.local/share}/auvalys` (berisi `data/`, `cache/`,
  `unduhan/`).
- Registry Windows disimulasikan sebagai file:
  `$XDG_CONFIG_HOME/auvalys/registry.db` atau `~/.config/auvalys/registry.db`
  (bisa diubah lewat `AUVALYS_REGISTRY`).
- IPC single-instance: `/tmp/auvalys-ipc-<uid>` (bisa diubah lewat `AUVALYS_TMP`).
- Variabel lingkungan launcher: `AUVALYS_HOME`, `AUVALYS_JAVA`, `AUVALYS_FFMPEG`,
  `AUVALYS_FFPROBE`.

Menghapus aplikasi tidak menghapus data pengguna. Untuk uninstall manual:
hapus folder instalasi, symlink launcher, desktop entry, ikon, lalu (opsional)
folder data dan konfigurasi di atas.

## Build dari Source

Prasyarat build:

- `gcc`, `javac` (17+), `python3`, `curl`, `unzip`, `tar`, `gzip`, `ar`
- `msitools` (`msiextract`)
- `ffmpeg` untuk menjalankan aplikasi

1. Letakkan installer Windows `Auvalys-Setup-1.0.2.msi` di root repo, atau set
   `AUVALYS_MSI=/path/ke/Auvalys-Setup-1.0.2.msi`. Jika sudah memiliki hasil
   ekstraksi `Auvalys/app`, set `AUVALYS_APP_DIR=/path/ke/Auvalys/app`.
2. Build dan kemas:

   ```bash
   ./scripts/build.sh
   ./scripts/package.sh
   ```

`build.sh` mengekstrak MSI, mengompilasi `native/win_shim.c`, mengunduh Skiko
Linux dan JRE 21 Temurin (di-cache di `build/dl/`), mengompilasi class Linux di
`linux/java/`, lalu mem-patch jar aplikasi/JNA lewat `scripts/patch_jar.py`.
Build berikutnya dapat berjalan offline selama cache tersedia.

`package.sh` menghasilkan:

- `dist/Auvalys-1.0.2-linux-x64.tar.gz`
- `dist/auvalys_1.0.2_amd64.deb`
- `dist/install.sh`
- `dist/SHA256SUMS`

Paket Arch dibangun dari `aur/auvalys-bin/PKGBUILD` menggunakan `makepkg`.
Jika `AUVALYS_ARCH_PKG=/path/ke/auvalys-bin-1.0.2-1-x86_64.pkg.tar.zst` diset
saat menjalankan `package.sh`, paket Arch tersebut ikut disalin ke `dist/` dan
dimasukkan ke `SHA256SUMS`.

## Struktur Proyek

```text
.
|-- auvalys.png              # Logo aplikasi dan ikon desktop
|-- native/
|   `-- win_shim.c           # Shim API Win32 untuk JNA
|-- linux/java/a/            # Class pengganti: decoder ffmpeg & trust store
|   |-- a.java               # Decoder streaming (v2 -> temp file -> ffmpeg)
|   |-- dec.java             # Decoder ffmpeg PCM 48 kHz stereo
|   |-- fz.java              # Trust store Linux (cacerts JRE)
|   `-- rt.java              # Factory decoder Linux
|-- aur/auvalys-bin/         # Resep paket AUR (PKGBUILD + .SRCINFO)
|-- scripts/
|   |-- build.sh             # Build bundle Linux dari MSI
|   |-- package.sh           # Membuat tarball, .deb, dan SHA256SUMS
|   |-- install.sh           # Installer curl pengguna lokal
|   |-- patch_jar.py         # Patch bytecode aplikasi & JNA
|   `-- install-desktop.sh   # Shortcut menu aplikasi
|-- README.md
`-- LICENSE
```

## Apa yang Diubah untuk Linux

- `native/win_shim.c`: implementasi API Win32 yang dipanggil JNA (event/handle,
  monitor, registry berbasis file, shell, dan penyimpanan kredensial lokal).
- `linux/java/a/{a,dec,rt}.java`: decoder audio memakai proses `ffmpeg` (PCM
  48 kHz stereo) menggantikan Media Foundation.
- `linux/java/a/fz.java`: trust store memakai `cacerts` JRE Linux.
- `scripts/patch_jar.py`: penyesuaian bytecode untuk calling convention JNA,
  ukuran `wchar_t`, jendela native WM-managed, dan penggantian class
  decoder/factory/trust store.

## Lisensi dan Kredit

- Port Linux: lisensi **MIT** — lihat [LICENSE](LICENSE).
- Aplikasi asli **Auvalys** untuk Android dan Windows dibuat oleh **DAPZ.DEV**;
  situs resmi: [auvalys.id](https://auvalys.id/). Lisensi aplikasi asli
  disertakan di `app/resources/LISENSI.txt` dalam paket.
- Unduh aplikasi resmi Auvalys (Android/Windows) hanya dari situs resmi DAPZ.DEV.
