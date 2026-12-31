#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="${AUVALYS_BUILD:-$ROOT/build}"
VERSION="1.0.2"
NAME="Auvalys-${VERSION}-linux-x64"

"$ROOT/scripts/build.sh"
[ -d "$BUILD/$NAME" ] || { echo "error: $BUILD/$NAME belum ada" >&2; exit 1; }

mkdir -p "$ROOT/dist"
TAR="$ROOT/dist/${NAME}.tar.gz"
tar -C "$BUILD" -czf "$TAR" "$NAME"
( cd "$ROOT/dist" && sha256sum "${NAME}.tar.gz" > SHA256SUMS )
ls -lh "$TAR" "$ROOT/dist/SHA256SUMS"
