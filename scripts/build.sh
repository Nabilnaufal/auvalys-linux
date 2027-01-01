#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="${AUVALYS_BUILD:-$ROOT/build}"
MSI="${AUVALYS_MSI:-$ROOT/Auvalys-Setup-1.0.2.msi}"
VERSION="1.0.2"
SKIKO_VERSION="0.156.1"
SKIKO_URL="https://repo1.maven.org/maven2/org/jetbrains/skiko/skiko-awt-runtime-linux-x64/${SKIKO_VERSION}/skiko-awt-runtime-linux-x64-${SKIKO_VERSION}.jar"
JRE_URL="https://api.adoptium.net/v3/binary/latest/21/ga/linux/x64/jre/hotspot/normal/eclipse"
LIBS="kernel32 user32 gdi32 dwmapi shell32 ole32 ntdll advapi32 crypt32 version shcore mfplat mfreadwrite d3d11"

die() { echo "error: $*" >&2; exit 1; }
need() { command -v "$1" >/dev/null 2>&1 || die "butuh perintah '$1'"; }

for t in gcc javac python3 curl unzip tar; do need "$t"; done

mkdir -p "$BUILD/dl"

# 1. Extract the Windows installer (or reuse an already extracted app dir).
if [ -n "${AUVALYS_APP_DIR:-}" ]; then
    SRC_APP="$AUVALYS_APP_DIR"
elif [ -f "$BUILD/msi/Auvalys/app/auvalys.jar" ]; then
    SRC_APP="$BUILD/msi/Auvalys/app"
else
    need msiextract
    [ -f "$MSI" ] || die "MSI tidak ditemukan: $MSI (letakkan di root repo atau set AUVALYS_MSI)"
    rm -rf "$BUILD/msi"
    msiextract -C "$BUILD/msi" "$MSI"
    SRC_APP="$BUILD/msi/Auvalys/app"
fi
[ -f "$SRC_APP/auvalys.jar" ] || die "auvalys.jar tidak ditemukan di $SRC_APP"

# 2. Copy the app and drop Windows-only native bits / startup cache.
rm -rf "$BUILD/app"
cp -a "$SRC_APP" "$BUILD/app"
rm -f "$BUILD/app/skiko-windows-x64.dll" \
      "$BUILD/app/skiko-windows-x64.dll.sha256" \
      "$BUILD/app/auvalys.jsa" \
      "$BUILD/app/Auvalys.cfg" \
      "$BUILD/app/.package" \
      "$BUILD/app/resources/jnidispatch.dll"

# 3. Linux natives: Skiko, JNA, and our Win32 shim libraries.
rm -rf "$BUILD/lib"
mkdir -p "$BUILD/lib"
SKIKO_JAR="$BUILD/dl/skiko-awt-runtime-linux-x64-${SKIKO_VERSION}.jar"
if [ ! -f "$SKIKO_JAR" ]; then
    curl -fsSL -o "$SKIKO_JAR" "$SKIKO_URL"
fi
unzip -qo "$SKIKO_JAR" libskiko-linux-x64.so libskiko-linux-x64.so.sha256 -d "$BUILD/lib"

JNA_JAR="$(find "$BUILD/app" -maxdepth 1 -name 'jna-*.jar' | head -n 1)"
[ -n "$JNA_JAR" ] || die "JNA jar tidak ditemukan"
unzip -qo "$JNA_JAR" com/sun/jna/linux-x86-64/libjnidispatch.so -d "$BUILD/jnatmp"
cp "$BUILD/jnatmp/com/sun/jna/linux-x86-64/libjnidispatch.so" "$BUILD/lib/libjnidispatch.so"
rm -rf "$BUILD/jnatmp"

gcc -shared -fPIC -O2 -w -o "$BUILD/lib/libauvalys-shim.so" "$ROOT/native/win_shim.c" -lpthread -ldl
for lib in $LIBS; do
    ln -sf libauvalys-shim.so "$BUILD/lib/lib${lib}.so"
