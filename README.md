# Auvalys untuk Linux

Port Linux dari **Auvalys 1.0.2** (installer Windows `Auvalys-Setup-1.0.2.msi`).
Aplikasi asli tetap dipakai apa adanya; shim API Win32, decoder audio ffmpeg, dan
trust store Linux ditambahkan di sekelilingnya sehingga UI Compose Desktop berjalan
native di Linux.

## Download & pemakaian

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

4. Optional — buat shortcut di menu aplikasi:

   ```bash
   ./install-desktop.sh
   ```

5. Uji mandiri (18 pemeriksaan, butuh `ffmpeg` dan koneksi internet):

   ```bash
   ./auvalys --cek
   ```

## Kebutuhan

- Linux **x86_64** dengan sesi grafis X11 atau Wayland (AWT/XWayland).
- **Java 21 sudah dibundel** di dalam paket release (`jre/`), jadi tidak perlu Java
  sistem.
- **`ffmpeg` dan `ffprobe`** harus tersedia di `PATH` untuk memutar/mendekode audio
  (MP3, M4A/AAC, FLAC, Opus, WAV, dll).
  Contoh: `sudo pacman -S ffmpeg` (Arch) / `sudo apt install ffmpeg` (Debian/Ubuntu).
  Path custom bisa lewat env `AUVALYS_FFMPEG` dan `AUVALYS_FFPROBE`.
- Koneksi internet untuk fitur online (pencarian, streaming, unduh).

## Data & konfigurasi

- Data aplikasi: `AUVALYS_HOME` bila di-set, kalau tidak
  `${XDG_DATA_HOME:-$HOME/.local/share}/auvalys` (berisi `data/`, `cache/`, `unduhan/`).
- Registry Windows disimulasikan sebagai file:
  `$XDG_CONFIG_HOME/auvalys/registry.db` atau `~/.config/auvalys/registry.db`.
- Kunci single-instance/IPC: `/tmp/auvalys-ipc-<uid>` (`AUVALYS_TMP` untuk override).
- Semua opsi env launcher: `AUVALYS_HOME`, `AUVALYS_JAVA`, `AUVALYS_FFMPEG`,
  `AUVALYS_FFPROBE`.

## Build dari source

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

## Apa yang diubah untuk Linux

- `native/win_shim.c` — implementasi API Win32 yang dipanggil JNA (event/handle,
  monitor, registry berbasis file, DPAPI salinan lokal, shell, dll).
- `linux/java/a/{a,dec,rt}.java` — decoder audio memakai proses `ffmpeg` (PCM 48 kHz
  stereo) menggantikan Media Foundation.
- `linux/java/a/fz.java` — trust store memakai `cacerts` JRE Linux.
- `scripts/patch_jar.py` — patch kecil pada bytecode: calling convention JNA,
  ukuran `wchar_t`, dan penggantian class decoder/factory/trust store.

## Batasan yang diketahui

- Fitur khusus Windows yang belum berfungsi di Linux: pemutaran video
  (Media Foundation/D3D11), system tray/overlay/dynamic island, global hotkey,
  autostart registry (`mulai bersama Windows`), updater `msiexec`, dan dialog/fitur
  native Windows tertentu.
- Beberapa nilai Windows disimulasikan (mis. info monitor 1920x1080, DPAPI diganti
  salinan reversibel lokal). Ini cukup untuk UI dan fitur utama, bukan pengganti
  penuh integrasi Windows.
- Tidak ada installer otomatis; paket berupa arsip yang diekstrak lalu dijalankan.

## Lisensi

Aplikasi asli dan lisensinya disertakan di `app/resources/LISENSI.txt`.
