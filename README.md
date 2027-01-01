<h1 align="center">Auvalys For Linux</h1>

<p align="center">
  <img src="auvalys.png" alt="Auvalys" width="160">
</p>

<p align="center">
  Port Linux tidak resmi Auvalys 1.0.2 (Windows x64). Berjalan native dengan
  Compose Desktop, JRE 21, Skiko, JNA, shim Win32 Linux, dan <code>ffmpeg</code>;
  tanpa Wine atau Proton.
</p>

<p align="center">
  <a href="https://github.com/Nabilnaufal/auvalys-linux/releases/tag/v1.0.2">Release v1.0.2</a> ·
  <a href="LICENSE">Lisensi MIT</a> ·
  <a href="https://auvalys.id/">Situs resmi Auvalys</a>
</p>

> **Kredit:** Auvalys untuk Android dan Windows dibuat oleh **DAPZ.DEV** —
> [auvalys.id](https://auvalys.id/). Repo ini adalah port Linux tidak resmi dan
> tidak berafiliasi dengan DAPZ.DEV.

## Fitur

- UI Compose Desktop native Linux, dengan window manager mengelola jendela.
- Pencarian, streaming, unduh, playlist, login Google, dan pemutaran audio melalui
  `ffmpeg` (MP3, M4A/AAC, FLAC, Opus, OGG, WAV, WMA, dan MP4 audio).
- Dynamic Island di Hyprland/wlroots: frame asli Auvalys diteruskan ke overlay
  Wayland `wlr-layer-shell`, termasuk input pointer kembali ke aplikasi.
- Launcher `auvalys`, desktop entry, ikon, handler `auvalys://`, dan single-instance IPC.
- Pemeriksaan mandiri melalui `auvalys --cek`.

Paket rilis sudah membawa aplikasi, JRE 21, Skiko Linux, JNA Linux, shim, dan
client island. Java sistem tidak diperlukan.

## Tangkapan Layar

Tampilan Auvalys yang berjalan native di Linux. Klik gambar bersorotan untuk
membuka gambar tanpa sorotan.

### Beranda

[![Beranda Auvalys](docs/screenshots/beranda-sorotan.png)](docs/screenshots/beranda.png)

1. Sidebar navigasi.
2. Pencarian cepat (`Ctrl+K`).
3. Sapaan dan tombol putar cepat.
4. Bilah pemutar dan kontrol lagu aktif.

### Pencarian, Pustaka, Pemutar, dan Studio

![Pencarian Auvalys](docs/screenshots/pencarian.png)

![Pustaka Auvalys](docs/screenshots/pustaka.png)

[![Pemutar penuh Auvalys](docs/screenshots/pemutar-sorotan.png)](docs/screenshots/pemutar.png)

![Studio Auvalys](docs/screenshots/studio-sorotan.png)

### Tampilan dan Suara

[![Pengaturan tampilan Auvalys](docs/screenshots/tampilan-sorotan.png)](docs/screenshots/tampilan.png)

![Pengaturan suara Auvalys](docs/screenshots/suara.png)

## Kompatibilitas

| Fitur | Linux |
| --- | --- |
| Audio, pencarian, unduh, playlist, login Google | Berjalan; audio membutuhkan `ffmpeg` dan `ffprobe`. |
| Dynamic Island | Berjalan native pada Hyprland/wlroots yang menyediakan `wlr-layer-shell`. Tidak memakai Wine/Proton. |
| Video, klip/canvas video, ekspor MP4 | Tidak tersedia; jalur Media Foundation dan D3D11 Windows tidak diemulasikan. Sampul statis tetap berjalan. |
| Hotkey global dan tombol media | Tidak tersedia pada shim; shortcut aplikasi tetap bekerja saat jendela aktif. |
| Autostart dan update otomatis Windows | Tidak tersedia; update dilakukan lewat paket release. |
| Volume sistem Windows dan efek capture wallpaper/jendela | Tidak tersedia; volume internal Auvalys tetap berfungsi. |
| System tray | Bergantung pada tray XEmbed host dan XWayland. |

Dynamic Island memakai canvas koordinat monitor virtual 1920×1080 milik aplikasi.
Client Wayland memilih output utama yang berawal di `(0,0)`. Pada compositor yang
tidak menyediakan `wlr-layer-shell`, island tidak dapat ditampilkan, tetapi
jendela utama Auvalys tetap dapat digunakan.

> **Catatan keamanan:** penyimpanan login Linux tidak memakai DPAPI Windows.
> Token disimpan lokal tanpa enkripsi OS; lindungi direktori data pengguna.

## Kebutuhan

- Linux x86_64 dengan glibc dan sesi X11 atau Wayland/XWayland.
- `ffmpeg` dan `ffprobe` di `PATH`.
- `xdg-utils` untuk browser, folder, dan handler URI.
- Wayland compositor dengan `wlr-layer-shell` untuk Dynamic Island.

Contoh dependensi:

```bash
# Arch
sudo pacman -S ffmpeg xdg-utils wayland

# Debian/Ubuntu
sudo apt install ffmpeg xdg-utils libwayland-client0
```

## Instalasi

Semua aset dan `SHA256SUMS` tersedia di [Release v1.0.2](https://github.com/Nabilnaufal/auvalys-linux/releases/tag/v1.0.2).

### 1. Installer curl — semua distro glibc

Memasang untuk pengguna saat ini tanpa `sudo` di `~/.local/opt/auvalys` dan
`~/.local/bin/auvalys`. Data lama tidak disentuh, sehingga aman untuk upgrade.

```bash
curl -fsSL https://github.com/Nabilnaufal/auvalys-linux/releases/download/v1.0.2/install.sh | sh
auvalys --cek
```

Tambahkan `~/.local/bin` ke `PATH` jika perintah `auvalys` belum ditemukan.

### 2. Debian/Ubuntu — `.deb`

```bash
sha256sum -c SHA256SUMS --ignore-missing
sudo apt install ./auvalys_1.0.2_amd64.deb
xdg-mime default auvalys.desktop x-scheme-handler/auvalys
```

Paket memasang aplikasi di `/opt/auvalys` dan launcher di `/usr/bin/auvalys`.

### 3. Arch Linux — paket release

```bash
sha256sum -c SHA256SUMS --ignore-missing
sudo pacman -U ./auvalys-bin-1.0.2-1-x86_64.pkg.tar.zst
xdg-mime default auvalys.desktop x-scheme-handler/auvalys
```

Resep `aur/auvalys-bin/` tersedia untuk build lokal, tetapi **belum dipublikasikan
ke AUR**. Jangan menganggap `yay -S auvalys-bin` tersedia sebelum publikasi.

```bash
cd aur/auvalys-bin
makepkg -si
```

### 4. Arsip `.tar.gz` manual

```bash
sha256sum -c SHA256SUMS --ignore-missing
tar -xzf Auvalys-1.0.2-linux-x64.tar.gz
cd Auvalys-1.0.2-linux-x64
./auvalys
./install-desktop.sh   # opsional
```

Arsip bersifat relocatable. Jalankan ulang `install-desktop.sh` setelah folder
dipindahkan.

## Verifikasi

```bash
auvalys --cek
```

Keluaran akhir `SEMUA BERES` berarti seluruh pemeriksaan lulus. Pemeriksaan video
boleh melaporkan bahwa encoder Windows tidak tersedia di Linux.

## Data dan Konfigurasi

- Data: `AUVALYS_HOME`, atau `${XDG_DATA_HOME:-$HOME/.local/share}/auvalys`.
- Registry shim: `${XDG_CONFIG_HOME:-$HOME/.config}/auvalys/registry.db`.
- IPC: `/tmp/auvalys-ipc-<uid>` (dapat diubah dengan `AUVALYS_TMP`).
- Variabel launcher: `AUVALYS_HOME`, `AUVALYS_JAVA`, `AUVALYS_FFMPEG`,
  `AUVALYS_FFPROBE`.

Uninstall manual: hapus folder instalasi, launcher/symlink, desktop entry, ikon,
dan—jika diinginkan—folder data serta konfigurasi.

## Build dari Source

Prasyarat: `gcc`, `javac` 17+, `python3`, `curl`, `unzip`, `tar`, `gzip`, `ar`,
`msiextract` dari `msitools`, serta paket development `wayland-client` dan
`libX11`. X11 hanya dipakai untuk membaca posisi kursor global pada sesi
Wayland/XWayland agar Dynamic Island dapat mengikuti monitor aktif.

Letakkan `Auvalys-Setup-1.0.2.msi` di root repo, atau set `AUVALYS_MSI`. Jika
MSI sudah diekstrak, gunakan `AUVALYS_APP_DIR=/path/ke/Auvalys/app`.

```bash
./scripts/build.sh
./scripts/package.sh
```

`build.sh` mengompilasi `native/win_shim.c`, client island native Wayland,
decoder/trust store Linux, dan bundle relocatable. `package.sh` menghasilkan:

```text
dist/Auvalys-1.0.2-linux-x64.tar.gz
dist/auvalys_1.0.2_amd64.deb
dist/install.sh
dist/SHA256SUMS
```

Untuk memasukkan paket Arch yang sudah dibuat:

```bash
AUVALYS_ARCH_PKG=/path/ke/auvalys-bin-1.0.2-1-x86_64.pkg.tar.zst \
  ./scripts/package.sh
```

## Struktur Proyek

```text
native/
├── win_shim.c                         # API Win32, frame bridge, FIFO input
├── island.c                           # client Wayland wlr-layer-shell
├── island.h                           # protokol shared memory/event
└── wlr-layer-shell-unstable-v1-*.{h,c} # protokol vendored
linux/java/a/                          # decoder ffmpeg dan trust store Linux
aur/auvalys-bin/                       # PKGBUILD dan .SRCINFO
scripts/                               # build, package, install, patch bytecode
docs/screenshots/                      # aset tangkapan layar README
```

## Lisensi dan Kredit

- Port Linux ini berlisensi **MIT** — lihat [LICENSE](LICENSE).
- Aplikasi asli Auvalys untuk Android dan Windows dibuat oleh **DAPZ.DEV**;
  situs resmi: [auvalys.id](https://auvalys.id/).
- Lisensi aplikasi asli disertakan di `app/resources/LISENSI.txt` dalam paket.
