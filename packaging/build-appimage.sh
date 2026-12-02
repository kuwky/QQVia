#!/bin/sh
# Build a self-contained QQVia AppImage.
# SPDX-License-Identifier: MIT
#
# Usage:
#   ./packaging/build-appimage.sh
#
# Environment:
#   CMAKE            cmake executable            (default: cmake)
#   CMAKE_PREFIX_PATH Qt/CMake prefix             (optional)
#   QMAKE            qmake executable             (default: qmake6, qmake)
#   BUILD_DIR        build directory             (default: build-appimage)
#   OUTPUT_DIR       output directory            (default: dist)
#   JOBS             parallel build jobs         (default: nproc)
#
# The script downloads linuxdeploy and its Qt plugin on first use and stores
# them in .appimage-tools/. It does not install anything system-wide.

set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$ROOT"

VERSION=$(sed -n 's/^project(QQVia VERSION \([0-9][0-9.]*\).*/\1/p' CMakeLists.txt | head -n 1)
VERSION=${VERSION:-0.1.0}

CMAKE=${CMAKE:-cmake}
BUILD_DIR=${BUILD_DIR:-build-appimage}
OUTPUT_DIR=${OUTPUT_DIR:-dist}
JOBS=${JOBS:-$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)}
TOOLS_DIR="$ROOT/.appimage-tools"
APPDIR="$ROOT/$BUILD_DIR/AppDir"

say() { printf '%s\n' "==> $*"; }
die() { printf 'error: %s\n' "$*" >&2; exit 1; }

command -v "$CMAKE" >/dev/null 2>&1 || die "cmake was not found; install CMake 3.21+"

if [ -z "${QMAKE:-}" ]; then
    for candidate in qmake6 qmake; do
        if command -v "$candidate" >/dev/null 2>&1; then
            QMAKE=$candidate
            break
        fi
    done
fi
if [ -z "${QMAKE:-}" ] && command -v qtpaths6 >/dev/null 2>&1; then
    qt_bin=$(qtpaths6 --query QT_INSTALL_BINS 2>/dev/null || true)
    if [ -n "$qt_bin" ] && [ -x "$qt_bin/qmake" ]; then
        QMAKE="$qt_bin/qmake"
    fi
fi
[ -n "${QMAKE:-}" ] || die "qmake6/qmake was not found. Install the Qt 6 development package or set QMAKE=/path/to/qmake"
export QMAKE

say "Configuring a release build"
# shellcheck disable=SC2086
"$CMAKE" -S . -B "$BUILD_DIR" \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX=/usr \
    ${CMAKE_PREFIX_PATH:+-DCMAKE_PREFIX_PATH="$CMAKE_PREFIX_PATH"} \
    ${EXTRA_CMAKE_ARGS:-}

say "Building QQVia"
"$CMAKE" --build "$BUILD_DIR" -j"$JOBS"

say "Installing into the AppDir"
rm -rf "$APPDIR"
DESTDIR="$APPDIR" "$CMAKE" --install "$BUILD_DIR" --prefix /usr

DESKTOP_FILE="$ROOT/packaging/org.qqvia.QQVia.desktop"
ICON_FILE="$ROOT/data/qqvia.png"
[ -f "$APPDIR/usr/bin/qqvia" ] || die "the build did not produce usr/bin/qqvia"
[ -f "$DESKTOP_FILE" ] || die "missing desktop entry: $DESKTOP_FILE"
[ -f "$ICON_FILE" ] || die "missing icon: $ICON_FILE"

mkdir -p "$TOOLS_DIR" "$OUTPUT_DIR"

download() {
    url=$1
    dest=$2
    if [ -s "$dest" ]; then
        return 0
    fi
    say "Downloading $(basename "$dest")"
    if command -v curl >/dev/null 2>&1; then
        curl -L --fail --retry 3 -o "$dest.part" "$url"
    elif command -v wget >/dev/null 2>&1; then
        wget -O "$dest.part" "$url"
    else
        die "curl or wget is required to download AppImage tooling"
    fi
    mv "$dest.part" "$dest"
    chmod +x "$dest"
}

LINUXDEPLOY="$TOOLS_DIR/linuxdeploy-x86_64.AppImage"
QT_PLUGIN="$TOOLS_DIR/linuxdeploy-plugin-qt-x86_64.AppImage"
APPIMAGETOOL="$TOOLS_DIR/appimagetool-x86_64.AppImage"
download "https://github.com/linuxdeploy/linuxdeploy/releases/download/continuous/linuxdeploy-x86_64.AppImage" "$LINUXDEPLOY"
download "https://github.com/linuxdeploy/linuxdeploy-plugin-qt/releases/download/continuous/linuxdeploy-plugin-qt-x86_64.AppImage" "$QT_PLUGIN"
download "https://github.com/AppImage/appimagetool/releases/download/continuous/appimagetool-x86_64.AppImage" "$APPIMAGETOOL"

# linuxdeploy looks for the Qt plugin next to itself.
ln -sf "$QT_PLUGIN" "$TOOLS_DIR/linuxdeploy-plugin-qt"

# Keep the icon name consistent with Icon= in the desktop entry.
WORK="$ROOT/$BUILD_DIR/appimage-work"
mkdir -p "$WORK"
cp "$ICON_FILE" "$WORK/org.qqvia.QQVia.png"

# Include the SVG module used for the window icon and ensure X11, Wayland, and
# headless platform plugins are present. The Qt plugin deploys the rest.
export EXTRA_QT_MODULES="svg;"
export EXTRA_PLATFORM_PLUGINS="libqxcb.so;libqwayland.so;libqoffscreen.so;libqminimal.so"

say "Bundling Qt into the AppDir"
export APPIMAGE_EXTRACT_AND_RUN=${APPIMAGE_EXTRACT_AND_RUN:-1}
"$LINUXDEPLOY" \
    --appdir "$APPDIR" \
    --desktop-file "$DESKTOP_FILE" \
    --icon-file "$WORK/org.qqvia.QQVia.png" \
    --executable "$APPDIR/usr/bin/qqvia" \
    --plugin qt

# linuxdeploy selects the scalable icon as the AppDir root icon when one is
# installed, and then leaves out .DirIcon. Keep a PNG at the root for AppImage
# launchers and point .DirIcon at it; the scalable icon stays in hicolor for
# desktop icon themes.
cp "$ICON_FILE" "$APPDIR/org.qqvia.QQVia.png"
ln -sfn org.qqvia.QQVia.png "$APPDIR/.DirIcon"

TARGET="$OUTPUT_DIR/QQVia-$VERSION-x86_64.AppImage"
say "Creating the AppImage"
mkdir -p "$OUTPUT_DIR"
rm -f "$TARGET"
ARCH=x86_64 "$APPIMAGETOOL" "$APPDIR" "$TARGET"
chmod +x "$TARGET"

say "Created $TARGET"
"$TARGET" --version 2>/dev/null || true
printf '\nRun it with:\n  %s\n' "$TARGET"
