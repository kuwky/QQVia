# Building the Qt AppImage

> This page describes the Qt desktop application. For the Rust terminal UI, see
> [tui-rs/README.md](../tui-rs/README.md).

QQVia ships an AppImage build script that bundles the Qt runtime, platform
plugins, desktop entry, icon, and all keyboard definitions.

## Release assets

Releases provide these AppImages and matching SHA-256 checksums:

- `QQVia-<version>-x86_64.AppImage` — glibc build, requires glibc 2.38 or
  newer.
- `QQVia-<version>-x86_64-musl.AppImage` — optional fallback for Alpine/musl
  and x86_64 systems with glibc older than 2.38. It is built against a minimal
  Qt 6.11 without OpenGL, EGL, Vulkan, or ICU, so it stays small (about 19 MB)
  and runs on both glibc and musl distributions.
- `QQVia-<version>-aarch64.AppImage` — glibc build for ARM64, also requires
  glibc 2.38 or newer. It is built on Void Linux aarch64 with Qt 6.11 and is
  the recommended ARM64 asset.
- `QQVia-<version>-aarch64-musl.AppImage` — optional fallback for Alpine/musl
  and ARM64 systems with glibc older than 2.38. It bundles the musl loader and
  its full dependency closure, including the Mesa EGL/GLES stack, so it is
  substantially larger (about 89 MB).

Most users on a current distribution should use the plain `x86_64` or
`aarch64` asset. The musl variants are only needed when the glibc build cannot
start. Their `AppRun` explicitly runs the bundled loader with the bundled
library directory; do not replace it with a plain symlink to the executable.

## Requirements

- A Linux x86_64 build host
- CMake 3.21+, a C++17 compiler, and Qt 6.5+ development packages
- `curl` or `wget`
- `qmake6` or `qmake` on `PATH` (or set `QMAKE`)

The script downloads `linuxdeploy` and `linuxdeploy-plugin-qt` into
`.appimage-tools/`. They are not part of the repository.

## Build

```sh
./packaging/build-appimage.sh
```

The result is written to:

```
dist/QQVia-<version>-x86_64.AppImage
```

Useful environment variables:

```sh
CMAKE=/path/to/cmake \
CMAKE_PREFIX_PATH=/opt/Qt/6.8.3/gcc_64 \
QMAKE=/opt/Qt/6.8.3/gcc_64/bin/qmake \
JOBS=8 \
./packaging/build-appimage.sh
```

Other variables: `BUILD_DIR` (default `build-appimage`) and `OUTPUT_DIR`
(default `dist`).

## Building the aarch64 AppImage

The aarch64 assets are cross-built on an x86_64 host with `proot` and
`qemu-aarch64-static`.

### glibc build

The release build uses a Void Linux aarch64 rootfs with Qt 6.11. The bundled
libraries require glibc 2.38 or newer, matching the x86_64 asset's baseline.

Inside the rootfs install:

```sh
xbps-install -Sy base-devel cmake ninja qt6-base-devel qt6-svg-devel \
    qt6-wayland-devel
```

Configure and build with the same options as the x86_64 script
(`-DCMAKE_BUILD_TYPE=Release -DQQVIA_SYSTEM_THEME_DEFAULT=ON`), then install
into an AppDir with `DESTDIR`.

Bundle the Qt runtime with the aarch64 `linuxdeploy` and its Qt plugin. Set
`NO_STRIP=1` unless the linuxdeploy bundle contains a `strip` new enough for
the host's RELR sections. Keep a PNG at the AppDir root, point `.DirIcon` at
it, and package with the aarch64 `appimagetool`:

```sh
ARCH=aarch64 appimagetool-aarch64.AppImage AppDir \
    dist/QQVia-<version>-aarch64.AppImage
```

### musl fallback

The optional `-musl` asset is built in an Alpine edge aarch64 minirootfs with
Qt 6.12. Install `build-base cmake samurai qt6-qtbase-dev qt6-qtsvg-dev
qt6-qtbase-wayland qt6-qtbase-x11 qt6-qtwayland`, then configure and build as
above.

