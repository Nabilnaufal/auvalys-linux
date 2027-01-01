#!/bin/sh
set -eu
DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
APPS="${XDG_DATA_HOME:-$HOME/.local/share}/applications"
ICONS="${XDG_DATA_HOME:-$HOME/.local/share}/icons/hicolor/256x256/apps"
mkdir -p "$APPS" "$ICONS"
cp "$DIR/auvalys.png" "$ICONS/auvalys.png"
cat > "$APPS/auvalys.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=Auvalys
Comment=Pemutar musik Auvalys untuk Linux
Exec="$DIR/auvalys" %u
Icon=$ICONS/auvalys.png
Terminal=false
Categories=AudioVideo;Audio;Player;
MimeType=x-scheme-handler/auvalys;
StartupWMClass=com-auvalys-win-MainKt
EOF
update-desktop-database "$APPS" >/dev/null 2>&1 || true
xdg-mime default auvalys.desktop x-scheme-handler/auvalys >/dev/null 2>&1 || true
echo "Desktop entry terpasang: $APPS/auvalys.desktop"
echo "Jalankan lewat menu aplikasi, atau langsung: $DIR/auvalys"
