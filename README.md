# Auvalys untuk Linux

<p align="center">
  <img src="auvalys.png" alt="Auvalys" width="180">
</p>

<p align="center">
  Port tidak resmi Auvalys 1.0.2 dari Windows ke Linux — berjalan native dengan Compose Desktop, JRE 21, Skiko Linux, JNA Linux, dan decoder audio ffmpeg.
  <br>
  Aplikasi asli untuk Android &amp; Windows dibuat oleh <a href="https://auvalys.id/">DAPZ.DEV</a>.
</p>

<p align="center">
  <a href="https://www.kernel.org/"><img alt="Linux" src="https://img.shields.io/badge/OS-Linux_x64-1F2937?style=for-the-badge&logo=linux&logoColor=white"></a>
  <a href="https://adoptium.net/"><img alt="Java 21" src="https://img.shields.io/badge/Runtime-Java_21-ED8B00?style=for-the-badge&logo=openjdk&logoColor=white"></a>
  <a href="https://www.jetbrains.com/lp/compose-multiplatform/"><img alt="Compose Desktop" src="https://img.shields.io/badge/UI-Compose_Desktop-4285F4?style=for-the-badge&logo=kotlin&logoColor=white"></a>
  <a href="https://ffmpeg.org/"><img alt="ffmpeg" src="https://img.shields.io/badge/Audio-ffmpeg-007808?style=for-the-badge&logo=ffmpeg&logoColor=white"></a>
  <a href="https://auvalys.id/"><img alt="Website" src="https://img.shields.io/badge/Website-auvalys.id-0EA5E9?style=for-the-badge&logo=googlechrome&logoColor=white"></a>
  <a href="https://github.com/Nabilnaufal/auvalys-linux/releases/latest"><img alt="Release" src="https://img.shields.io/github/v/release/Nabilnaufal/auvalys-linux?style=for-the-badge&label=Release&color=E11D48"></a>
  <a href="LICENSE"><img alt="License" src="https://img.shields.io/github/license/Nabilnaufal/auvalys-linux?style=for-the-badge&label=License&color=22C55E"></a>
</p>

## Overview

Repo ini berisi port Linux dari **Auvalys 1.0.2** (installer Windows `Auvalys-Setup-1.0.2.msi`).
Aplikasi asli tetap dipakai apa adanya; shim API Win32, decoder audio ffmpeg, dan
trust store Linux ditambahkan di sekelilingnya sehingga UI Compose Desktop berjalan
native di Linux tanpa Wine atau Proton.

## Kredit & Tautan Resmi

