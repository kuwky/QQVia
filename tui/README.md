# QQVia TUI

A lightweight, mouse-friendly VIA keyboard configurator that runs in your
terminal. It is a Python 3 port of QQVia's core (HID transport, VIA protocol,
KLE layout parser, keycode database and macro engine) with a `curses`
interface.

The TUI lives entirely under `tui/` on the local `tui` branch. It does not
touch the Qt application, the `main` branch, or the released AppImages.

## Highlights

- **Mouse first:** clickable tabs, layer pills, keycaps, buttons, layout
  choices, menu controls and list rows, plus scroll-wheel support.
- **Respects your terminal theme:** foreground, background and accents come
  from the terminal's default colours and ANSI palette, not hard-coded
  256-colour values.
- **No heavy dependencies:** Python 3 standard library only (`curses`, `json`,
  `os`, `select`, `struct`). No pip packages, no Qt, no WebEngine.
- **No network, no tray icon:** everything is local and file-based.
- **Feature parity where it matters:** keymap editing, layers, encoders,
  layout options, macros, lighting/custom menus, matrix tester, definition
  import, save/load layout files and device maintenance.
- **Demo keyboard:** try the whole app offline with `--demo`.

## Requirements

- Python 3.9 or newer (uses f-strings, dataclasses and `from __future__`).
- A terminal with `curses` and mouse reporting. `xterm-256color`,
  `alacritty`, `kitty`, `wezterm`, `foot` and most terminals work.
- For real hardware: Linux raw HID (`/dev/hidraw*`) access. See
  [Permissions](#permissions).

## Run

From the repository root:

```sh
python3 tui/qqvia-tui --demo
```

Or run the launcher directly (it is executable):

```sh
./tui/qqvia-tui --demo
```

Without `--demo`, the TUI scans `/sys/class/hidraw` for raw HID devices and
shows the device picker. If exactly one raw HID device is present it connects
automatically.

### Command line

```
qqvia-tui [--demo] [--device PATH] [--definition FILE] [--root DIR]
          [--self-test] [--version]
```

| Option | Meaning |
| --- | --- |
| `--demo` | Connect the in-process demo keyboard. |
| `--device PATH` | Connect a specific `/dev/hidrawN` device. |
| `--definition FILE` | Force a VIA JSON definition (useful for prototypes). |
| `--root DIR` | Data root containing `data/` and `definitions/`. |
| `--self-test` | Run non-interactive checks and exit. |
| `--version` | Print the version. |

The data root is discovered automatically from the `tui/qqvia_tui` location.
Set `QQVIA_ROOT` to override it:

```sh
QQVIA_ROOT=/path/to/qqvia ./tui/qqvia-tui --demo
```

## Keys and mouse

| Context | Keys |
| --- | --- |
| Global | `Ctrl+Q` quit · `F1`/`?` help · `F2` protocol log · `Ctrl+D` devices · `Ctrl+R` reload |
| Pages | `1`…`6` jump · `Tab` / `Shift+Tab` next/previous |
| Keymap | Arrows select · `Enter` picker · `A` advanced · `C` clear · `[` `]` layers · `D` encoder direction · `S`/`L` save/load |
| Picker | Type to filter · `Enter` assign · `Tab` group · `Ctrl+E` advanced · `Esc` cancel |
| Layout | Arrows choose · `←`/`→`/`Enter` cycle choices |
| Macros | `Tab` focus · `Ctrl+S` apply · `F4` insert keycode · `C` clear · `R` revert |
| Lighting | Arrows move/adjust · `Enter` activate · wheel adjusts the focused control |
| Tester | `P` pause · `R` clear |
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
  `MT(MOD_LCTL, KC_A)`, `CUSTOM(0)`, `0x1234`, …).
- **Layout** — preview the physical layout and switch layout options; changes
  are packed with VIA's bit layout and written immediately.
- **Macros** — edit all macro slots using VIA's macro language
  (`text`, `{KC_A}`, `{+KC_LCTL}`, `{-KC_LCTL}`, `{KC_LCTL,KC_C}`, `{50}`),
  with live previews and a buffer-size check.
- **Lighting & Custom** — flatten `menus`/`lighting` definitions into
  ranges, dropdowns, toggles, colors, buttons, keycodes and text labels,
  honoring `showIf`.
- **Tester** — live matrix view that highlights pressed keys.
- **Settings** — device info, definition import, reset keymap/EEPROM,
  bootloader jump, layout save/load, protocol log and help.

## Layout files

`S` (or Settings → Save layout) writes a VIA-compatible JSON file with
`name`, `vendorProductId`, `layers`, and optionally `macros` and `encoders`.
`L` loads the same format, validates the VID/PID and layer/slot counts, and
writes it to the keyboard.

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

See [docs/udev.md](../docs/udev.md) for the fallback `input` group rule, how to
narrow the rule to a specific USB ID, and troubleshooting steps. The TUI
reports permission errors with a pointer to that document.

## Development

- Self-test: `python3 tui/qqvia-tui --self-test`
- The port mirrors `src/core/via.cpp`, `hid.cpp`, `demo.cpp`,
  `definition.cpp`, `keycodes.cpp`, `macros.cpp` and `src/ui/uicommon.cpp`.
- Shared assets come from `data/` (`keycodes.json`, `menus.json`,
  `demo.json`) and `definitions/index.json`.

## Branch isolation

This directory is only committed on the local `tui` branch. `main` and the
released AppImages remain unchanged.
