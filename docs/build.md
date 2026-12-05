# Building the Qt desktop app

> This page describes the Qt desktop application. For the Rust terminal UI, see
> [tui-rs/README.md](../tui-rs/README.md).

## Requirements

- Linux with raw HID support (`/dev/hidraw*`)
- C++17 compiler (GCC 10+ or Clang 12+)
- CMake 3.21 or newer
- Qt 6.5 or newer: Core, Gui, Widgets
- OpenGL runtime libraries (linked by Qt Gui)

QQVia does not use WebEngine, Qt Quick, network modules, or a JavaScript
runtime.

### Package names

| Distribution | Packages |
| --- | --- |
| Debian / Ubuntu | `build-essential cmake qt6-base-dev libgl1-mesa-dev` |
| Fedora | `gcc-c++ cmake qt6-qtbase-devel mesa-libGL-devel` |
| Arch Linux | `base-devel cmake qt6-base` |
| openSUSE | `gcc-c++ cmake qt6-base-devel Mesa-libGL-devel` |
| Void Linux | `gcc cmake qt6-base-devel pkg-config` |

Qt must be discoverable by CMake. Most distributions install Qt into the default
prefix. If Qt is in a custom prefix, pass it explicitly:

```sh
cmake -S . -B build \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH=/opt/Qt/6.8.3/gcc_64
```

## Build

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
```

The binary is `build/qqvia`. Run it with the demo keyboard to check the build
without hardware:

```sh
./build/qqvia --demo
```

QQVia follows the desktop's Qt platform theme by default. At runtime,
`--no-system-theme` or `QQVIA_SYSTEM_THEME=0` switches to the built-in dark
theme. To make the dark theme the default for a build, configure with:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DQQVIA_SYSTEM_THEME_DEFAULT=OFF
```

## Tests

```sh
./build/qqvia_coretest
QT_QPA_PLATFORM=offscreen ./build/qqvia --self-test
```

`qqvia_coretest` covers the protocol client, transport framing, keycode
lookups, definition parsing, layout option packing, macros, encoders, and custom
values against the in-process demo device. The UI self-test builds every page,
loads the demo definition, applies a keycode, reads and writes macros, and
exercises the custom menu controls.

Screenshots are useful for checking visual changes without a display:

```sh
QT_QPA_PLATFORM=offscreen ./build/qqvia --demo \
  --screenshot /tmp/qqvia.png --page keymap --size 1440x900
```

Available page names: `keymap`, `layout`, `macros`, `lighting`, `tester`,
`settings`. `--layer`, `--select row,col`, and `--size WxH` are optional.

## Install

```sh
sudo cmake --install build --prefix /usr
sudo update-desktop-database /usr/share/applications 2>/dev/null || true
sudo gtk-update-icon-cache /usr/share/icons/hicolor 2>/dev/null || true
```

Installed files:

```
/usr/bin/qqvia
/usr/share/applications/org.qqvia.QQVia.desktop
/usr/share/icons/hicolor/256x256/apps/org.qqvia.QQVia.png
/usr/share/icons/hicolor/scalable/apps/org.qqvia.QQVia.svg
/usr/share/icons/hicolor/scalable/apps/org.qqvia.QQVia-symbolic.svg
/usr/share/qqvia/definitions/...
/usr/share/doc/qqvia/...
```

The application finds definitions relative to its own location, so a staged
install also works:

```sh
DESTDIR=/tmp/qqvia-root cmake --install build --prefix /usr
/tmp/qqvia-root/usr/bin/qqvia
```

## Common problems

**CMake cannot find Qt6.** Install the Qt 6 development package for Widgets, or
set `CMAKE_PREFIX_PATH` to the Qt installation prefix. On systems with both Qt 5
and Qt 6, use a fresh build directory.

**`Could not find the Qt platform plugin "xcb"`.** The Qt platform plugins are
missing from the runtime installation. Install the distribution package that
provides Qt 6 platform plugins, or bundle them with the AppImage script.

**OpenGL errors while configuring.** QQVia uses only Qt Widgets and does not
render with OpenGL, but Qt Gui still links the platform OpenGL libraries. Install
the Mesa/GL development package or pass an existing `libGL.so` and include path
with the `OPENGL_*` CMake variables.

**No keyboard is visible.** Check that the keyboard exposes a raw HID interface
and that `/dev/hidraw*` permissions allow access. Read [udev.md](udev.md). Use
`F5` to rescan. The demo entry in the device selector works without hardware.