done
gcc -O2 -Wall -Wextra -I"$ROOT/native" -o "$BUILD/lib/auvalys-island" \
    "$ROOT/native/island.c" "$ROOT/native/wlr-layer-shell-unstable-v1-protocol.c" \
    -lwayland-client -lX11

# 4. Java 21 runtime (bundled in the release).
if [ ! -x "$BUILD/jre/bin/java" ]; then
    rm -rf "$BUILD/jre"
    mkdir -p "$BUILD/jre"
    JRE_TAR="${AUVALYS_JRE_TARBALL:-$BUILD/dl/jre21.tar.gz}"
    if [ ! -f "$JRE_TAR" ]; then
        curl -fsSL -o "$JRE_TAR" "$JRE_URL"
    fi
    tar -xzf "$JRE_TAR" -C "$BUILD/jre" --strip-components=1
fi
[ -x "$BUILD/jre/bin/java" ] || die "JRE 21 gagal disiapkan"

# 5. Compile Linux replacement classes and patch the jars.
rm -rf "$BUILD/classes"
mkdir -p "$BUILD/classes"
javac -cp "$BUILD/app/*" -d "$BUILD/classes" \
    "$ROOT/linux/java/a/a.java" \
    "$ROOT/linux/java/a/dec.java" \
    "$ROOT/linux/java/a/rt.java" \
    "$ROOT/linux/java/a/fz.java"
python3 "$ROOT/scripts/patch_jar.py" "$BUILD/app" "$BUILD/classes"

# 6. Assemble a relocatable bundle.
STAGE="$BUILD/Auvalys-${VERSION}-linux-x64"
rm -rf "$STAGE"
mkdir -p "$STAGE"
cp -a "$BUILD/app" "$STAGE/app"
cp -a "$BUILD/lib" "$BUILD/jre" "$STAGE/"
cp "$ROOT/auvalys.png" "$STAGE/auvalys.png"

cat > "$STAGE/auvalys" <<'LAUNCHER'
#!/bin/sh
set -eu
SELF=$0
while [ -L "$SELF" ]; do
    LINK=$(readlink "$SELF")
    case $LINK in /*) SELF=$LINK ;; *) SELF=$(dirname -- "$SELF")/$LINK ;; esac
done
DIR=$(CDPATH= cd -- "$(dirname -- "$SELF")" && pwd)
APP="$DIR/app"
LIB="$DIR/lib"
if [ -n "${AUVALYS_HOME:-}" ]; then
    DATA="$AUVALYS_HOME"
else
    DATA="${XDG_DATA_HOME:-$HOME/.local/share}/auvalys"
fi
mkdir -p "$DATA"
if [ -x "$DIR/jre/bin/java" ]; then
    JAVA="$DIR/jre/bin/java"
else
    JAVA="${AUVALYS_JAVA:-java}"
fi
export AUVALYS_ISLAND="$LIB/auvalys-island"
exec "$JAVA" \
    -Dskiko.library.path="$LIB" \
    -Djna.boot.library.path="$LIB" \
    -Djna.nounpack=true \
    -Djna.nosys=true \
    -Djna.library.path="$LIB" \
    -Dcompose.application.resources.dir="$APP/resources" \
    -Dauvalys.home="$DATA" \
    -cp "$APP/*" com.auvalys.win.MainKt "$@"
LAUNCHER
chmod +x "$STAGE/auvalys"

cp "$ROOT/scripts/install-desktop.sh" "$STAGE/install-desktop.sh"
chmod +x "$STAGE/install-desktop.sh"
cp "$ROOT/README.md" "$STAGE/README.md"
cp "$ROOT/LICENSE" "$STAGE/LICENSE"

echo "Build selesai: $STAGE"
echo "Jalankan: $STAGE/auvalys"
