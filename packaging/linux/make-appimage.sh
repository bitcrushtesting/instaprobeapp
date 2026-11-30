#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2025-2026 Bitcrush QA FlexCo
#
# Build an AppImage from a configured and built CMake tree:
#
#   packaging/linux/make-appimage.sh <build-dir> [output-dir]
#
# `cmake --install` already bundles Qt (libraries, plugins, QML modules,
# qt.conf) via Qt's deployment API, so the AppDir only needs the AppImage
# entry points. appimagetool is downloaded if it is not on PATH.
set -euo pipefail

BUILD_DIR=$(realpath "${1:?usage: make-appimage.sh <build-dir> [output-dir]}")
OUT_DIR=$(realpath -m "${2:-$BUILD_DIR}")
ARCH=${ARCH:-$(uname -m)}
APPIMAGETOOL_URL=${APPIMAGETOOL_URL:-https://github.com/AppImage/AppImageKit/releases/download/13/appimagetool-${ARCH}.AppImage}

VERSION=$(sed -n 's/^CMAKE_PROJECT_VERSION:STATIC=//p' "$BUILD_DIR/CMakeCache.txt")
APPDIR="$BUILD_DIR/AppDir"
ID=com.bitcrushtesting.instaprobe

rm -rf "$APPDIR"
DESTDIR="$APPDIR" cmake --install "$BUILD_DIR" --prefix /usr

# AppImage entry points: desktop file, icon and AppRun at the AppDir root.
cp "$APPDIR/usr/share/applications/$ID.desktop" "$APPDIR/"
cp "$APPDIR/usr/share/icons/hicolor/256x256/apps/$ID.png" "$APPDIR/$ID.png"
ln -sf "$ID.png" "$APPDIR/.DirIcon"
cat > "$APPDIR/AppRun" <<'EOF'
#!/bin/sh
HERE=$(dirname "$(readlink -f "$0")")
exec "$HERE/usr/bin/instaprobe" "$@"
EOF
chmod +x "$APPDIR/AppRun"

TOOL=$(command -v appimagetool || true)
if [ -z "$TOOL" ]; then
    TOOL="$BUILD_DIR/appimagetool-$ARCH.AppImage"
    [ -x "$TOOL" ] || { curl -fsSL -o "$TOOL" "$APPIMAGETOOL_URL"; chmod +x "$TOOL"; }
fi

mkdir -p "$OUT_DIR"
OUTPUT="$OUT_DIR/Instaprobe-$VERSION-linux-$ARCH.AppImage"
# Extract-and-run: works in containers/CI without FUSE.
APPIMAGE_EXTRACT_AND_RUN=1 ARCH="$ARCH" "$TOOL" --no-appstream "$APPDIR" "$OUTPUT"
echo "Created $OUTPUT"
