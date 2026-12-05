# Using the Qt desktop app

> This page describes the Qt desktop application. For the Rust terminal UI, see
> [tui-rs/README.md](../tui-rs/README.md).

## Connecting a keyboard

QQVia looks for raw HID interfaces that answer the VIA protocol. Connect the
keyboard with a data-capable USB cable, then press **F5** or use
**Device → Rescan devices**.

The device selector at the top of the sidebar lists the built-in demo keyboard
and every detected VIA keyboard. Selecting a keyboard reads its protocol
version, layer count, keymap, encoders, macros, layout options, and custom
values. The status pill shows whether a real device or the demo is connected.

If the keyboard is not detected, check `/dev/hidraw*` permissions first. The
Settings page has a copyable udev rule, and [udev.md](udev.md) explains the
details.

## Keymap page

The visual keyboard is drawn from the keyboard definition, including key
rotation, split keys, and encoders. The selected key is outlined in the accent
color.

- Click a key to select it, or use the arrow keys while the keyboard has focus.
- Press `Enter` or `Space` to open the keycode palette for the focused key.
- The palette can be filtered with `Ctrl+K`; it searches names, codes, titles,
  and key labels.
- Choose a keycode to write it to the keyboard immediately.
- **Advanced** accepts a keycode name or a VIA expression. Examples:
  - `KC_ESC`
  - `MO(1)` — momentary layer
  - `LT(2, KC_SPC)` — layer-tap
  - `MT(MOD_LSFT, KC_ESC)` — modifier-tap
  - `LCTL(KC_C)` — modified key
  - `DF(2)` — default layer
  - `TG(3)` — toggle layer
- **Clear key** assigns `KC_NO`.
- Layer buttons above the keyboard switch layers; `[` and `]` also work.
- `Shift+Enter` on an encoder selects its clockwise direction. Normal
  `Enter` selects the counter-clockwise direction.

Keys that are hidden by the current layout options are omitted from the visual
keyboard and reported accordingly.

## Layout page

Layout options are the physical choices encoded in the keyboard definition:
split backspace, ISO enter, split shifts, bottom-row variants, and so on. Each
group is a labeled dropdown. Changing a value repacks the option bits exactly
like VIA and writes them to the device; connected keys update immediately.

## Macros page

Macros are VIA macro expressions. A slot is selected on the left, edited on the
right, and applied with **Apply to keyboard** or `Ctrl+Enter`.

Supported syntax:

| Expression | Meaning |
| --- | --- |
| `{KC_A}` | Tap a key |
| `{+KC_LCTL}` | Press and hold |
| `{-KC_LCTL}` | Release |
| `{KC_LCTL,KC_C}` | Chord (press together, release together) |
| `{250}` | Wait 250 milliseconds |
| `plain text` | Type the literal characters |

Use `\{` and `\}` for literal braces. The byte counter shows how much of the
keyboard's macro buffer the current slots use. **Insert keycode…** opens the
searchable palette and inserts the selected keycode as an expression.

## Lighting & Custom

This page is generated entirely from the keyboard definition. Supported controls
include:

- ranges with labels and a live value,
- dropdowns,
- toggles,
- color pickers,
- buttons for custom actions.

Changes are written when a control changes. Some definitions include a custom
save or apply action; use it if the keyboard requires an explicit commit.

## Tester

Press **Start test** or `F6` to poll the switch matrix. Press keys on the
physical keyboard: a key that is currently held is bright green, and a key that
has already been pressed stays marked in a dimmer green after release. This lets
you press every switch in one pass and see which ones responded. Use **Reset
marks** to clear the tested-key highlights, or stop and start the test again.
Polling stops automatically when you leave the page or press `F6` again. Normal
typing is not affected.

## Settings

- **Device** shows the keyboard name, USB IDs, definition source, firmware
  version, uptime, and the definition's matrix size.
- **Reload from keyboard** reads all configuration again (`Ctrl+R`).
- **Reset keymap** restores the firmware's default keymap.
- **Reset EEPROM** clears the entire EEPROM, including macros, layout options,
  and custom values. Both reset actions ask for confirmation.
- **Bootloader** asks the keyboard to enter its bootloader. Flashing is not
  performed by QQVia.
- **Definitions** can reload the bundled index or load a definition file for the
  currently connected keyboard.
- **Permissions (udev)** shows the rule to copy and install manually.
- **Keyboard shortcuts** lists every binding.

## Saving and loading layouts

**Save layout** (`Ctrl+S`) writes a JSON file with the keymap, encoders, macros,
and the keyboard's vendor/product ID. **Load layout** (`Ctrl+O`) validates the
file, checks the vendor/product ID, and writes the keymap, encoder values, and
macros to the keyboard.

If a layout was saved on a different keyboard, QQVia refuses to load it and
explains which vendor/product ID the file expects. The loaded keymap is written
layer by layer; macros are only written when the keyboard supports the required
number of macro slots.

## Demo keyboard

The demo transport emulates a VIA 3 keyboard with:

- a 5×15 matrix and 4 layers,
- a 61-key layout with a split-backspace option,
- one encoder,
- 8 macro slots with a 512-byte buffer,
- underglow and encoder custom menus.

It exercises the same protocol path as real hardware, so it is useful for
trying features, taking screenshots, and running the self-test. It never touches
`/dev/hidraw`.

Start it with `--demo` or choose it from the device selector.

## System theme

QQVia follows the desktop theme by default. In this mode it does not install its
palette or style sheet. It adds the host's Qt plugin directories to the plugin
search path and selects an available platform theme in this order: KDE on KDE
desktops, GTK 3 on GNOME-like desktops, then qt6ct, then GTK 3, then KDE. An
existing `QT_QPA_PLATFORMTHEME` value is kept when a matching plugin is
available; otherwise QQVia falls back to one of the detected themes.

The system theme depends on a compatible Qt 6 theme plugin on the host. If none
is found, Qt uses its default style. To force the built-in dark theme instead:

```sh
qqvia --no-system-theme
QQVIA_SYSTEM_THEME=0 qqvia
```

`--system-theme` and `QQVIA_SYSTEM_THEME=1` explicitly request the system theme,
which is useful when the application was built with the dark theme as the
default. Packagers can choose that build-time default with:

```sh
cmake -S . -B build -DQQVIA_SYSTEM_THEME_DEFAULT=OFF
```

The AppImage includes both modes, so the same binary can run either way.

## Command line

```
qqvia [options]

  --demo                 Use the built-in demo keyboard
  --definition <file>    Load a VIA definition file for the current keyboard
  --self-test            Run the UI self-test and exit
  --screenshot <file>    Render a screenshot and exit
  --page <name>          keymap, layout, macros, lighting, tester, settings
  --layer <n>            Layer for --screenshot
  --select <row,col>     Select a key for --screenshot
  --size <width>x<height> Screenshot size (default 1440x900)
  --system-theme         Use the system Qt theme (default)
  --no-system-theme      Use the built-in dark theme
  --help, --version
```

Screenshots use the offscreen platform automatically when neither `DISPLAY` nor
`WAYLAND_DISPLAY` is set.
