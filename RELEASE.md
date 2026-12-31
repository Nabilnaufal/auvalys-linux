# Auvalys 1.0.2 — Linux x64

Port tidak resmi Auvalys 1.0.2 dari Windows ke Linux. Berjalan native dengan
Compose Desktop, JRE 21 bundel, Skiko Linux, JNA Linux, dan decoder audio `ffmpeg` —
tanpa Wine atau Proton.

> **Kredit:** Aplikasi asli **Auvalys** untuk **Android** dan **Windows** dibuat oleh
> **DAPZ.DEV** — situs resmi: [auvalys.id](https://auvalys.id/). Repo dan rilis ini
> adalah port Linux tidak resmi dan tidak berafiliasi dengan DAPZ.DEV.

## Aset Release

- `Auvalys-1.0.2-linux-x64.tar.gz` — paket siap pakai (aplikasi + JRE 21 + native libs).
- `SHA256SUMS` — checksum SHA-256 arsip.

## Cara Download & Pakai

1. Download `Auvalys-1.0.2-linux-x64.tar.gz` dan `SHA256SUMS`.
2. Ekstrak dan jalankan:

   ```bash
   tar -xzf Auvalys-1.0.2-linux-x64.tar.gz
   cd Auvalys-1.0.2-linux-x64
   ./auvalys
   ```

3. Opsional — pasang shortcut menu aplikasi:

   ```bash
   ./install-desktop.sh
   ```

4. Uji mandiri (18 pemeriksaan, butuh `ffmpeg` dan internet):

   ```bash
   ./auvalys --cek
   ```

## Kebutuhan

- Linux x86_64 dengan sesi grafis X11 atau Wayland (AWT/XWayland).
- `ffmpeg` dan `ffprobe` tersedia di `PATH` (mis. `sudo pacman -S ffmpeg` atau
  `sudo apt install ffmpeg`).
- Koneksi internet untuk fitur online (pencarian, streaming, unduh).
- Java 21 sudah dibundel di dalam arsip, tidak perlu install Java sistem.

## Catatan Rilis

- UI Compose Desktop tampil dan berinteraksi normal di Linux.
- Pencarian, streaming, unduh, dan pemutaran audio (MP3, M4A/AAC, FLAC, Opus, WAV)
  berjalan; decode audio menggunakan `ffmpeg`.
- Trust store TLS memakai `cacerts` JRE Linux.
- Belum didukung: pemutaran video (Media Foundation/D3D11), system tray/overlay,
  global hotkey, autostart registry, dan updater `msiexec`.

Detail lengkap ada di `README.md` dalam arsip dan di repository.
