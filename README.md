# QQVia

QQVia is a native, offline keyboard configurator for VIA-compatible keyboards.
It is a small Qt 6 desktop application with no browser engine, no web view, no
telemetry, and no network access. It talks to keyboards directly over
`/dev/hidraw` and ships with the VIA 3 keyboard definitions so every feature
works without an internet connection.

![QQVia keymap page](docs/images/keymap.png)

## Why

VIA is distributed as a web application. QQVia provides the same configuration
workflow as a lightweight native desktop program: fast startup, ordinary desktop
windowing, keyboard-driven navigation, and an interface that follows the desktop
theme by default, with a built-in dark theme available. Everything needed to
identify and configure a keyboard is bundled.

## Disclaimer

QQVia is an independent project. It is not affiliated with, endorsed by, or
sponsored by the VIA project or its maintainers. The name "VIA" is used only to
describe compatibility with the VIA protocol and keyboard definitions. VIA and
all other trademarks are the property of their respective owners.

## Features

- **Keymap editor** with visual keyboard, physical matrix mapping, layers,
  searchable keycode palette, and VIA advanced keycodes such as `MO(1)`,
  `LT(2, KC_SPC)`, `MT(MOD_LSFT, KC_ESC)`, and `LCTL(KC_C)`.
- **Layout options** for split backspace, ISO enter, split shifts, bottom-row
  variants, and any other option group in the keyboard definition. Choices are
  packed exactly like VIA does and written to the device immediately.
- **Encoders** with separate counter-clockwise and clockwise keycodes per layer.
- **Macros** with a VIA-compatible expression editor, preview, keycode insertion,
  byte-budget display, and apply-to-keyboard action.
- **Lighting and custom menus** defined by the VIA definition: ranges,
  dropdowns, toggles, colors, and custom save/load actions.
- **Switch-matrix tester** that highlights pressed keys and keeps them marked
  after release, so every switch can be checked in one pass.
- **Layout files** to save and restore keymaps, encoders, and macros as JSON.
- **Device tools**: read back the full configuration, reset the keymap, reset
  EEPROM, and jump to the bootloader.
- **All bundled definitions**: 2,032 VIA 3 definitions are installed and matched
  by USB vendor/product ID. Additional definitions can be imported at runtime.
- **Fully offline** and **keyboard-operable** for everyday editing.
- **System theme by default**: QQVia follows the desktop's Qt, GTK, or KDE
  style and palette, with the built-in dark theme available via
  `--no-system-theme`.
- **Built-in demo keyboard** for exploring the application without hardware.

## Install

### AppImage

Download the AppImage for your architecture, make it executable, and run it:

```sh
# x86_64
chmod +x QQVia-0.1.0-x86_64.AppImage
./QQVia-0.1.0-x86_64.AppImage

# aarch64 / ARM64
chmod +x QQVia-0.1.0-aarch64.AppImage
./QQVia-0.1.0-aarch64.AppImage
```

No installation is required. All bundles include Qt, the platform plugins, and
the keyboard definitions. The x86_64 and aarch64 glibc assets target glibc 2.38
or newer. If you are on Alpine/musl or an older system, use the matching
`x86_64-musl` or `aarch64-musl` asset; both carry their own loader and C
library, and the x86_64 one also runs on glibc. SHA-256 checksums are published
next to the release assets.

QQVia follows the desktop theme by default. It looks for the host's Qt
platform theme plugins (qt6ct, KDE, or GTK 3) and uses the system style,
palette, and font. To use the built-in dark theme instead, add
`--no-system-theme` to either command:

```sh
./QQVia-0.1.0-x86_64.AppImage --no-system-theme
```

The mode can also be selected with `QQVIA_SYSTEM_THEME=1` or
`QQVIA_SYSTEM_THEME=0`. The system theme depends on a compatible Qt 6 theme
plugin being installed on the host; without one, Qt falls back to its default
style.

If `FUSE` is unavailable, run `./QQVia-*.AppImage --appimage-extract-and-run`.

### From source

