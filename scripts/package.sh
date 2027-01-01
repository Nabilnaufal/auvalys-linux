#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="${AUVALYS_BUILD:-$ROOT/build}"
DIST="${AUVALYS_DIST:-$ROOT/dist}"
VERSION="1.0.2"
NAME="Auvalys-${VERSION}-linux-x64"
DEB_NAME="auvalys_${VERSION}_amd64"
TARBALL="$DIST/${NAME}.tar.gz"
DEB="$DIST/${DEB_NAME}.deb"

need() { command -v "$1" >/dev/null 2>&1 || { echo "error: butuh perintah '$1'" >&2; exit 1; }; }
for t in ar gzip md5sum tar; do need "$t"; done

"$ROOT/scripts/build.sh"
STAGE="$BUILD/$NAME"
[ -x "$STAGE/auvalys" ] || { echo "error: $STAGE belum ada" >&2; exit 1; }

rm -rf "$DIST"
mkdir -p "$DIST"

# Deterministic tarball: same inputs produce the same checksum.
tar -C "$BUILD" --sort=name --mtime='UTC 2026-01-01' \
    --owner=0 --group=0 --numeric-owner -cf - "$NAME" | gzip -9n > "$TARBALL"

WORK="$(mktemp -d "${TMPDIR:-/tmp}/auvalys-deb.XXXXXX")"
trap 'rm -rf "$WORK"' EXIT INT TERM

PKG="$WORK/pkg"
mkdir -p "$PKG/opt" "$PKG/usr/bin" "$PKG/usr/share/applications" \
    "$PKG/usr/share/icons/hicolor/256x256/apps" \
    "$PKG/usr/share/doc/auvalys" "$WORK/control"

cp -a "$STAGE" "$PKG/opt/auvalys"
rm -f "$PKG/opt/auvalys/install-desktop.sh"
ln -s /opt/auvalys/auvalys "$PKG/usr/bin/auvalys"
install -Dm644 "$STAGE/auvalys.png" \
    "$PKG/usr/share/icons/hicolor/256x256/apps/auvalys.png"
install -Dm644 "$ROOT/README.md" "$PKG/usr/share/doc/auvalys/README.md"
install -Dm644 "$ROOT/LICENSE" "$PKG/usr/share/doc/auvalys/copyright"

cat > "$PKG/usr/share/applications/auvalys.desktop" <<'EOF'
[Desktop Entry]
Type=Application
Name=Auvalys
Comment=Pemutar musik Auvalys untuk Linux
Exec=/usr/bin/auvalys %u
Icon=auvalys
Terminal=false
Categories=AudioVideo;Audio;Player;
MimeType=x-scheme-handler/auvalys;
StartupWMClass=com-auvalys-win-MainKt
EOF

INSTALLED_SIZE="$(du -sk "$PKG" | awk '{print $1}')"
cat > "$WORK/control/control" <<EOF
Package: auvalys
Version: ${VERSION}
Section: sound
Priority: optional
Architecture: amd64
Maintainer: Nabil <faqiharif4@gmail.com>
Installed-Size: ${INSTALLED_SIZE}
Depends: ffmpeg, xdg-utils, desktop-file-utils, hicolor-icon-theme, fontconfig, libfreetype6, libgl1, libwayland-client0, libx11-6, libxext6, libxi6, libxrender1, libxtst6, libasound2 | libasound2t64
Homepage: https://github.com/Nabilnaufal/auvalys-linux
Description: Port Linux tidak resmi Auvalys 1.0.2
 Port tidak resmi Auvalys 1.0.2 untuk Linux x64. Berjalan native memakai
 Compose Desktop, JRE 21 bundel, Skiko Linux, JNA Linux, dan decoder audio
 ffmpeg tanpa Wine atau Proton. Aplikasi asli untuk Android dan Windows
 dibuat oleh DAPZ.DEV (https://auvalys.id/).
EOF

( cd "$PKG" && find . -type f -printf '%P\0' | LC_ALL=C sort -z | \
    xargs -0 md5sum > "$WORK/control/md5sums" )
printf '2.0\n' > "$WORK/debian-binary"
tar -C "$WORK/control" --sort=name --mtime='UTC 2026-01-01' \
    --owner=0 --group=0 --numeric-owner -cf - . | gzip -9n > "$WORK/control.tar.gz"
tar -C "$PKG" --sort=name --mtime='UTC 2026-01-01' \
    --owner=0 --group=0 --numeric-owner -cf - . | gzip -9n > "$WORK/data.tar.gz"
( cd "$WORK" && ar rc "$DEB" debian-binary control.tar.gz data.tar.gz )

# Parse-check the Ar members; dpkg-deb is not available on every build host.
[ "$(ar t "$DEB" | tr '\n' ' ')" = "debian-binary control.tar.gz data.tar.gz " ] || {
    echo "error: struktur ar paket .deb tidak sesuai" >&2
    exit 1
}

install -Dm755 "$ROOT/scripts/install.sh" "$DIST/install.sh"
ASSETS=("${NAME}.tar.gz" "${DEB_NAME}.deb" "install.sh")
if [ -n "${AUVALYS_ARCH_PKG:-}" ]; then
    cp "$AUVALYS_ARCH_PKG" "$DIST/"
    ASSETS+=("$(basename "$AUVALYS_ARCH_PKG")")
fi
( cd "$DIST" && sha256sum "${ASSETS[@]}" > SHA256SUMS )
ls -lh "$DIST"
