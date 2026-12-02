# Keyboard definitions

QQVia uses the same JSON definition format as VIA 3. A definition describes a
keyboard's physical layout, matrix, keycodes, layout options, encoders, macro
limits, and custom menus. QQVia bundles the VIA 3 definition set so no network
request is ever needed.

## Where definitions are loaded from

Each candidate root must contain `index.json`. QQVia checks roots in this
order and uses every valid root it finds:

1. `$QQVIA_DATA_DIR/definitions`
2. `<app dir>/definitions`
3. `<app dir>/../share/qqvia/definitions`
4. `<app dir>/../definitions`
5. `./definitions`
6. the source-tree `definitions/` directory, in development builds

User-imported definitions are stored separately under the platform's
application-data directory, for example:

```
~/.local/share/QQVia/QQVia/definitions/
```

The exact path is shown after a successful import. Imported definitions are
indexed by vendor/product ID and are preferred over bundled definitions with the
same ID.

## Index format

`index.json` is an object with a `definitions` array:

```json
{
  "definitions": [
    {
      "name": "QQVia Demo 65",
      "vid": 4617,
      "pid": 1,
      "path": "v3/qqvia/demo.json"
    }
  ]
}
```

`vid` and `pid` are decimal USB IDs. `path` is relative to the directory that
contains `index.json`. QQVia also accepts a definition file directly through
**Settings → Definitions → Load definition for this device**.

When several entries match the same keyboard, VIA 3 definitions are preferred
over legacy duplicates, then the first matching entry is used. The definition's
own `vendorId` and `productId` are authoritative; the index values are used for
fast lookup and are verified against the file.

## Definition essentials

A VIA 3 definition includes:

- `name`, `vendorId`, `productId`
- `matrix` (`rows`, `cols`)
- `layouts.keymap` in KLE (Keyboard Layout Editor) format
- `layouts.labels` for layout-option choices
- `layouts.optionKeys` for options that remove keys
- optional `layouts.keycodes` for split keys
- `layers` metadata
- `encoders` metadata
- `macros` limits
- `menus` for lighting and custom controls
- optional `customKeycodes`

QQVia's parser accepts both VIA 3 files and legacy VIA 2 files that use the
older flat layout format. Unknown JSON fields are ignored; missing optional
fields fall back to protocol-safe defaults.

## Matching a keyboard

QQVia reads the VIA protocol version and uses the USB vendor/product ID from
the HID descriptor. A standalone `--definition` path or the Settings page can
override matching for the current session.

If a keyboard reports a VID/PID that is not in the index, QQVia still connects
and shows its raw matrix, but key labels cannot be drawn from a layout. Import
the manufacturer's definition to get the full interface.

## Adding a definition permanently

1. Import it with **File → Import keyboard definition…** or place the JSON file
   under the user definition directory.
2. If it is not in an index, add an entry to the user `index.json` or use
   **Load definition for this device…** for a one-off session.
3. Press **Reload definition index** in Settings.

For development, add the definition under `definitions/` and regenerate the
index with the helper in `tools/` if present, or add the entry manually.

## Licensing of definitions

Definitions are configuration data collected by the VIA project and keyboard
vendors. They are distributed here under **GPL-3.0-only** to make offline
operation possible, and they are not covered by QQVia's MIT application
license. Each definition remains attributable to its original authors.

- Upstream: <https://github.com/the-via/keyboards>
- License text: [`../LICENSES/GPL-3.0-only.txt`](../LICENSES/GPL-3.0-only.txt)
- Local notes: [`../definitions/README.md`](../definitions/README.md)

The keycode and menu data in `data/keycodes.json` and `data/menus.json` is
likewise VIA/QMK-derived and distributed under GPL-3.0-only.