Dependencies: a C++17 compiler, CMake 3.21 or newer, and Qt 6.5+ Widgets.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
./build/qqvia
```

Install system-wide with:

```sh
sudo cmake --install build --prefix /usr
```

The install places the binary in `bin`, the desktop entry in
`share/applications`, the full-color and symbolic icons in
`share/icons/hicolor/scalable/apps`, and the keyboard definitions in
`share/qqvia/definitions`.

See [docs/build.md](docs/build.md) for distribution-specific package names and
troubleshooting.

## First run

QQVia scans `/dev/hidraw*` for keyboards that implement the VIA raw HID
protocol. If no keyboard is found, it offers the built-in demo keyboard so the
whole interface remains usable. Press **F5** to rescan after reconnecting a
device.

Reading raw HID usually requires a udev rule. QQVia never runs `sudo` and
never changes system permissions itself. The Settings page shows the exact rule,
and [docs/udev.md](docs/udev.md) explains how to install it.

## Keyboard shortcuts

| Keys | Action |
| --- | --- |
| `Ctrl+1` … `Ctrl+6` | Switch between Keymap, Layout, Macros, Lighting, Tester, and Settings |
| `Ctrl+K` | Focus the keycode search |
| `[` / `]` | Previous / next keymap layer |
| Arrow keys | Move between keys on the visual keyboard |
| `Enter` / `Space` | Activate the focused key |
| `Shift+Enter` | Select the clockwise encoder direction |
| `Ctrl+S` / `Ctrl+O` | Save / load a layout file |
| `Ctrl+R` | Read everything back from the keyboard |
| `Ctrl+I` | Import a definition |
| `Ctrl+L` | Show or hide the protocol frame log |
| `Ctrl+Enter` | Apply the current macro |
| `F5` / `F6` | Rescan devices / start or stop the tester |
| `Ctrl+Q` | Quit |

While the visual keyboard has focus, use the arrow keys to move the selection and
`Enter` to open the keycode palette. The search field accepts keycode names,
keycode codes, and VIA expressions.

## Layout files

QQVia stores layouts as JSON:

```json
{
  "name": "My keyboard",
  "vendorProductId": "0x12090001",
  "layers": [["KC_ESC", "KC_1", "KC_2"]],
  "macros": ["{KC_H}, {KC_I}"],
  "encoders": [[["KC_VOLD", "KC_VOLU"]]]
}
```

Loading a file checks the vendor/product ID and refuses layouts saved for a
different keyboard, so a mismatched matrix cannot corrupt a keymap. Keycodes are
stored as VIA keycode names so files stay readable and portable between
protocols.

## Definitions

QQVia includes the VIA 3 definition set and a generated index. Definitions are
local data and are not fetched at runtime.

- Bundled definitions live in `definitions/` in the source tree and in
  `share/qqvia/definitions` after installation.
- User imports are stored under the platform application-data directory, in
  `QQVia/definitions`.
- Set `QQVIA_DATA_DIR` to add another definition root, for example during
  development.
- **Settings → Definitions** can reload the index or load an arbitrary definition
  file for the current keyboard.

See [docs/definitions.md](docs/definitions.md) for the expected structure and
matching rules.

## Build an AppImage

```sh
./packaging/build-appimage.sh
```

The script configures a release build, installs into an AppDir, bundles the Qt
runtime and platform plugins, and produces
`dist/QQVia-<version>-x86_64.AppImage`. The aarch64 assets are cross-built
separately; see the aarch64 section in
[docs/appimage.md](docs/appimage.md) for requirements, the musl loader setup,
and manual steps.

## Development

```sh
# Core protocol and parser tests (uses the demo transport)
./build/qqvia_coretest

# Headless UI smoke test
QT_QPA_PLATFORM=offscreen ./build/qqvia --self-test

# Screenshot a page with the demo keyboard
./build/qqvia --demo --screenshot /tmp/keymap.png --page keymap --size 1440x900
```

The core library has no dependency on the GUI and includes the VIA protocol
client, hidraw transport, demo transport, KLE layout parser, definition store,
keycode database, and macro parser. `tools/coretest.cpp` exercises the complete
protocol flow against the demo transport.

## Project layout

```
src/core/       protocol, hidraw, demo device, definitions, keycodes, macros
src/ui/         Qt widgets: keyboard view, keycode picker, matrix, main window
data/           bundled keycode/menu data, demo definition, icon, Qt resources
definitions/    VIA 3 definitions and index (offline)
packaging/      desktop entry and AppImage build script
docs/           usage, build, udev, definitions, packaging notes
tools/          core test executable
```

## Limitations

- QQVia targets the VIA raw HID protocol (VIA 3, protocol `0x0D`, with VIA 2
  protocol `0x09` accepted). Keyboards that expose only VIA's older serial or
  vendor-specific protocols are not supported.
- Wireless-only and Bluetooth-only configuration channels are not implemented;
  the keyboard must expose a raw HID interface.
- Firmware flashing is deliberately out of scope. QQVia can ask the keyboard
  to enter its bootloader, then the manufacturer's flashing tool is used.
- Lighting support is driven by the keyboard's VIA definition. Keyboards with
  firmware-specific effects not described in their definition cannot show those
  effects.

## License

QQVia's original application code, UI, documentation, build tooling, demo
keyboard definition, and application icon are licensed under the **MIT
License**. See [LICENSE](LICENSE) and [LICENSES/MIT.txt](LICENSES/MIT.txt).

The bundled VIA/QMK-derived data keeps its upstream license and is **not**
relicensed under MIT:

- [`definitions/`](definitions/) — VIA 3 keyboard definitions, **GPL-3.0-only**.
- [`data/keycodes.json`](data/keycodes.json) and
  [`data/menus.json`](data/menus.json) — keycode and menu data derived from
  VIA and QMK, **GPL-3.0-only**.

Full texts are in [`LICENSES/`](LICENSES/), and provenance, Qt's LGPLv3 terms,
and the AppImage runtime notice are documented in
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). A package that includes both
the MIT code and the GPL data must satisfy both licenses; the MIT license does
not relicense the GPL-covered data.

VIA and QMK are projects of their respective authors. Keyboard definitions are
configuration data published by keyboard vendors and the VIA project; they are
included so QQVia can work offline.
