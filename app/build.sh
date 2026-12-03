#!/usr/bin/env bash
# Build the Gold Input app and package it as out/GoldInput-vXX.YY.pkg (title GINP00001), with the
# converter (payload/goldinput.bin), the art (assets/, from tools/make_assets.py) and the fonts. Run in WSL.
#   GI_APP_VERSION=00.07 app/build.sh [clean]
# Then: ~/ps4-kit/scripts/upload.sh out/GoldInput-vXX.YY.pkg <console-ip>
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(dirname "$HERE")"
source "$HOME/ps4-kit/toolchain/env.sh"
VERSION="${GI_APP_VERSION:-00.10}"
B="$PSB/build/gi-app"
[ "${1:-}" = clean ] && rm -rf "$B"
export PATH="$PSB/host-tools/bin:$PATH"
need cmake ninja

ps4_cmake -S "$HERE" -B "$B" -G Ninja -DGI_APP_VERSION="$VERSION" > "$PSB/logs/gi-app-configure.log" \
    || { tail -30 "$PSB/logs/gi-app-configure.log"; exit 1; }
ninja -C "$B" -j"$JOBS" > "$PSB/logs/gi-app-build.log" 2>&1 \
    || { grep -E "error|undefined" "$PSB/logs/gi-app-build.log" | head -40; exit 1; }

STAGE="$B/stage"
rm -rf "$STAGE"
mkdir -p "$STAGE/sce_sys"
cp "$B/gi_app_eboot/eboot.bin" "$STAGE/eboot.bin"
cp "$HERE/sce_sys/icon0.png" "$STAGE/sce_sys/"
cp -r "$HERE/assets" "$STAGE/assets"
cp "$ROOT/payload/goldinput.bin" "$STAGE/goldinput.bin"
PKG="$(NO_RIGHT_SPRX=1 bash "$PS4_KIT/scripts/make-pkg.sh" "$STAGE" GINP00001 "Gold Input" "$VERSION" GOLDINPUT0000001 "$PSB/out" | tail -1)"
mkdir -p "$ROOT/out"
NAME="GoldInput-v$VERSION.pkg"
cp "$PKG" "$ROOT/out/$NAME"
mkdir -p "$PSB/oelf"
cp "$B/gi_app_eboot/gi_app.oelf" "$PSB/oelf/gi-app-v$VERSION.oelf" 2>/dev/null || true
ls -la "$ROOT/out/$NAME"
