# Building the AppImage

QQVia ships an AppImage build script that bundles the Qt runtime, platform
plugins, desktop entry, icon, and all keyboard definitions.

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
recolored automatically, and QQVia does not currently install a tray icon.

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

If FUSE is not available on the test machine:

```sh
APPIMAGE_EXTRACT_AND_RUN=1 ./dist/QQVia-0.1.0-x86_64.AppImage --demo
```

The demo transport does not access raw HID. For a real keyboard, install the
[udev rule](udev.md) on the target system; the AppImage cannot grant itself
permissions.

## Portability notes

- An AppImage does not bundle glibc. Build on the oldest distribution you intend
  to support, or use a build container based on that distribution. A binary
  linked against a newer glibc will not start on an older one.
- The Qt runtime and its non-core dependencies are bundled. Graphics drivers,
  the kernel, and device permissions remain the host's responsibility.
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