`linuxdeploy` treats several libraries as system libraries; for a musl bundle,
resolve the full `DT_NEEDED` closure and copy every missing musl library from
the rootfs. For Qt 6.12 this includes `libEGL`, `libX11`, `libxcb`,
`libwayland-client`, `libgbm`, `libdrm`, `libexpat`, `libfontconfig`,
`libfreetype`, `libharfbuzz`, `libstdc++`, `libgcc_s`, and `libz`. Also replace
the deployed `usr/lib/ld-musl-aarch64.so.1` with the loader from the rootfs;
linuxdeploy may pick up a different musl build from its own AppImage.

The `AppRun` wrapper must explicitly run the bundled loader:

```sh
exec "$HERE/usr/lib/ld-musl-aarch64.so.1" \
    --library-path "$HERE/usr/lib" "$HERE/usr/bin/qqvia" "$@"
```

The Mesa/LLVM EGL stack is part of the closure, which is why this asset is much
larger than the glibc build. Package it as
`dist/QQVia-<version>-aarch64-musl.AppImage`.

## Building the x86_64 musl AppImage

The x86_64 musl asset is built in an Alpine edge x86_64 minirootfs. The key to
its small size is a custom Qt build without OpenGL:

```sh
./configure -prefix /opt/qt-nogl -release -opensource -confirm-license \
    -no-opengl -no-feature-vulkan -no-icu -no-cups \
    -nomake examples -nomake tests
cmake --build . --parallel
cmake --install .
```

`libQt6Gui` then has no `libEGL`, `libGL`, `libGLESv2`, or `libgallium`
dependencies. Build and install QtSvg the same way with
`/opt/qt-nogl/bin/qt-configure-module`.

Configure QQVia with `-DCMAKE_PREFIX_PATH=/opt/qt-nogl` and install it into an
AppDir with `DESTDIR`. Do not rely on linuxdeploy's Qt plugin to choose the Qt
libraries: in a rootfs that also has distribution Qt packages it can resolve
`/usr/lib` instead of `/opt/qt-nogl/lib`. Copy the custom libraries and the
`platforms`, `iconengines`, `imageformats`, `platforminputcontexts`, and
Wayland plugins explicitly, then resolve the full `DT_NEEDED` closure and copy
every missing musl library from the rootfs. This includes `libstdc++`,
`libgcc_s`, the X11/xcb stack, `libfontconfig`, `libfreetype`, `libharfbuzz`,
and `libwayland-client`.

Copy the loader to `usr/lib/ld-musl-x86_64.so.1` and create
`libc.musl-x86_64.so.1` as a symlink to it. Set the usual rpaths
(`$ORIGIN/../lib` for the executable, `$ORIGIN` for libraries,
`$ORIGIN/../../lib` for plugins) and use a wrapper `AppRun`:

```sh
exec "$HERE/usr/lib/ld-musl-x86_64.so.1" \
    --library-path "$HERE/usr/lib" "$HERE/usr/bin/qqvia" "$@"
```

Package it as `dist/QQVia-<version>-x86_64-musl.AppImage`. The resulting
AppImage is about 19 MB and starts on both glibc and musl x86_64 systems.

## What the script does

1. Configures a Release build with install prefix `/usr`.
2. Builds the `qqvia` executable.
3. Installs into `build-appimage/AppDir/usr` using `DESTDIR`:
   - `bin/qqvia`
   - `share/applications/org.qqvia.QQVia.desktop`
   - `share/icons/hicolor/256x256/apps/org.qqvia.QQVia.png`
   - `share/icons/hicolor/scalable/apps/org.qqvia.QQVia.svg`
   - `share/icons/hicolor/scalable/apps/org.qqvia.QQVia-symbolic.svg`
   - `share/qqvia/definitions/` (the complete offline definition set)
   - documentation under `share/doc/qqvia`
4. Runs `linuxdeploy --plugin qt` to bundle the Qt libraries and the required
   platform, image-format, and integration plugins.
5. Keeps a PNG icon and `.DirIcon` at the AppDir root for AppImage launchers,
   while the scalable SVG remains installed in the hicolor theme.
6. Packages the AppDir with `appimagetool` and emits the AppImage in `dist/`.

