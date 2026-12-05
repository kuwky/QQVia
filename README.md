# QQVia TUI

QQVia TUI is a lightweight, mouse-friendly VIA keyboard configurator that runs
entirely in the terminal. It is the primary development target for QQVia,
written in Rust on [`ratatui`](https://ratatui.rs/) and
[`crossterm`](https://github.com/crossterm-rs/crossterm).

The original Qt 6 desktop application is still included under `src/` and still
builds; see [Qt desktop app](#qt-desktop-app). Released AppImages remain based
on it.

## Highlights

- **Mouse first:** clickable tabs, layer pills, keycaps, buttons, layout
  choices, menu controls and list rows, plus scroll-wheel support.
- **Respects your terminal theme:** foreground, background and accents come
  from the terminal defaults and the ANSI palette, not hard-coded 256-colour
  values.
- **Small footprint:** `ratatui`, `crossterm`, `serde`, `serde_json`, `libc`
  and `unicode-width`. No Qt, no WebEngine, no network access, no tray icon.
- **Feature parity:** keymap and encoder editing, layers, layout options,
  macros, lighting/custom menus with `showIf`, matrix tester, definition
  import, save/load layout files and device maintenance.
- **Demo keyboard:** try the whole app offline with `--demo`.
- **Fully offline:** definitions and keycode data are bundled.

## Requirements

- A recent stable Rust toolchain (`cargo`).
- A terminal with mouse reporting. `xterm-256color`, `alacritty`, `kitty`,
  `wezterm`, `foot` and most terminals work.
- For real hardware: Linux raw HID (`/dev/hidraw*`) access. See
  [Permissions](#permissions).

## Build and run

Build the release binary from the repository root:

```sh
cd tui-rs
cargo build --release
```

Then run it normally:

```sh
./target/release/qqvia-tui --root ..
```

Without `--demo`, the TUI scans `/sys/class/hidraw` for raw HID devices and
shows the device picker. If exactly one raw HID device is present it connects
automatically.

For development:

```sh
cargo run -- --root ..
```

### Demo mode

`--demo` is optional. It connects the built-in keyboard for trying the interface
without hardware or without writing anything to a real device:

```sh
./target/release/qqvia-tui --root .. --demo
cargo run -- --root .. --demo
```

It is not the default because a normal start should talk to the connected
keyboard.

### Command line

```
qqvia-tui [--demo] [--device PATH] [--definition FILE] [--root DIR]
          [--self-test] [--version] [--help]
```

| Option | Meaning |
| --- | --- |
| `--demo` | Connect the in-process demo keyboard. |
| `--device PATH` | Connect a specific `/dev/hidrawN` device. |
| `--definition FILE` | Use a specific VIA JSON definition and remember it. |
| `--root DIR` | Data root containing `data/` and `definitions/`. |
| `--self-test` | Run non-interactive checks and exit. |
| `--version` | Print the version. |
| `--help` | Print usage. |

The data root is discovered automatically from the executable and current
directory. Set `QQVIA_ROOT` to override it:

```sh
QQVIA_ROOT=/path/to/QQVia ./target/release/qqvia-tui
```

### Remembered definition

If you start with `--definition FILE` or import a definition from Settings,
QQVia TUI stores the path in `$XDG_CONFIG_HOME/qqvia-tui/config.json` (usually
`~/.config/qqvia-tui/config.json`) and loads it automatically on the next
start. A `--definition` passed on the command line overrides the saved path.

Delete that file, or remove its `definition` key, to return to automatic
VID/PID definition matching.

## Install as a terminal command

The binary needs the repository data (`data/` and `definitions/`). The easiest
way to start it from any directory is a small wrapper in `~/.local/bin` that
points to the release build and passes the data root:

```sh
mkdir -p "$HOME/.local/bin"

cat > "$HOME/.local/bin/qqvia-tui" <<'EOF'
#!/bin/sh
exec "$HOME/qqvia/tui-rs/target/release/qqvia-tui" --root "$HOME/qqvia" "$@"
EOF

chmod +x "$HOME/.local/bin/qqvia-tui"
```

If the repository is not at `$HOME/qqvia`, replace the path in both lines.

Make sure `~/.local/bin` is in `PATH`. If it is missing, add this to
`~/.profile` or your shell's rc file:

```sh
export PATH="$HOME/.local/bin:$PATH"
```

Restart the terminal, then the command works from anywhere:

```sh
qqvia-tui              # real keyboard / device picker
qqvia-tui --demo       # demo keyboard
qqvia-tui --self-test  # non-interactive checks
```

After `cargo build --release`, the command automatically picks up the new
binary.

## Keys and mouse

| Context | Keys |
| --- | --- |
| Global | `Ctrl+Q` quit · `F1`/`?` help · `F2` protocol log · `Ctrl+D` devices · `Ctrl+R` reload |
| Pages | `1`…`5` jump · `Tab` / `Shift+Tab` next/previous |
| Keymap | Arrows select · `Enter` picker · `A` advanced · `C` clear · `[` `]` layers · `D` encoder direction · `S`/`L` save/load · `O` layout options |
| Layout options | Arrows choose · `←`/`→`/`Enter` cycle choices · `O`/`Esc` back |
| Picker | Type to filter · `Enter` assign · `Tab` group · `Ctrl+E` advanced · `Esc` cancel |
| Macros | `Tab` focus · `Ctrl+S` apply · `F4` insert keycode · `C` clear · `R` revert |
| Lighting | Arrows move/adjust · `Enter` activate · wheel adjusts the focused control |
| Tester | Starts paused · `P` resume · `R` clear · running test ignores keyboard shortcuts |
| Settings | Arrows move · `Enter` run |

Mouse: click tabs, keycaps, buttons, choices and list rows. Double-click a
keycap to open the keycode picker. The wheel scrolls lists and adjusts ranges
or cycles dropdowns on the Lighting page.

> Terminals reserve some modified keys (for example `Shift+Tab` or `Ctrl+S`)
> depending on configuration. The app also exposes buttons for every one of
> these actions so mouse and plain keys are always enough.

See [tui-rs/README.md](tui-rs/README.md) for the full TUI reference.

## Pages

- **Keymap** — edit the key matrix and encoders per layer, with a keycode
  picker and an advanced VIA expression editor (`MO(1)`, `LT(2, KC_B)`,
  `MT(MOD_LCTL, KC_A)`, `CUSTOM(0)`, `0x1234`, …). Layout options live in a
  compact panel at the bottom of this page; changes are packed with VIA's bit
  layout and written immediately.
- **Macros** — edit all macro slots using VIA's macro language
  (`text`, `{KC_A}`, `{+KC_LCTL}`, `{-KC_LCTL}`, `{KC_LCTL,KC_C}`, `{50}`),
  with live previews and a buffer-size check.
- **Lighting & Custom** — flatten `menus`/`lighting` definitions into
  ranges, dropdowns, toggles, colors, buttons, keycodes and text labels,
  honoring `showIf`.
- **Tester** — live matrix view that highlights pressed keys and keeps every
  key lit after release, so you can check the whole matrix at a glance. Only
  matrix positions that the current layout maps to physical keys are labelled;
  unused positions stay blank, so stale firmware values never appear as
  phantom keys. The test starts paused; while it runs, keyboard shortcuts are
  ignored and the on-screen Pause button stops polling.
- **Settings** — device info, definition import, reset keymap/EEPROM,
  bootloader jump, layout save/load, protocol log and help.

## Layout files

`S` (or Settings → Save layout) writes a VIA-compatible JSON file with
`name`, `vendorProductId`, `layers`, and optionally `macros` and `encoders`.
`L` loads the same format, validates the VID/PID and layer/slot counts, and
writes it to the keyboard. Files are compatible with VIA itself.

## Permissions

On Linux, raw HID devices are usually root-only by default. Install a udev
rule, then reconnect the keyboard. The recommended rule is:

```udev
KERNEL=="hidraw*", SUBSYSTEM=="hidraw", TAG+="uaccess"
```

Save it as `/etc/udev/rules.d/50-qqvia.rules`, then run:

```sh
sudo udevadm control --reload-rules
sudo udevadm trigger
```

See [docs/udev.md](docs/udev.md) for the fallback `input` group rule, how to
narrow the rule to a specific USB ID, and troubleshooting steps.

## Development

```sh
cd tui-rs

# Non-interactive checks
cargo run -- --root .. --self-test

# Release build
cargo build --release
```

The Rust TUI lives in `tui-rs/` and shares `data/` and `definitions/` with the
Qt application. Shared assets are `data/keycodes.json`, `data/menus.json`,
`data/demo.json` and `definitions/index.json`.

## Repository layout

```
tui-rs/         Rust terminal application (primary development target)
src/            Qt 6 desktop application
src/core/       Qt protocol, hidraw, demo device, definitions, keycodes, macros
src/ui/         Qt widgets: keyboard view, keycode picker, matrix, main window
data/           bundled keycode/menu data, demo definition, icon, Qt resources
definitions/    VIA 3 definitions and index (offline)
packaging/      Qt desktop entry and AppImage build script
docs/           usage, build, udev, definitions and packaging notes
tools/          Qt core test executable
```

## Documentation

- [tui-rs/README.md](tui-rs/README.md) — full TUI reference: keys, pages,
  build options and development notes.
- [docs/udev.md](docs/udev.md) — raw HID permissions.
- [docs/definitions.md](docs/definitions.md) — definition format and matching.
- [docs/usage.md](docs/usage.md), [docs/build.md](docs/build.md) and
  [docs/appimage.md](docs/appimage.md) — Qt desktop application only.

## Qt desktop app

The Qt 6 application is still available for users who prefer a desktop window
and for the published AppImages. Build it with a C++17 compiler, CMake 3.21+
and Qt 6.5+ Widgets:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
./build/qqvia
```

See [docs/build.md](docs/build.md) and [docs/appimage.md](docs/appimage.md) for
dependencies, packaging and troubleshooting.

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
