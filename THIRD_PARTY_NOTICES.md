# Third-party notices

QQVia is built from two kinds of material with different licenses:

- **Original QQVia code, artwork, documentation, and tooling** are licensed
  under the MIT License. See [`LICENSE`](LICENSE) and
  [`LICENSES/MIT.txt`](LICENSES/MIT.txt).
- **Bundled VIA/QMK-derived keyboard data** is licensed under
  GPL-3.0-only. See [`LICENSES/GPL-3.0-only.txt`](LICENSES/GPL-3.0-only.txt)
  and the notes in [`definitions/README.md`](definitions/README.md) and
  [`data/README.md`](data/README.md).

The MIT code and the GPL data are distributed together. Anyone redistributing
a package that contains both must comply with the MIT terms for the QQVia code
and with GPL-3.0 for the data. The MIT license does not relicense the
GPL-covered data.

## Bundled keyboard definitions

- **Component:** `definitions/` (VIA 3 keyboard definitions and index)
- **Upstream:** <https://github.com/the-via/keyboards>
- **License:** GPL-3.0-only
- **Copyright:** the VIA project and the individual keyboard designers and
  vendors who contributed each definition.

Each definition remains attributable to its original authors. QQVia includes
the definitions unchanged (apart from the generated index) so that keyboards
can be configured offline.

## Keycode and menu data

- **Components:** `data/keycodes.json`, `data/menus.json`
- **Upstream sources:**
  - <https://github.com/the-via/app> (GPL-3.0-only)
  - <https://github.com/qmk/qmk_firmware> (GPL-2.0-or-later)
- **License used here:** GPL-3.0-only

These files describe VIA/QMK keycodes, lighting controls, and menu structure.
They are derived from the VIA and QMK projects and are therefore distributed
under GPL-3.0-only, not under the MIT license that covers the QQVia
application code.

## Qt

- **Components:** Qt 6 Core, Gui, Widgets, SVG, platform plugins, and related
  shared libraries bundled in the AppImage.
- **License:** LGPL-3.0-only, or GPL-3.0-only, or a commercial Qt license.
  QQVia uses the LGPLv3 option.
- **Upstream:** <https://www.qt.io/> and <https://code.qt.io/>
- **Source code:** <https://download.qt.io/official_releases/qt/>

Qt is dynamically linked. The AppImage keeps the Qt libraries as separate
shared objects so they can be replaced by compatible versions. The Qt
copyright notices and license texts are included in
[`LICENSES/LGPL-3.0-only.txt`](LICENSES/LGPL-3.0-only.txt).

## musl runtime libraries

The optional `x86_64-musl` and `aarch64-musl` AppImages are built against musl
and bundle the musl C library and loader so that they do not depend on the host
C library. This component is dynamically linked and unmodified, and keeps its
upstream license:

- **musl** — MIT — <https://musl.libc.org/>

The `aarch64-musl` AppImage also bundles the Mesa EGL/GLES stack (including
LLVM) to match its distribution Qt:

- **Mesa** — MIT — <https://www.mesa3d.org/>
- **LLVM** — Apache-2.0 WITH LLVM-exception — <https://llvm.org/>

The `x86_64-musl` build uses a custom Qt without OpenGL, EGL, Vulkan, ICU, or
CUPS, so it does not carry Mesa, LLVM, ICU, or OpenSSL. Both variants carry Qt
and the other system-library dependencies described above and in their
AppImage manifests. Their license texts are available from the respective
upstream projects.

## AppImage runtime

- **Component:** the type-2 AppImage runtime embedded at the start of the
  AppImage file.
- **License:** MIT
- **Upstream:** <https://github.com/AppImage/type2-runtime>

The AppImage runtime is only present in the packaged AppImage, not in the
source tree.
