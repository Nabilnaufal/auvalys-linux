# Auvalys 1.0.2 — Linux x64

Port Linux dari Auvalys 1.0.2 (Windows). Berjalan native dengan Compose Desktop,
memakai JRE 21 bundel, Skiko Linux, JNA Linux, dan decoder audio `ffmpeg`.

## Aset release

- `Auvalys-1.0.2-linux-x64.tar.gz` — paket siap pakai (aplikasi + JRE 21).
- `SHA256SUMS` — checksum SHA-256 arsip.

## Cara download & pakai

1. Download kedua aset dari halaman release.
2. Ekstrak dan jalankan:

   ```bash
   tar -xzf Auvalys-1.0.2-linux-x64.tar.gz
   cd Auvalys-1.0.2-linux-x64
   ./auvalys
   ```

3. Opsional: `./install-desktop.sh` untuk menambah shortcut di menu aplikasi.
4. Uji mandiri: `./auvalys --cek`.

Prasyarat: Linux x86_64 dengan X11/Wayland dan `ffmpeg`/`ffprobe` di `PATH`.
Detail lengkap ada di `README.md` dalam arsip.

## Catatan rilis

- UI Compose Desktop tampil dan berinteraksi normal di Linux.
- Pencarian, streaming, unduh, dan pemutaran audio (MP3/AAC/FLAC/Opus/WAV) berjalan;
  decode audio menggunakan `ffmpeg`.
- Trust store TLS memakai `cacerts` JRE Linux.
- Belum didukung: pemutaran video (Media Foundation/D3D11), system tray/overlay,
  global hotkey, autostart registry, updater `msiexec`.

## Upload release (dari mesin build, tidak dilakukan otomatis)

```bash
./scripts/package.sh
gh release create v1.0.2 \
  dist/Auvalys-1.0.2-linux-x64.tar.gz \
  dist/SHA256SUMS \
  --title "Auvalys 1.0.2 Linux x64" \
  --notes-file RELEASE.md
```