The AppImage's `AppRun` points QQVia at the bundled definitions at
`usr/share/qqvia/definitions`, so the same device matching works as in a
system install.

The full-color SVG improves scaling in docks and panels. The separate
`org.qqvia.QQVia-symbolic.svg` is monochrome so icon themes that support
symbolic recoloring can tint it to match the panel. Full-color icons are not
recolored automatically.

## System theme

The AppImage bundles Qt and its standard plugins, but not desktop theme plugins.
QQVia uses the host's Qt platform theme by default. It prepends the bundled
plugin directory and appends the host's Qt plugin directories to
`QT_PLUGIN_PATH`, then chooses an available platform theme plugin: KDE on KDE
desktops, GTK 3 on GNOME-like desktops, otherwise qt6ct, GTK 3, or KDE. This
requires a compatible Qt 6 theme plugin on the host, for example `qt6ct` or
`libqgtk3`. If no plugin is available, Qt falls back to its default style.

To use the built-in dark theme instead:

```sh
./dist/QQVia-0.1.0-x86_64.AppImage --no-system-theme
```

The mode can also be selected with `QQVIA_SYSTEM_THEME=1` or
`QQVIA_SYSTEM_THEME=0`.

To build an AppImage whose default is the built-in dark theme, pass
`-DQQVIA_SYSTEM_THEME_DEFAULT=OFF` through `EXTRA_CMAKE_ARGS`:

```sh
EXTRA_CMAKE_ARGS=-DQQVIA_SYSTEM_THEME_DEFAULT=OFF ./packaging/build-appimage.sh
```

The resulting binary still accepts `--system-theme` and
`QQVIA_SYSTEM_THEME=1`.

## Testing the AppImage

```sh
chmod +x dist/QQVia-0.1.0-x86_64.AppImage
./dist/QQVia-0.1.0-x86_64.AppImage --version
./dist/QQVia-0.1.0-x86_64.AppImage --demo
```

Headless smoke test:

```sh
QT_QPA_PLATFORM=offscreen ./dist/QQVia-0.1.0-x86_64.AppImage --self-test
```

All AppImage variants accept the same flags and can be smoke-tested the same way.
The musl assets also run on a glibc host because they carry their own loader.

If FUSE is not available on the test machine:

```sh
APPIMAGE_EXTRACT_AND_RUN=1 ./dist/QQVia-0.1.0-x86_64.AppImage --demo
```

The demo transport does not access raw HID. For a real keyboard, install the
[udev rule](udev.md) on the target system; the AppImage cannot grant itself
permissions.

## Portability notes

- The x86_64 and aarch64 glibc AppImages do not bundle glibc. Those release
  assets target glibc 2.38 or newer. A binary linked against a newer glibc will
  not start on an older one.
- The `x86_64-musl` AppImage bundles the musl loader, the C library, and its
  dependency closure. It has no OpenGL dependency, so it is small and works on
  both glibc and musl x86_64 distributions.
- The optional `aarch64-musl` AppImage also bundles its loader and C library,
  plus the Mesa EGL/GLES and LLVM stack. It still needs a 64-bit ARM kernel,
  FUSE (or `--appimage-extract-and-run`), and a running Wayland or X11 display
  server.
- The Qt runtime and its non-core dependencies are bundled. The kernel, display
  server, and device permissions remain the host's responsibility.
- The AppImage is unsigned. Distributors should sign releases and publish
  checksums alongside them.
- To inspect the bundle, run `./QQVia-*.AppImage --appimage-extract` and look
  in `squashfs-root/`.

## Manual equivalent

If you prefer not to use the script, install QQVia into a staging tree, then
use `linuxdeploy` and `appimagetool` yourself:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build -j"$(nproc)"
DESTDIR="$PWD/AppDir" cmake --install build --prefix /usr
cp data/qqvia.png /tmp/org.qqvia.QQVia.png
QMAKE=qmake6 linuxdeploy --appdir AppDir \
  --desktop-file packaging/org.qqvia.QQVia.desktop \
  --icon-file /tmp/org.qqvia.QQVia.png \
  --executable AppDir/usr/bin/qqvia \
  --plugin qt --output appimage
```