- **Auvalys** untuk **Android** dan **Windows** dibuat dan dikembangkan oleh **DAPZ.DEV**.
- Situs resmi Auvalys: **[auvalys.id](https://auvalys.id/)**
- Unduh aplikasi resmi Auvalys (Android & Windows) hanya dari situs resminya.
- Repo ini adalah port tidak resmi untuk Linux dan tidak berafiliasi dengan DAPZ.DEV.

## Fitur Utama

- UI Compose Desktop berjalan native di X11/Wayland (lewat AWT/XWayland).
- Pencarian, streaming, unduh, dan pemutaran audio (MP3, M4A/AAC, FLAC, Opus, WAV, dll).
- Decode audio memakai `ffmpeg`/`ffprobe`; JRE 21 sudah dibundel di paket rilis.
- Shim API Win32 dalam C (`native/win_shim.c`) untuk event, monitor, registry, shell,
  dan DPAPI.
- Trust store TLS memakai `cacerts` JRE Linux.
- Uji mandiri 18 pemeriksaan lewat `./auvalys --cek`.

## Logo & Teknologi

| Komponen | Peran | Link |
| --- | --- | --- |
| Auvalys 1.0.2 | Aplikasi sumber (Windows MSI) buatan DAPZ.DEV | [auvalys.id](https://auvalys.id/) |
| Compose Desktop | Framework UI aplikasi | [JetBrains Compose](https://www.jetbrains.com/lp/compose-multiplatform/) |
| Java 21 (Temurin) | Runtime aplikasi | [Adoptium](https://adoptium.net/) |
| Skiko Linux | Backend grafis Compose | [Skiko](https://github.com/JetBrains/skiko) |
| JNA Linux | Jembatan Java ke library native | [JNA](https://github.com/java-native-access/jna) |
| ffmpeg | Decoder audio pengganti Media Foundation | [ffmpeg.org](https://ffmpeg.org/) |
| Win32 shim | Implementasi API Windows di Linux | [native/win_shim.c](native/win_shim.c) |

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
|   |-- package.sh           # Membuat tarball rilis + SHA256SUMS
|   |-- patch_jar.py         # Patch bytecode aplikasi & JNA
|   `-- install-desktop.sh   # Shortcut menu aplikasi
|-- README.md
`-- RELEASE.md               # Catatan dan panduan upload release
```

## Kebutuhan

- Linux **x86_64** dengan sesi grafis X11 atau Wayland (AWT/XWayland).
- **Java 21 sudah dibundel** di paket release (`jre/`), tidak perlu Java sistem.
- **`ffmpeg` dan `ffprobe`** harus tersedia di `PATH` untuk memutar/mendekode audio.
  Contoh: `sudo pacman -S ffmpeg` (Arch) / `sudo apt install ffmpeg` (Debian/Ubuntu).
  Path custom bisa lewat env `AUVALYS_FFMPEG` dan `AUVALYS_FFPROBE`.
- Koneksi internet untuk fitur online (pencarian, streaming, unduh).

## Download & Pemakaian

1. Buka halaman release:
   <https://github.com/Nabilnaufal/auvalys-linux/releases>
2. Download `Auvalys-1.0.2-linux-x64.tar.gz` dari release terbaru
   (opsional: cocokkan dengan `SHA256SUMS`).
3. Ekstrak dan jalankan:

   ```bash
   tar -xzf Auvalys-1.0.2-linux-x64.tar.gz
   cd Auvalys-1.0.2-linux-x64
   ./auvalys
   ```

4. Opsional — buat shortcut di menu aplikasi:

   ```bash
   ./install-desktop.sh
   ```

5. Uji mandiri (18 pemeriksaan, butuh `ffmpeg` dan koneksi internet):

   ```bash
   ./auvalys --cek
   ```

### Arch Linux / Turunan Arch (AUR)

Pengguna Arch Linux dan turunannya bisa memasang paket AUR `auvalys-bin`:

```bash
yay -S auvalys-bin
# atau
paru -S auvalys-bin
```

Paket sudah membawa JRE 21, ikon, shortcut menu aplikasi, dan handler URI
`auvalys://` untuk login Google. Dependensi seperti `ffmpeg` dan `xdg-utils`
dipasang otomatis. Jika ingin membangun dari resep di repo:

```bash
git clone https://github.com/Nabilnaufal/auvalys-linux.git
cd auvalys-linux/aur/auvalys-bin
makepkg -si
```

Lalu jalankan `auvalys --cek` untuk memeriksa instalasi.

## Build dari Source

Prasyarat build: `gcc`, `javac` (17+), `python3`, `curl`, `unzip`, `tar`, `msitools`
(`msiextract`), dan `ffmpeg` untuk menjalankan aplikasi.

1. Letakkan installer Windows `Auvalys-Setup-1.0.2.msi` di root repo
   (atau set `AUVALYS_MSI=/path/ke/Auvalys-Setup-1.0.2.msi`).
   Bila sudah punya hasil ekstraksi `Auvalys/app`, bisa pakai
   `AUVALYS_APP_DIR=/path/ke/Auvalys/app`.
2. Jalankan:

   ```bash
   ./scripts/build.sh      # hasil: build/Auvalys-1.0.2-linux-x64/
   ./scripts/package.sh    # membuat dist/Auvalys-1.0.2-linux-x64.tar.gz + SHA256SUMS
   ```

`build.sh` akan mengekstrak MSI, mengompilasi `native/win_shim.c` menjadi library
shim, mengunduh Skiko Linux + JRE 21 Temurin (di-cache di `build/dl/`), mengompilasi
class Linux di `linux/java/`, dan mem-patch jar aplikasi/JNA lewat
`scripts/patch_jar.py`. Build bersifat offline-friendly setelah cache pertama terisi.

## Data & Konfigurasi

- Data aplikasi: `AUVALYS_HOME` bila di-set, kalau tidak
  `${XDG_DATA_HOME:-$HOME/.local/share}/auvalys` (berisi `data/`, `cache/`, `unduhan/`).
- Registry Windows disimulasikan sebagai file:
  `$XDG_CONFIG_HOME/auvalys/registry.db` atau `~/.config/auvalys/registry.db`.
- Kunci single-instance/IPC: `/tmp/auvalys-ipc-<uid>` (`AUVALYS_TMP` untuk override).
- Opsi env launcher: `AUVALYS_HOME`, `AUVALYS_JAVA`, `AUVALYS_FFMPEG`, `AUVALYS_FFPROBE`.

## Apa yang Diubah untuk Linux

- `native/win_shim.c` — implementasi API Win32 yang dipanggil JNA (event/handle,
  monitor, registry berbasis file, DPAPI salinan lokal, shell, dll).
- `linux/java/a/{a,dec,rt}.java` — decoder audio memakai proses `ffmpeg` (PCM 48 kHz
  stereo) menggantikan Media Foundation.
- `linux/java/a/fz.java` — trust store memakai `cacerts` JRE Linux.
- `scripts/patch_jar.py` — patch kecil pada bytecode: calling convention JNA,
  ukuran `wchar_t`, dan penggantian class decoder/factory/trust store.

## Batasan yang Diketahui

- Fitur khusus Windows yang belum berfungsi di Linux: pemutaran video
  (Media Foundation/D3D11), system tray/overlay/dynamic island, global hotkey,
  autostart registry (`mulai bersama Windows`), updater `msiexec`, dan dialog/fitur
  native Windows tertentu.
- Beberapa nilai Windows disimulasikan (mis. info monitor 1920x1080, DPAPI diganti
  salinan reversibel lokal). Ini cukup untuk UI dan fitur utama, bukan pengganti
  penuh integrasi Windows.
- Tidak ada installer otomatis; paket berupa arsip yang diekstrak lalu dijalankan.

## Lisensi

MIT — lihat [LICENSE](LICENSE). Aplikasi asli dan lisensinya disertakan di
`app/resources/LISENSI.txt`.
