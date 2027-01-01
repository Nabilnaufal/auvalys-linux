#!/bin/sh
set -eu

VERSION="${AUVALYS_VERSION:-1.0.2}"
REPO="Nabilnaufal/auvalys-linux"
ARCHIVE="Auvalys-${VERSION}-linux-x64.tar.gz"
BUNDLE="Auvalys-${VERSION}-linux-x64"
BASE_URL="https://github.com/${REPO}/releases/download/v${VERSION}"
INSTALL_DIR="${AUVALYS_INSTALL_DIR:-$HOME/.local/opt/auvalys}"
BIN_DIR="${AUVALYS_BIN_DIR:-$HOME/.local/bin}"

die() {
    echo "error: $*" >&2
    exit 1
}

for tool in curl tar sha256sum; do
    command -v "$tool" >/dev/null 2>&1 || {
        if [ "$tool" = "sha256sum" ] && command -v shasum >/dev/null 2>&1; then
            continue
        fi
        die "butuh perintah '$tool'"
    }
done

TMP="$(mktemp -d "${TMPDIR:-/tmp}/auvalys-install.XXXXXX")"
trap 'rm -rf "$TMP"' EXIT INT TERM

echo "Mengunduh Auvalys ${VERSION}..."
curl -fsSL --retry 3 -o "$TMP/$ARCHIVE" "$BASE_URL/$ARCHIVE"
curl -fsSL --retry 3 -o "$TMP/SHA256SUMS" "$BASE_URL/SHA256SUMS"

line="$(grep "  ${ARCHIVE}\$" "$TMP/SHA256SUMS" || true)"
[ -n "$line" ] || die "checksum untuk $ARCHIVE tidak ditemukan di SHA256SUMS"
printf '%s\n' "$line" > "$TMP/expected.sha"
if command -v sha256sum >/dev/null 2>&1; then
    ( cd "$TMP" && sha256sum -c expected.sha )
else
    ( cd "$TMP" && shasum -a 256 -c expected.sha )
fi

mkdir -p "$TMP/extract"
tar -xzf "$TMP/$ARCHIVE" -C "$TMP/extract"
SRC="$TMP/extract/$BUNDLE"
[ -x "$SRC/auvalys" ] || die "arsip tidak berisi launcher auvalys"
[ -f "$SRC/lib/libauvalys-shim.so" ] || die "arsip tidak berisi native shim"

PARENT="$(dirname "$INSTALL_DIR")"
mkdir -p "$PARENT" "$BIN_DIR"
STAGE="$PARENT/.auvalys-new.$$"
BACKUP="$PARENT/.auvalys-old.$$"
rm -rf "$STAGE" "$BACKUP"
cp -a "$SRC" "$STAGE"

if [ -e "$INSTALL_DIR" ] || [ -L "$INSTALL_DIR" ]; then
    mv "$INSTALL_DIR" "$BACKUP"
fi
if ! mv "$STAGE" "$INSTALL_DIR"; then
    [ ! -e "$BACKUP" ] || mv "$BACKUP" "$INSTALL_DIR"
    die "gagal memasang ke $INSTALL_DIR"
fi
ln -sfn "$INSTALL_DIR/auvalys" "$BIN_DIR/auvalys"
"$INSTALL_DIR/install-desktop.sh"
rm -rf "$BACKUP"

if ! command -v ffmpeg >/dev/null 2>&1 || ! command -v ffprobe >/dev/null 2>&1; then
    echo "peringatan: ffmpeg/ffprobe belum ada di PATH; pemutaran audio membutuhkannya." >&2
fi

case ":${PATH:-}:" in
    *":$BIN_DIR:"*) ;;
    *) echo "Catatan: tambahkan $BIN_DIR ke PATH agar perintah 'auvalys' bisa dipanggil langsung." ;;
esac

echo "Auvalys ${VERSION} terpasang di $INSTALL_DIR"
echo "Jalankan: auvalys"
echo "Uji mandiri: auvalys --cek"
