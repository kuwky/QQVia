# QQVia TUI (Rust)

A lightweight, mouse-friendly VIA keyboard configurator that runs entirely in
the terminal. It is built on `ratatui` and `crossterm` and is the primary
development target for QQVia. The Qt 6 desktop application remains in the
repository under `../src` and in the released AppImages.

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

## Requirements

- A recent stable Rust toolchain (`cargo`).
- A terminal with mouse reporting. `xterm-256color`, `alacritty`, `kitty`,
  `wezterm`, `foot` and most terminals work.
- For real hardware: Linux raw HID (`/dev/hidraw*`) access. See
  [Permissions](#permissions).

## Build and run

From this directory:

```sh
cargo build --release
./target/release/qqvia-tui --root ../
```

Without `--demo`, the TUI scans `/sys/class/hidraw` for raw HID devices and
shows the device picker. If exactly one raw HID device is present it connects
automatically.

For development:

```sh
cargo run -- --root ../
```

For trying the interface without hardware, add `--demo`:

```sh
./target/release/qqvia-tui --root ../ --demo
```

To install `qqvia-tui` as a command that works from any directory, see
[Install as a terminal command](../README.md#install-as-a-terminal-command).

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

If you start with `--definition FILE` or import a definition from Settings, the
path is saved in `$XDG_CONFIG_HOME/qqvia-tui/config.json` (usually
`~/.config/qqvia-tui/config.json`) and reused on the next start. A
`--definition` passed on the command line overrides the saved path. Delete that
file, or remove its `definition` key, to return to automatic VID/PID matching.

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

See [../docs/udev.md](../docs/udev.md) for the fallback `input` group rule, how
to narrow the rule to a specific USB ID, and troubleshooting steps.

## Development

- Self-test: `cargo run -- --root .. --self-test`
- Build: `cargo build --release`
- The implementation follows the Qt core under `../src/core`.
- Shared assets come from `../data` (`keycodes.json`, `menus.json`,
  `demo.json`) and `../definitions/index.json`.

## Repository layout

This crate lives in `tui-rs/`. Shared assets come from `../data`,
`../definitions` and `../docs`. The Qt application under `../src` is kept for
desktop users and the published AppImages, but it is not required to build or
run the TUI.

See the repository [README](../README.md) for the project overview, and
[../docs/udev.md](../docs/udev.md) for raw HID permissions.
