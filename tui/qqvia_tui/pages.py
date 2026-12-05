# QQVia TUI - application pages
# Copyright (C) 2026 QQVia contributors
# SPDX-License-Identifier: MIT
"""Keymap, Layout, Macros, Lighting, Tester and Settings pages."""

from __future__ import annotations

import curses
import math
import time
from dataclasses import dataclass, field
from typing import Any, Callable, Dict, List, Optional, Tuple

from . import macros as macro_mod
from .definitions import Definition, Layout, LayoutKey
from .helpers import (
    byte_string,
    decode_label_text,
    evaluate_show_if,
    format_firmware_version,
    format_uptime,
    layout_choice_count,
    layout_group_count,
    numeric_value,
    pack_layout_options,
    unpack_layout_options,
)
from .keycodes import KeycodeDatabase
from .modals import (
    ConfirmModal,
    KeycodePickerModal,
    LogModal,
    PromptModal,
    parse_keycode_expression,
)
from .textfield import TextField
from .ui import Hotspot, Screen, compact, pad_text, text_width, truncate, wrap_text
from .via import ViaError


def _mods_text() -> str:
    return "Ctrl+Q quit · F1 help · F2 log · Ctrl+D device · Tab pages"


class Page:
    name = ""
    index = 0

    def __init__(self, app: Any) -> None:
        self.app = app

    @property
    def db(self) -> KeycodeDatabase:
        return self.app.runtime.db

    @property
    def protocol(self) -> int:
        return self.app.protocol

    def add_hotspot(
        self,
        x: int,
        y: int,
        w: int,
        h: int,
        ident: str,
        on_click: Optional[Callable[[], None]] = None,
        on_double: Optional[Callable[[], None]] = None,
        on_wheel: Optional[Callable[[int], None]] = None,
    ) -> None:
        self.app.add_hotspot(x, y, w, h, ident, on_click, on_double, on_wheel)

    def render(self, screen: Screen, rect: Tuple[int, int, int, int]) -> None:
        pass

    def handle_key(self, ch: Any) -> bool:
        return False

    def on_wheel(self, direction: int, mx: int, my: int) -> bool:
        return False

    def on_enter(self) -> None:
        pass

    def hints(self) -> str:
        return _mods_text()


# ---------------------------------------------------------------------------
# Keyboard canvas
# ---------------------------------------------------------------------------

@dataclass
class KeyItem:
    key: LayoutKey
    kind: str  # "key" or "encoder"
    x: int
    y: int
    w: int
    h: int
    row: int = -1
    col: int = -1
    encoder: int = -1


class KeyboardCanvas:
    def __init__(self, app: Any) -> None:
        self.app = app

    @property
    def db(self) -> KeycodeDatabase:
        return self.app.runtime.db

    @property
    def protocol(self) -> int:
        return self.app.protocol

    def render(
        self,
        screen: Screen,
        rect: Tuple[int, int, int, int],
        layout: Layout,
        keymap: List[int],
        layer: int,
        options: Dict[int, int],
        selection: Optional["Selection"],
        interactive: bool,
        pressed: Optional[set] = None,
        page: Optional[Page] = None,
    ) -> List[KeyItem]:
        rx, ry, rw, rh = rect
        if rw < 8 or rh < 3:
            return []
        width = max(0.1, layout.width)
        height = max(0.1, layout.height)
        avail_w = max(1, rw - 2)
        avail_h = max(1, rh - 1)
        # Snap the layout grid to whole character cells so every 1u key has
        # exactly the same height and width.  Without this, fractional unit
        # positions turn into 3- or 4-row caps depending on rounding, which
        # made some rows look squashed and others stretched.
        cap_h = int(avail_h / height)
        unit_w = int(avail_w / width)
        cap_h = max(2, min(5, cap_h, unit_w))
        unit_w = max(3, min(unit_w, cap_h * 2))
        scale_y = float(cap_h)
        scale_x = float(unit_w)
        used_w = width * scale_x
        used_h = height * scale_y
        off_x = rx + max(0, int((rw - used_w) * 0.5))
        off_y = ry + max(0, int((rh - used_h) * 0.5))

        def snap(value: float) -> int:
            # Round half up rather than Python's banker's rounding: at an odd
            # unit width, adjacent 1u keys would otherwise alternate between
            # 6- and 8-column caps.
            return int(math.floor(value + 0.5))

        visible = layout.visible_keys(options)
        custom_names = self.app.definition.custom_keycode_names() if self.app.definition else []
        macro_names = [f"M{i}" for i in range(self.app.state.macro_count)]
        items: List[KeyItem] = []
        pressed = pressed or set()

        for key in visible:
            if not key.is_matrix_key() and not key.is_encoder():
                continue
            min_x, min_y, max_x, max_y = key.bounds()
            x0 = snap(off_x + min_x * scale_x)
            y0 = snap(off_y + min_y * scale_y)
            x1 = snap(off_x + max_x * scale_x) - 1
            y1 = snap(off_y + max_y * scale_y) - 1
            x0 = max(rx, min(rx + rw - 1, x0))
            y0 = max(ry, min(ry + rh - 1, y0))
            x1 = max(x0 + 1, min(rx + rw - 1, x1))
            y1 = max(y0, min(ry + rh - 1, y1))
            w = max(2, x1 - x0 + 1)
            h = max(1, y1 - y0 + 1)
            if x0 + w > rx + rw:
                w = rx + rw - x0
            if y0 + h > ry + rh:
                h = ry + rh - y0
            if w < 2 or h < 1:
                continue

            if key.is_encoder():
                values = self.app.encoder_values
                if 0 <= layer < len(values) and 0 <= key.encoder < len(values[layer]):
                    ccw, cw = values[layer][key.encoder]
                else:
                    ccw = cw = 0
                labels = [
                    compact(self.db.label(ccw, self.protocol, custom_names, macro_names), "/"),
                    compact(self.db.label(cw, self.protocol, custom_names, macro_names), "/"),
                ]
            else:
                index = key.row * self.app.cols + key.col
                value = keymap[index] if 0 <= index < len(keymap) else 0
                labels = [compact(
                    self.db.label(value, self.protocol, custom_names, macro_names), "/"
                )]

            is_selected = bool(
                selection
                and (
                    (selection.kind == "encoder" and key.is_encoder() and selection.encoder == key.encoder)
                    or (
                        selection.kind == "key"
                        and key.is_matrix_key()
                        and selection.row == key.row
                        and selection.col == key.col
                    )
                )
            )
            is_pressed = key.is_matrix_key() and (key.row, key.col) in pressed
            if is_selected:
                style = "key_selected"
            elif is_pressed:
                style = "pressed"
            else:
                style = {
                    "mod": "key_mod",
                    "accent": "key_accent",
                }.get(key.color, "key_alpha")

            self._draw_key(screen, x0, y0, w, h, labels, style, is_selected)

            item = KeyItem(
                key=key,
                kind="encoder" if key.is_encoder() else "key",
                x=x0, y=y0, w=w, h=h,
                row=key.row, col=key.col, encoder=key.encoder,
            )
            items.append(item)
            if interactive and page is not None:
                page.add_hotspot(
                    x0, y0, w, h, f"key.{key.row}.{key.col}.{key.encoder}",
                    on_click=lambda item=item: page.select_item(item),
                    on_double=lambda item=item: page.activate_item(item),
                )
        return items

    def _draw_key(
        self,
        screen: Screen,
        x: int,
        y: int,
        w: int,
        h: int,
        labels: List[str],
        style: str,
        selected: bool,
    ) -> None:
        if h < 2 or w < 3:
            screen.fill(y, x, h, w, " ", style)
            if labels and w >= 1:
                screen.put(y, x, pad_text(labels[0], w, "center"), style)
            return

        if h == 2:
            # Tiny terminals: skip the frame so the legend stays readable
            # instead of disappearing into an empty interior.
            screen.fill(y, x, h, w, " ", style)
            label = labels[0] if labels else ""
            screen.put(y, x, pad_text(truncate(label, w), w, "center"), style)
            return

        screen.fill(y, x, h, w, " ", style)
        screen.put(y, x, "┌" + "─" * (w - 2) + "┐", style)
        screen.put(y + h - 1, x, "└" + "─" * (w - 2) + "┘", style)
        for row in range(y + 1, y + h - 1):
            screen.put(row, x, "│", style)
            screen.put(row, x + w - 1, "│", style)

        interior_h = h - 2
        if interior_h <= 0:
            return
        if len(labels) > 1 and interior_h >= 2:
            text = labels[0]
            screen.put(y + 1, x + 1, pad_text(truncate(text, w - 2), w - 2, "center"), style)
            text = labels[1]
            screen.put(y + h - 2, x + 1, pad_text(truncate(text, w - 2), w - 2, "center"), style)
        else:
            label = labels[0] if labels else ""
            mid = y + 1 + (interior_h - 1) // 2
            screen.put(mid, x + 1, pad_text(truncate(label, w - 2), w - 2, "center"), style)


# ---------------------------------------------------------------------------
# Keymap page
# ---------------------------------------------------------------------------

@dataclass
class Selection:
    kind: str = "key"
    row: int = -1
    col: int = -1
    encoder: int = -1
    direction: int = 0


class KeymapPage(Page):
    name = "Keymap"

    def __init__(self, app: Any) -> None:
        super().__init__(app)
        self.selection: Optional[Selection] = None
        self.items: List[KeyItem] = []
        self.layer = 0

    def on_enter(self) -> None:
        self.layer = max(0, min(self.layer, max(0, self.app.layer_count - 1)))

    def _ensure_selection(self) -> None:
        if not self.items:
            self.selection = None
            return
        if self.selection is not None:
            for item in self.items:
                if self.selection.kind == "encoder" and item.kind == "encoder" and item.encoder == self.selection.encoder:
                    return
                if (
                    self.selection.kind == "key"
                    and item.kind == "key"
                    and item.row == self.selection.row
                    and item.col == self.selection.col
                ):
                    return
        first = next((item for item in self.items if item.kind == "key"), self.items[0])
        self.select_item(first)

    def select_item(self, item: KeyItem) -> None:
        if item.kind == "encoder":
            if self.selection and self.selection.kind == "encoder" and self.selection.encoder == item.encoder:
                pass
            self.selection = Selection(kind="encoder", encoder=item.encoder)
        else:
            self.selection = Selection(kind="key", row=item.row, col=item.col)
        self.app.request_redraw()

    def activate_item(self, item: KeyItem) -> None:
        self.select_item(item)
        self.open_picker()

    def _current_item(self) -> Optional[KeyItem]:
        if self.selection is None:
            return None
        for item in self.items:
            if self.selection.kind == "encoder":
                if item.kind == "encoder" and item.encoder == self.selection.encoder:
                    return item
            elif item.kind == "key" and item.row == self.selection.row and item.col == self.selection.col:
                return item
        return None

    def current_value(self) -> Optional[int]:
        if not self.app.connected or not self.app.valid:
            return None
        if self.selection is None:
            return None
        if self.selection.kind == "encoder":
            values = self.app.encoder_values
            if 0 <= self.layer < len(values) and 0 <= self.selection.encoder < len(values[self.layer]):
                return values[self.layer][self.selection.encoder][self.selection.direction]
            return 0
        values = self.app.keymap
        index = self.selection.row * self.app.cols + self.selection.col
        if 0 <= self.layer < len(values) and 0 <= index < len(values[self.layer]):
            return values[self.layer][index]
        return 0

    def assign(self, value: int) -> None:
        if not self.app.client or self.selection is None:
            return
        try:
            if self.selection.kind == "encoder":
                self.app.client.write_encoder(
                    self.layer, self.selection.encoder, self.selection.direction == 1, value
                )
                while len(self.app.encoder_values) <= self.layer:
                    self.app.encoder_values.append([])
                layer_values = self.app.encoder_values[self.layer]
                while len(layer_values) <= self.selection.encoder:
                    layer_values.append((0, 0))
                ccw, cw = layer_values[self.selection.encoder]
                layer_values[self.selection.encoder] = (
                    (value, cw) if self.selection.direction == 0 else (ccw, value)
                )
                target = f"encoder {self.selection.encoder} {'CW' if self.selection.direction else 'CCW'}"
            else:
                self.app.client.write_keycode(
                    self.layer, self.selection.row, self.selection.col, value
                )
                index = self.selection.row * self.app.cols + self.selection.col
                if 0 <= self.layer < len(self.app.keymap) and 0 <= index < len(self.app.keymap[self.layer]):
                    self.app.keymap[self.layer][index] = value
                target = f"R{self.selection.row} C{self.selection.col}"
            label = compact(self.db.label(value, self.protocol, self.app.custom_names(), self.app.macro_names()), "/")
            self.app.set_status(f"{target} → {label}", "ok")
        except ViaError as exc:
            self.app.set_status(str(exc), "bad")

    def clear(self) -> None:
        if self.selection is None:
            return
        self.assign(0)

    def open_picker(self) -> None:
        if not self.app.connected or not self.app.valid:
            self.app.set_status("Connect a keyboard first.", "warn")
            return
        current = self.current_value()
        if current is None:
            return
        self.app.open_modal(KeycodePickerModal(self.app, self.assign, current))

    def open_advanced(self) -> None:
        if not self.app.connected or not self.app.valid:
            return
        current = self.current_value() or 0
        initial = self.db.advanced_expression(current, self.protocol) or self.db.code_for(current, self.protocol)
        if not initial:
            initial = f"0x{current:04X}"

        def validate(text: str) -> Optional[str]:
            _value, error = parse_keycode_expression(self.db, self.protocol, text)
            return error or None

        def submit(text: str) -> None:
            value, _error = parse_keycode_expression(self.db, self.protocol, text)
            if value is not None:
                self.assign(value)

        self.app.open_modal(PromptModal(
            self.app,
            "Advanced keycode",
            "Expression (KC_A, MO(1), MT(MOD_LCTL, KC_A), 0x1234):",
            initial=initial,
            validator=validate,
            on_submit=submit,
            hint="Parsed with the VIA expression grammar.",
        ))

    def set_layer(self, layer: int) -> None:
        if self.app.layer_count <= 0:
            return
        self.layer = max(0, min(layer, self.app.layer_count - 1))
        self.app.request_redraw()

    def render(self, screen: Screen, rect: Tuple[int, int, int, int]) -> None:
        x, y, w, h = rect
        screen.put(y, x, "Keymap", "title")
        if not self.app.connected:
            self._message(screen, rect, "No keyboard connected", "Press Ctrl+D or use Settings to connect a device.")
            return
        if not self.app.valid:
            self._message(screen, rect, "No matching definition", self.app.definition.error or "Import a definition from Settings.")
            return
        if not self.app.keymap:
            self._message(screen, rect, "Keymap not loaded", "Press Ctrl+R to reload from the keyboard.")
            return

        # Layer pills.
        pill_x = x + 9
        screen.put(y, pill_x, "Layer", "dim")
        pill_x += 6
        for layer in range(max(1, self.app.layer_count)):
            label = f" {layer} "
            active = layer == self.layer
            bw = text_width(label)
            screen.put(y, pill_x, label, "selected" if active else "field")
            li = layer
            self.add_hotspot(pill_x, y, bw, 1, f"km.layer.{layer}", lambda i=li: self.set_layer(i))
            pill_x += bw + 1
        screen.put(y, x + w - 19, "S save · L load", "dim")

        sidebar_w = 30 if w >= 104 else (26 if w >= 86 else 0)
        key_area_w = w - sidebar_w - (2 if sidebar_w else 0)
        key_rect = (x, y + 2, key_area_w, h - 2)
        canvas = KeyboardCanvas(self.app)
        self.items = canvas.render(
            screen,
            key_rect,
            self.app.definition.layout,
            self.app.keymap[self.layer] if self.layer < len(self.app.keymap) else [],
            self.layer,
            self.app.options,
            self.selection,
            True,
            page=self,
        )
        self._ensure_selection()

        if sidebar_w:
            self._render_sidebar(screen, (x + key_area_w + 2, y + 1, sidebar_w, h - 1))
        else:
            self._render_compact(screen, (x, y + h - 2, w, 2))

    def _message(self, screen: Screen, rect: Tuple[int, int, int, int], title: str, detail: str) -> None:
        x, y, w, h = rect
        cy = y + h // 2 - 1
        screen.put(cy, x, pad_text(title, w, "center"), "title")
        screen.put(cy + 1, x, pad_text(truncate(detail, w - 4), w, "center"), "dim")

    def _render_compact(self, screen: Screen, rect: Tuple[int, int, int, int]) -> None:
        x, y, w, h = rect
        item = self._current_item()
        if item is None:
            return
        value = self.current_value() or 0
        label = compact(self.db.label(value, self.protocol, self.app.custom_names(), self.app.macro_names()), "/")
        text = f"{'Encoder' if item.kind == 'encoder' else f'R{item.row} C{item.col}'}: {label}"
        screen.put(y, x, pad_text(text, w), "selected")
        screen.put(y + 1, x, "Enter change · A advanced · C clear · D direction", "dim")

    def _render_sidebar(self, screen: Screen, rect: Tuple[int, int, int, int]) -> None:
        x, y, w, h = rect
        screen.box(y, x, h, w, "border", "Selection", "title")
        item = self._current_item()
        cy = y + 2
        if item is None:
            screen.put(cy, x + 2, "No key selected", "dim")
            return
        if item.kind == "encoder":
            screen.put(cy, x + 2, f"Encoder {item.encoder}", "text")
            cy += 1
            values = self.app.encoder_values
            pair = (0, 0)
            if 0 <= self.layer < len(values) and item.encoder < len(values[self.layer]):
                pair = values[self.layer][item.encoder]
            for direction, (caption, value) in enumerate((("CCW", pair[0]), ("CW", pair[1]))):
                label = compact(self.db.label(value, self.protocol, self.app.custom_names(), self.app.macro_names()), "/")
                active = self.selection is not None and self.selection.direction == direction
                screen.put(cy, x + 2, pad_text(f"{caption}  {label}", w - 4), "selected" if active else "text")
                self.add_hotspot(x + 2, cy, w - 4, 1, f"km.direction.{direction}", lambda d=direction: self._set_direction(d))
                cy += 1
            cy += 1
            screen.put(cy, x + 2, "D switches direction", "dim")
            cy += 2
        else:
            screen.put(cy, x + 2, f"Matrix  R{item.row} C{item.col}", "text")
            cy += 1
            value = self.current_value() or 0
            label = compact(self.db.label(value, self.protocol, self.app.custom_names(), self.app.macro_names()), "/")
            screen.put(cy, x + 2, pad_text(label, w - 4), "accent")
            cy += 1
            code = self.db.code_for(value, self.protocol)
            code_text = code or f"0x{value:04X}"
            screen.put(cy, x + 2, pad_text(code_text, w - 4), "dim")
            cy += 2

        buttons = [
            ("Change key…", self.open_picker, "selected"),
            ("Advanced…", self.open_advanced, "field"),
            ("Clear", self.clear, "field"),
            ("Save layout…", self.app.save_layout_prompt, "field"),
            ("Load layout…", self.app.load_layout_prompt, "field"),
        ]
        for label, callback, style in buttons:
            if cy + 1 >= y + h:
                break
            screen.button(cy, x + 2, w - 4, label, style)
            self.add_hotspot(x + 2, cy, w - 4, 1, f"km.btn.{label}", callback)
            cy += 1

    def _set_direction(self, direction: int) -> None:
        if self.selection and self.selection.kind == "encoder":
            self.selection.direction = direction
            self.app.request_redraw()

    def _move(self, direction: str) -> None:
        current = self._current_item()
        if current is None or not self.items:
            return
        cx = current.x + current.w / 2
        cy = current.y + current.h / 2
        best = None
        best_score = float("inf")
        for item in self.items:
            if item is current:
                continue
            ix = item.x + item.w / 2
            iy = item.y + item.h / 2
            dx = ix - cx
            dy = iy - cy
            if direction == "left" and dx >= -0.1:
                continue
            if direction == "right" and dx <= 0.1:
                continue
            if direction == "up" and dy >= -0.1:
                continue
            if direction == "down" and dy <= 0.1:
                continue
            if direction in ("left", "right"):
                score = abs(dx) + abs(dy) * 2.5
            else:
                score = abs(dy) * 2.5 + abs(dx)
            if score < best_score:
                best_score = score
                best = item
        if best:
            self.select_item(best)

    def handle_key(self, ch: Any) -> bool:
        if self.app.layer_count <= 0:
            return False
        if ch == curses.KEY_LEFT:
            self._move("left")
            return True
        if ch == curses.KEY_RIGHT:
            self._move("right")
            return True
        if ch == curses.KEY_UP:
            self._move("up")
            return True
        if ch == curses.KEY_DOWN:
            self._move("down")
            return True
        if ch in (10, 13, curses.KEY_ENTER):
            self.open_picker()
            return True
        if ch in ("a", "A"):
            self.open_advanced()
            return True
        if ch in ("c", "C"):
            self.clear()
            return True
        if ch in ("d", "D"):
            if self.selection and self.selection.kind == "encoder":
                self.selection.direction = 1 - self.selection.direction
            return True
        if ch in ("[", curses.KEY_PPAGE):
            self.set_layer(self.layer - 1)
            return True
        if ch in ("]", curses.KEY_NPAGE):
            self.set_layer(self.layer + 1)
            return True
        if ch in ("s", "S"):
            self.app.save_layout_prompt()
            return True
        if ch in ("l", "L"):
            self.app.load_layout_prompt()
            return True
        return False

    def on_wheel(self, direction: int, mx: int, my: int) -> bool:
        self.set_layer(self.layer + direction)
        return True

    def hints(self) -> str:
        return "↑↓←→ select · Enter keycode · A advanced · C clear · [ ] layer · D encoder · S/L file"


# ---------------------------------------------------------------------------
# Layout page
# ---------------------------------------------------------------------------

class LayoutPage(Page):
    name = "Layout"

    def __init__(self, app: Any) -> None:
        super().__init__(app)
        self.offset = 0
        self.focus = 0
        self.rows_rect: List[Tuple[int, int, int, int]] = []

    def _groups(self) -> int:
        return layout_group_count(self.app.definition) if self.app.valid else 0

    def _set_choice(self, group: int, choice: int) -> None:
        if not self.app.connected or not self.app.valid:
            return
        choices = layout_choice_count(self.app.definition, group)
        if choices <= 0:
            return
        choice = max(0, min(choices - 1, choice))
        self.app.options[group] = choice
        try:
            self.app.client.write_layout_options(pack_layout_options(self.app.definition, self.app.options))
            labels = self.app.definition.layout_labels[group]
            label = labels[choice + 1] if choice + 1 < len(labels) else str(choice)
            self.app.set_status(f"{labels[0]}: {label}", "ok")
        except ViaError as exc:
            self.app.set_status(str(exc), "bad")
        self.app.request_redraw()

    def _cycle(self, group: int, delta: int) -> None:
        choices = layout_choice_count(self.app.definition, group)
        if choices <= 0:
            return
        current = int(self.app.options.get(group, 0))
        self._set_choice(group, (current + delta) % choices)

    def render(self, screen: Screen, rect: Tuple[int, int, int, int]) -> None:
        x, y, w, h = rect
        screen.put(y, x, "Layout", "title")
        if not self.app.connected:
            screen.put(y + 2, x, "Connect a keyboard to preview its physical layout.", "dim")
            return
        if not self.app.valid:
            screen.put(y + 2, x, truncate(self.app.definition.error or "No definition.", w), "bad")
            return

        groups = self._groups()
        wide = w >= 112 and groups > 0
        if wide:
            preview_w = int(w * 0.58)
            preview_rect = (x, y + 2, preview_w - 2, h - 2)
            options_rect = (x + preview_w, y + 2, w - preview_w, h - 2)
        elif groups > 0:
            preview_h = max(6, int((h - 2) * 0.54))
            preview_rect = (x, y + 2, w, preview_h)
            options_rect = (x, y + 2 + preview_h + 1, w, h - preview_h - 3)
        else:
            preview_rect = (x, y + 2, w, h - 2)
            options_rect = None

        screen.box(preview_rect[1], preview_rect[0], preview_rect[3], preview_rect[2], "border", "Preview", "title")
        inner = (preview_rect[0] + 1, preview_rect[1] + 1, max(1, preview_rect[2] - 2), max(1, preview_rect[3] - 2))
        KeyboardCanvas(self.app).render(
            screen, inner, self.app.definition.layout,
            self.app.keymap[0] if self.app.keymap else [],
            0, self.app.options, None, False,
        )

        if groups <= 0:
            screen.put(y + h - 1, x, "This keyboard has no layout options.", "dim")
            return
        if options_rect is None:
            return
        self._render_options(screen, options_rect, groups)

    def _render_options(self, screen: Screen, rect: Tuple[int, int, int, int], groups: int) -> None:
        x, y, w, h = rect
        screen.box(y, x, h, w, "border", "Layout options", "title")
        body_y = y + 1
        body_h = h - 2
        row_h = 2
        total = groups * row_h
        self.offset = max(0, min(self.offset, max(0, total - body_h)))
        self.rows_rect = []
        for group in range(groups):
            row_index = group * row_h - self.offset
            if row_index + row_h <= 0:
                continue
            ry = body_y + row_index
            if ry >= body_y + body_h:
                break
            labels = self.app.definition.layout_labels[group]
            title = labels[0] if labels else f"Group {group}"
            if ry >= body_y:
                screen.put(ry, x + 2, truncate(title, w - 4), "accent" if group == self.focus else "text")
                # Register the title row first; choice hotspots are added
                # afterwards and therefore take precedence when hit-testing.
                self.add_hotspot(
                    x + 1, ry, w - 2, 1, f"layout.row.{group}",
                    lambda g=group: self._focus(g),
                )
            if ry + 1 < body_y + body_h:
                px = x + 2
                current = int(self.app.options.get(group, 0))
                for choice in range(max(0, len(labels) - 1)):
                    text = labels[choice + 1] if choice + 1 < len(labels) else str(choice)
                    label = f" {text} "
                    bw = max(5, text_width(label))
                    active = choice == current
                    if px + bw >= x + w - 1:
                        break
                    screen.put(ry + 1, px, pad_text(label, bw), "selected" if active else "field")
                    gi, ci = group, choice
                    self.add_hotspot(px, ry + 1, bw, 1, f"layout.{group}.{choice}", lambda g=gi, c=ci: self._set_choice(g, c))
                    px += bw + 1
            self.rows_rect.append((x, ry, w - 2, row_h))
        screen.scrollbar(body_y, x + w - 2, body_h, self.offset, total, body_h, "accent")
        screen.put(y + h - 1, x + 2, "Click a choice to write it to the keyboard.", "dim")

    def _focus(self, group: int) -> None:
        self.focus = max(0, min(self._groups() - 1, group))

    def handle_key(self, ch: Any) -> bool:
        groups = self._groups()
        if groups <= 0:
            return False
        if ch == curses.KEY_UP:
            self.focus = max(0, self.focus - 1)
            self.offset = min(self.offset, self.focus * 2)
            return True
        if ch == curses.KEY_DOWN:
            self.focus = min(groups - 1, self.focus + 1)
            return True
        if ch == curses.KEY_LEFT:
            self._cycle(self.focus, -1)
            return True
        if ch == curses.KEY_RIGHT:
            self._cycle(self.focus, 1)
            return True
        if ch in (10, 13, curses.KEY_ENTER):
            self._cycle(self.focus, 1)
            return True
        if ch == curses.KEY_PPAGE:
            self.offset = max(0, self.offset - 4)
            return True
        if ch == curses.KEY_NPAGE:
            self.offset += 4
            return True
        return False

    def on_wheel(self, direction: int, mx: int, my: int) -> bool:
        self.offset = max(0, self.offset + direction * 2)
        return True

    def hints(self) -> str:
        return "↑↓ option · ←→ change · Enter cycle · click choices · wheel scroll"


# ---------------------------------------------------------------------------
# Macros page
# ---------------------------------------------------------------------------

class MacrosPage(Page):
    name = "Macros"

    def __init__(self, app: Any) -> None:
        super().__init__(app)
        self.slot = 0
        self.focus = "list"
        self.field = TextField()
        self.texts: List[str] = []
        self.synced_epoch = -1
        self.error = ""
        self.offset = 0
        self.list_rect = (0, 0, 0, 0)
        self.field_rect = (0, 0, 0, 0)

    def on_enter(self) -> None:
        if self.synced_epoch != self.app.data_epoch:
            self.sync_from_app()
        if self.app.state.macro_count <= 0:
            self.texts = []
            return
        self.slot = max(0, min(self.slot, self.app.state.macro_count - 1))
        if not self.texts:
            self.sync_from_app()
        self._load_slot()

    def sync_from_app(self) -> None:
        count = max(0, self.app.state.macro_count)
        self.texts = [macro_mod.to_expression(seq) for seq in self.app.macros[:count]]
        while len(self.texts) < count:
            self.texts.append("")
        self.synced_epoch = self.app.data_epoch
        self.slot = max(0, min(self.slot, max(0, count - 1)))
        self._load_slot()

    def _save_field(self) -> None:
        if 0 <= self.slot < len(self.texts):
            self.texts[self.slot] = self.field.text

    def _load_slot(self) -> None:
        text = self.texts[self.slot] if 0 <= self.slot < len(self.texts) else ""
        self.field.set_text(text)
        self.error = ""

    def _select_slot(self, slot: int) -> None:
        self._save_field()
        self.slot = max(0, min(slot, max(0, len(self.texts) - 1)))
        self._load_slot()
        self.app.request_redraw()

    def _parse_selected(self) -> Optional[macro_mod.MacroSequence]:
        sequence, error = macro_mod.parse_expression(self.field.text)
        self.error = error
        return sequence

    def _preview(self, text: str) -> str:
        sequence, error = macro_mod.parse_expression(text)
        if error:
            return "invalid: " + error
        return macro_mod.preview(sequence or [], 46)

    def apply(self) -> None:
        if not self.app.client or not self.app.state.macros_supported:
            self.app.set_status("This keyboard does not support macros.", "warn")
            return
        self._save_field()
        parsed: macro_mod.MacroList = []
        for index, text in enumerate(self.texts):
            sequence, error = macro_mod.parse_expression(text)
            if error:
                self.error = f"M{index}: {error}"
                self.app.set_status(self.error, "bad")
                return
            parsed.append(sequence or [])
        buffer = macro_mod.to_buffer(parsed, self.protocol, self.db)
        if len(buffer) > self.app.state.macro_buffer_size:
            self.error = f"Macros need {len(buffer)} B, buffer is {self.app.state.macro_buffer_size} B."
            self.app.set_status(self.error, "bad")
            return
        try:
            self.app.client.write_macro_buffer(buffer)
            self.app.macros = parsed
            self.error = ""
            self.app.set_status(f"Wrote {len(parsed)} macro slots to the keyboard.", "ok")
        except ViaError as exc:
            self.error = str(exc)
            self.app.set_status(str(exc), "bad")

    def revert(self) -> None:
        self.sync_from_app()
        self.app.set_status("Macro editor reverted.", "info")

    def clear_slot(self) -> None:
        self.field.clear()
        self._save_field()
        self.error = ""
        self.app.set_status(f"M{self.slot} cleared (not sent yet).", "info")

    def insert_keycode(self) -> None:
        def insert(value: int) -> None:
            code = self.db.code_for(value, self.protocol)
            if not code:
                code = self.db.advanced_expression(value, self.protocol)
            if not code:
                self.app.set_status(f"0x{value:04X} cannot be written in a macro.", "warn")
                return
            self.field.insert("{" + code + "}")
            self.focus = "editor"
            self._save_field()

        current = 0
        self.app.open_modal(KeycodePickerModal(self.app, insert, current, title="Insert macro keycode"))

    def render(self, screen: Screen, rect: Tuple[int, int, int, int]) -> None:
        x, y, w, h = rect
        screen.put(y, x, "Macros", "title")
        if not self.app.connected:
            screen.put(y + 2, x, "Connect a keyboard to edit macros.", "dim")
            return
        if not self.app.state.macros_supported:
            screen.put(y + 2, x, "This keyboard reports no macro support.", "dim")
            return
        if not self.texts:
            self.sync_from_app()

        count = len(self.texts)
        screen.put(y, x + 8, f"{count} slots · buffer {self.app.state.macro_buffer_size} B", "dim")
        left_w = 32 if w >= 96 else max(20, w // 3)
        left = (x, y + 2, left_w, h - 2)
        right = (x + left_w + 2, y + 2, w - left_w - 2, h - 2)
        self._render_list(screen, left)
        self._render_editor(screen, right)

    def _render_list(self, screen: Screen, rect: Tuple[int, int, int, int]) -> None:
        x, y, w, h = rect
        screen.box(y, x, h, w, "border", "Slots", "title")
        body_y = y + 1
        body_h = h - 2
        count = len(self.texts)
        if self.slot < self.offset:
            self.offset = self.slot
        if self.slot >= self.offset + body_h:
            self.offset = self.slot - body_h + 1
        self.offset = max(0, min(self.offset, max(0, count - body_h)))
        for row in range(body_h):
            index = self.offset + row
            if index >= count:
                break
            active = index == self.slot
            preview = self._preview(self.texts[index])
            text = f"M{index}  {preview}"
            screen.put(body_y + row, x + 1, pad_text(truncate(text, w - 2), w - 2), "selected" if active else "text")
            idx = index
            self.add_hotspot(x + 1, body_y + row, w - 2, 1, f"macro.slot.{index}", lambda i=idx: self._select_slot(i), lambda i=idx: self._edit_slot(i))
        screen.scrollbar(body_y, x + w - 2, body_h, self.offset, count, body_h, "accent")
        self.list_rect = rect

    def _edit_slot(self, index: int) -> None:
        self._select_slot(index)
        self.focus = "editor"

    def _render_editor(self, screen: Screen, rect: Tuple[int, int, int, int]) -> None:
        x, y, w, h = rect
        screen.box(y, x, h, w, "border", f"Macro M{self.slot}", "title")
        inner_x = x + 2
        inner_w = w - 4
        field_y = y + 2
        screen.put(field_y - 1, inner_x, "Expression", "dim")
        screen.box(field_y - 1, inner_x - 1, 3, inner_w + 2, "border")
        focused = self.focus == "editor"
        self.field.render(screen, field_y, inner_x, inner_w, focused, "text")
        self.add_hotspot(inner_x - 1, field_y - 1, inner_w + 2, 2, "macro.field", self._focus_editor)
        self.field_rect = (inner_x, field_y, inner_w, 1)

        info_y = field_y + 2
        sequence, error = macro_mod.parse_expression(self.field.text)
        if error:
            screen.put(info_y, inner_x, truncate("✖ " + error, inner_w), "bad")
            screen.put(info_y + 1, inner_x, "Syntax: text, {KC_A}, {+KC_LCTL}, {-KC_LCTL}, {KC_LCTL,KC_C}, {50}", "dim")
        else:
            preview = macro_mod.preview(sequence or [], max(20, inner_w))
            screen.put(info_y, inner_x, truncate("Preview: " + preview, inner_w), "good")
            screen.put(info_y + 1, inner_x, "Syntax: text, {KC_A}, {+KC_LCTL}, {-KC_LCTL}, {KC_LCTL,KC_C}, {50}", "dim")

        button_y = y + h - 2
        buttons = [
            ("Apply all", self.apply, 11),
            ("Revert", self.revert, 9),
            ("Clear", self.clear_slot, 8),
            ("Insert keycode", self.insert_keycode, 16),
        ]
        bx = x + 2
        for label, callback, bw in buttons:
            if bx + bw > x + w - 1:
                break
            screen.button(button_y, bx, bw, label, "selected" if label == "Apply all" else "field")
            self.add_hotspot(bx, button_y, bw, 1, f"macro.btn.{label}", callback)
            bx += bw + 1
        screen.put(y + h - 1, x + 2, "Ctrl+S apply · Tab switch focus · F4 insert · Esc list", "dim")
        self.field_rect = (inner_x - 1, field_y - 1, inner_w + 2, 2)

    def _focus_editor(self) -> None:
        self.focus = "editor"

    def handle_key(self, ch: Any) -> bool:
        if not self.app.connected or not self.app.state.macros_supported:
            return False
        if self.focus == "editor":
            if ch == 19:  # Ctrl+S
                self.apply()
                return True
            if ch == curses.KEY_F4:
                self.insert_keycode()
                return True
            if ch == 27:
                self.focus = "list"
                return True
            if ch == 9:
                self.focus = "list"
                return True
            if ch in (curses.KEY_UP, curses.KEY_DOWN):
                self.focus = "list"
                return True
            if ch in (curses.KEY_BACKSPACE, 8, 127):
                self.field.backspace()
                self._save_field()
                return True
            if ch == curses.KEY_DC:
                self.field.delete()
                self._save_field()
                return True
            if ch == curses.KEY_LEFT:
                self.field.left()
                return True
            if ch == curses.KEY_RIGHT:
                self.field.right()
                return True
            if ch == curses.KEY_HOME:
                self.field.home()
                return True
            if ch == curses.KEY_END:
                self.field.end()
                return True
            if ch == 21:
                self.field.kill_line()
                self._save_field()
                return True
            if isinstance(ch, str) and ch.isprintable():
                self.field.insert(ch)
                self._save_field()
                return True
            return False

        if ch == curses.KEY_UP:
            self._select_slot(self.slot - 1)
            return True
        if ch == curses.KEY_DOWN:
            self._select_slot(self.slot + 1)
            return True
        if ch in (10, 13, curses.KEY_ENTER, 9):
            self.focus = "editor"
            return True
        if ch in ("a", "A"):
            self.apply()
            return True
        if ch in ("c", "C"):
            self.clear_slot()
            return True
        if ch in ("i", "I"):
            self.insert_keycode()
            return True
        if ch in ("r", "R"):
            self.revert()
            return True
        return False

    def on_wheel(self, direction: int, mx: int, my: int) -> bool:
        self._select_slot(self.slot + direction)
        return True

    def hints(self) -> str:
        if self.focus == "editor":
            return "Editing expression · Ctrl+S apply · F4 insert keycode · Esc/Tab slot list"
        return "↑↓ slot · Enter edit · A apply · I insert · C clear · R revert"


# ---------------------------------------------------------------------------
# Lighting & custom page
# ---------------------------------------------------------------------------

@dataclass
class MenuControl:
    label: str
    kind: str
    ident: str = ""
    channel: int = -1
    value_id: int = -1
    options: List[Any] = field(default_factory=list)
    show_if: str = ""
    depth: int = 0

    @property
    def key(self) -> str:
        return f"{self.kind}:{self.channel}:{self.value_id}:{self.ident}:{self.label}"

    @property
    def expected(self) -> int:
        if self.kind == "color" or self.kind == "keycode":
            return 2
        if self.kind == "range" and len(self.options) > 1:
            return 2 if int(self.options[1]) > 255 else 1
        if self.kind == "dropdown":
            values = []
            for option in self.options:
                if isinstance(option, list) and len(option) > 1:
                    try:
                        values.append(int(option[1]))
                    except (TypeError, ValueError):
                        pass
            if values and max(values) > 255:
                return 2
        return 1


@dataclass
class MenuRow:
    kind: str  # "group" or "control"
    label: str
    depth: int = 0
    control: Optional[MenuControl] = None
    key: str = ""


class LightingPage(Page):
    name = "Lighting"

    def __init__(self, app: Any) -> None:
        super().__init__(app)
        self.offset = 0
        self.focus = 0
        self.rows: List[MenuRow] = []
        self.visible_controls: List[MenuControl] = []
        self.epoch = -1

    def on_enter(self) -> None:
        if self.epoch != self.app.data_epoch:
            self.ensure_values(force=True)
            self.epoch = self.app.data_epoch

    def _control_from(self, obj: Dict[str, Any], depth: int) -> MenuControl:
        content = obj.get("content", [])
        ident = ""
        channel = -1
        value_id = -1
        if isinstance(content, list):
            if len(content) >= 3:
                ident = str(content[0])
                try:
                    channel = int(content[1])
                    value_id = int(content[2])
                except (TypeError, ValueError):
                    channel = value_id = -1
            elif len(content) == 1:
                ident = str(content[0])
        options = obj.get("options", [])
        return MenuControl(
            label=str(obj.get("label", "")),
            kind=str(obj.get("type", "")),
            ident=ident,
            channel=channel,
            value_id=value_id,
            options=options if isinstance(options, list) else [],
            show_if=str(obj.get("showIf", "")),
            depth=depth,
        )

    def _walk_controls(self, obj: Dict[str, Any], out: List[MenuControl]) -> None:
        content = obj.get("content", [])
        if not isinstance(content, list):
            return
        for child in content:
            if not isinstance(child, dict):
                continue
            if "type" in child:
                out.append(self._control_from(child, 0))
            elif "content" in child:
                self._walk_controls(child, out)

    def ensure_values(self, force: bool = False) -> None:
        if not self.app.client or not self.app.valid:
            return
        controls: List[MenuControl] = []
        for menu in self.app.definition.raw_menus:
            self._walk_controls(menu, controls)
        for control in controls:
            if control.channel < 0 or control.value_id < 0:
                continue
            key = (control.channel, control.value_id)
            if force:
                self.app.custom_values.pop(key, None)
            if key in self.app.custom_values:
                continue
            try:
                value = self.app.client.get_custom_value(
                    control.channel, control.value_id, control.expected, timeout=0.45
                )
            except ViaError:
                value = b"\0" * control.expected
            self.app.custom_values[key] = value

    def _value_bytes(self, control: MenuControl) -> bytes:
        if control.ident == "id_firmware_version" and (control.channel < 0 or control.value_id < 0):
            return self.app.state.firmware_version.to_bytes(4, "big")
        if control.channel < 0 or control.value_id < 0:
            return b"\0" * control.expected
        value = self.app.custom_values.get((control.channel, control.value_id), b"")
        if len(value) < control.expected:
            value += b"\0" * (control.expected - len(value))
        return value

    def _value(self, control: MenuControl) -> int:
        return numeric_value(self._value_bytes(control))

    def _show_values(self) -> Dict[str, int]:
        values: Dict[str, int] = {"id_firmware_version": self.app.state.firmware_version}
        for (channel, value_id), value in self.app.custom_values.items():
            values[f"id_unknown_{channel}_{value_id}"] = numeric_value(value)
        for row in self._all_controls():
            if row.ident:
                values[row.ident] = self._value(row)
        return values

    def _all_controls(self) -> List[MenuControl]:
        controls: List[MenuControl] = []
        for menu in self.app.definition.raw_menus:
            self._walk_controls(menu, controls)
        return controls

    def _flatten(self) -> List[MenuRow]:
        rows: List[MenuRow] = []
        values = self._show_values()

        def allowed(obj: Dict[str, Any]) -> bool:
            expression = str(obj.get("showIf", ""))
            if not expression.strip():
                return True
            visible, ok = evaluate_show_if(expression, values)
            return visible if ok else True

        def visit(obj: Dict[str, Any], depth: int) -> None:
            if not allowed(obj):
                return
            content = obj.get("content", [])
            if isinstance(content, list):
                for child in content:
                    if not isinstance(child, dict):
                        continue
                    if "type" in child:
                        if not allowed(child):
                            continue
                        control = self._control_from(child, depth)
                        rows.append(MenuRow("control", control.label, depth, control, control.key))
                    elif "content" in child:
                        if not allowed(child):
                            continue
                        label = str(child.get("label", ""))
                        if label:
                            rows.append(MenuRow("group", label, depth, None, f"group:{depth}:{label}"))
                        visit(child, depth + 1)

        for menu in self.app.definition.raw_menus:
            if not isinstance(menu, dict) or not allowed(menu):
                continue
            label = str(menu.get("label", ""))
            if label:
                rows.append(MenuRow("group", label, 0, None, f"group:0:{label}"))
            visit(menu, 1)
        return rows

    def _set_value(self, control: MenuControl, value: int) -> None:
        if not self.app.client:
            return
        width = control.expected
        payload = byte_string(value, width)
        try:
            self.app.client.set_custom_value(control.channel, control.value_id, payload)
            self.app.custom_values[(control.channel, control.value_id)] = payload
            if control.ident:
                self.app.schedule_custom_save()
            self.app.request_redraw()
        except ViaError as exc:
            self.app.set_status(str(exc), "bad")

    def _adjust(self, control: MenuControl, delta: int) -> None:
        if control.kind == "range":
            minimum = int(control.options[0]) if control.options else 0
            maximum = int(control.options[1]) if len(control.options) > 1 else 255
            self._set_value(control, max(minimum, min(maximum, self._value(control) + delta)))
        elif control.kind == "dropdown":
            options = self._dropdown_options(control)
            if not options:
                return
            current = self._value(control)
            index = next((i for i, (_text, value) in enumerate(options) if value == current), 0)
            _text, value = options[(index + delta) % len(options)]
            self._set_value(control, value)
        elif control.kind == "toggle":
            off = int(control.options[0]) if control.options else 0
            on = int(control.options[1]) if len(control.options) > 1 else 1
            self._set_value(control, on if self._value(control) != on else off)
        elif control.kind == "color":
            hue = self._value_bytes(control)[0]
            sat = self._value_bytes(control)[1] if len(self._value_bytes(control)) > 1 else 0
            hue = max(0, min(255, hue + delta * 5))
            self._set_value(control, (hue << 8) | sat)
        elif control.kind == "button":
            value = int(control.options[0]) if control.options else 1
            self._set_value(control, value)

    def _adjust_color_sat(self, control: MenuControl, delta: int) -> None:
        value = self._value_bytes(control)
        hue = value[0]
        sat = value[1] if len(value) > 1 else 0
        sat = max(0, min(255, sat + delta * 5))
        self._set_value(control, (hue << 8) | sat)

    def _dropdown_options(self, control: MenuControl) -> List[Tuple[str, int]]:
        out: List[Tuple[str, int]] = []
        for index, option in enumerate(control.options):
            if isinstance(option, list):
                text = str(option[0]) if option else str(index)
                try:
                    value = int(option[1]) if len(option) > 1 else index
                except (TypeError, ValueError):
                    value = index
            else:
                text = str(option)
                value = index
            out.append((text, value))
        return out

    def _activate(self, control: MenuControl) -> None:
        if control.kind in ("toggle", "button"):
            self._adjust(control, 1)
        elif control.kind == "dropdown":
            self._adjust(control, 1)
        elif control.kind == "keycode":
            current = self._value(control)
            self.app.open_modal(KeycodePickerModal(self.app, lambda value: self._set_value(control, value), current))
        elif control.kind == "range":
            self._adjust(control, 1)

    def render(self, screen: Screen, rect: Tuple[int, int, int, int]) -> None:
        x, y, w, h = rect
        screen.put(y, x, "Lighting & Custom", "title")
        if not self.app.connected:
            screen.put(y + 2, x, "Connect a keyboard to see its lighting and custom controls.", "dim")
            return
        if not self.app.valid:
            screen.put(y + 2, x, truncate(self.app.definition.error or "No definition.", w), "bad")
            return
        self.rows = self._flatten()
        self.visible_controls = [row.control for row in self.rows if row.kind == "control" and row.control]
        if not self.visible_controls:
            screen.put(y + 2, x, "This keyboard has no custom menus in its definition.", "dim")
            return
        screen.put(y, x + 22, f"{len(self.visible_controls)} controls · changes save automatically", "dim")
        panel = (x, y + 2, w, h - 2)
        self._render_rows(screen, panel)
        self.focus = max(0, min(self.focus, len(self.visible_controls) - 1))

    def _render_rows(self, screen: Screen, rect: Tuple[int, int, int, int]) -> None:
        x, y, w, h = rect
        screen.box(y, x, h, w, "border", "Controls", "title")
        body_y = y + 1
        body_h = h - 2
        total = len(self.rows)
        self.offset = max(0, min(self.offset, max(0, total - body_h)))
        control_index = 0
        focused_control = self.visible_controls[self.focus] if self.visible_controls else None
        for row_index, row in enumerate(self.rows):
            row_y = body_y + row_index - self.offset
            if row_y < body_y or row_y >= body_y + body_h:
                if row.kind == "control":
                    control_index += 1
                continue
            if row.kind == "group":
                indent = 2 + row.depth * 2
                screen.put(row_y, x + indent, truncate(row.label, w - indent - 2), "group")
                continue
            control = row.control
            if control is None:
                continue
            focused = control is focused_control
            # Row focus hotspot first; control-specific hotspots are added by
            # _render_control afterwards and win the reversed hit-test.
            ci = control_index
            self.add_hotspot(
                x + 1, row_y, w - 2, 1, f"light.row.{control_index}",
                lambda i=ci: self._focus_control(i),
            )
            self._render_control(screen, x, row_y, w, control, focused, control_index)
            control_index += 1
        screen.scrollbar(body_y, x + w - 2, body_h, self.offset, total, body_h, "accent")
        screen.put(y + h - 1, x + 2, "↑↓ control · ←→ adjust · Enter activate · S/H saturation · wheel scroll", "dim")

    def _render_control(
        self,
        screen: Screen,
        x: int,
        y: int,
        w: int,
        control: MenuControl,
        focused: bool,
        index: int,
    ) -> None:
        base_style = "selected" if focused else "text"
        if focused:
            screen.fill(y, x + 1, 1, w - 2, " ", "selected")
        label_w = min(28, max(16, w // 4))
        label_style = "selected" if focused else "text"
        screen.put(y, x + 2, pad_text(truncate(control.label, label_w), label_w), label_style)
        vx = x + 2 + label_w + 2
        vw = x + w - 2 - vx
        if vw < 6:
            return

        if control.kind == "range":
            minimum = int(control.options[0]) if control.options else 0
            maximum = int(control.options[1]) if len(control.options) > 1 else 255
            value = max(minimum, min(maximum, self._value(control)))
            screen.put(y, vx, "‹", "accent" if focused else "dim")
            value_text = str(value)
            screen.put(y, vx + 2, pad_text(value_text, 5, "right"), base_style)
            bar_x = vx + 8
            bar_w = max(4, vw - 12)
            ratio = (value - minimum) / max(1, maximum - minimum)
            filled = int(round(bar_w * ratio))
            screen.put(y, bar_x, "█" * filled + "░" * (bar_w - filled), "bar_fill" if focused else "bar_empty")
            screen.put(y, x + w - 5, "›", "accent" if focused else "dim")
            self.add_hotspot(vx, y, 2, 1, f"light.range.{index}.minus", lambda c=control: self._adjust(c, -1))
            self.add_hotspot(x + w - 5, y, 2, 1, f"light.range.{index}.plus", lambda c=control: self._adjust(c, 1))
            self.add_hotspot(bar_x, y, bar_w, 1, f"light.range.{index}.bar", lambda c=control, bx=bar_x, bw=bar_w, mn=minimum, mx=maximum: self._set_range_at(c, bx, bw, mn, mx))
        elif control.kind == "dropdown":
            options = self._dropdown_options(control)
            current = self._value(control)
            index_current = next((i for i, (_t, v) in enumerate(options) if v == current), 0)
            text = options[index_current][0] if options else str(current)
            screen.put(y, vx, "‹", "accent" if focused else "dim")
            screen.put(y, vx + 2, pad_text(truncate(text, vw - 6), vw - 6, "center"), base_style)
            screen.put(y, x + w - 4, "›", "accent" if focused else "dim")
            self.add_hotspot(vx, y, 2, 1, f"light.drop.{index}.prev", lambda c=control: self._adjust(c, -1))
            self.add_hotspot(x + w - 4, y, 2, 1, f"light.drop.{index}.next", lambda c=control: self._adjust(c, 1))
        elif control.kind == "toggle":
            value = self._value(control)
            on = int(control.options[1]) if len(control.options) > 1 else 1
            checked = value == on
            screen.put(y, vx, f"[{'x' if checked else ' '}] {'Enabled' if checked else 'Disabled'}", base_style)
            self.add_hotspot(vx, y, min(20, vw), 1, f"light.toggle.{index}", lambda c=control: self._adjust(c, 1))
        elif control.kind == "color":
            value = self._value_bytes(control)
            hue = value[0] if value else 0
            sat = value[1] if len(value) > 1 else 0
            screen.put(y, vx, "H", base_style)
            screen.put(y, vx + 2, "‹", "accent" if focused else "dim")
            screen.put(y, vx + 3, f"{hue:3d}", base_style)
            screen.put(y, vx + 6, "›", "accent" if focused else "dim")
            screen.put(y, vx + 9, "S", base_style)
            screen.put(y, vx + 11, "‹", "accent" if focused else "dim")
            screen.put(y, vx + 12, f"{sat:3d}", base_style)
            screen.put(y, vx + 15, "›", "accent" if focused else "dim")
            self.add_hotspot(vx + 2, y, 1, 1, f"light.color.{index}.hminus", lambda c=control: self._adjust(c, -1))
            self.add_hotspot(vx + 6, y, 1, 1, f"light.color.{index}.hplus", lambda c=control: self._adjust(c, 1))
            self.add_hotspot(vx + 11, y, 1, 1, f"light.color.{index}.sminus", lambda c=control: self._adjust_color_sat(c, -1))
            self.add_hotspot(vx + 15, y, 1, 1, f"light.color.{index}.splus", lambda c=control: self._adjust_color_sat(c, 1))
        elif control.kind == "button":
            screen.put(y, vx, "[ Press ]", "accent" if focused else "text")
            self.add_hotspot(vx, y, 9, 1, f"light.button.{index}", lambda c=control: self._adjust(c, 1))
        elif control.kind == "keycode":
            value = self._value(control)
            label = compact(self.db.label(value, self.protocol, self.app.custom_names(), self.app.macro_names()), "/")
            screen.put(y, vx, pad_text(f"[ {label} ]", min(vw, len(label) + 4)), "accent" if focused else "text")
            self.add_hotspot(vx, y, min(vw, len(label) + 4), 1, f"light.keycode.{index}", lambda c=control: self._activate(c))
        elif control.kind == "label":
            if control.ident and control.channel >= 0:
                text = decode_label_text(self._value_bytes(control))
            elif control.ident:
                text = control.ident
            else:
                text = ""
            screen.put(y, vx, truncate(text, vw), base_style)
        else:
            screen.put(y, vx, f"[{control.kind}]", "dim")

    def _set_range_at(self, control: MenuControl, bar_x: int, bar_w: int, minimum: int, maximum: int) -> None:
        # The click handler reads the pointer position stored by the app so the
        # bar behaves like a real slider: click anywhere to jump to that value.
        if not self.app.client:
            return
        span = max(1, bar_w - 1)
        ratio = (self.app.mouse_x - bar_x) / span
        ratio = max(0.0, min(1.0, ratio))
        value = int(round(minimum + ratio * (maximum - minimum)))
        self._set_value(control, value)

    def _focus_control(self, index: int) -> None:
        self.focus = max(0, min(index, len(self.visible_controls) - 1))
        self.app.request_redraw()

    def _selected_control(self) -> Optional[MenuControl]:
        if 0 <= self.focus < len(self.visible_controls):
            return self.visible_controls[self.focus]
        return None

    def handle_key(self, ch: Any) -> bool:
        if not self.app.connected or not self.app.valid:
            return False
        if ch == curses.KEY_UP:
            self.focus = max(0, self.focus - 1)
            self._ensure_focus_visible()
            return True
        if ch == curses.KEY_DOWN:
            self.focus = min(max(0, len(self.visible_controls) - 1), self.focus + 1)
            self._ensure_focus_visible()
            return True
        control = self._selected_control()
        if control is None:
            return False
        if ch == curses.KEY_LEFT:
            self._adjust(control, -1)
            return True
        if ch == curses.KEY_RIGHT:
            self._adjust(control, 1)
            return True
        if ch == curses.KEY_HOME:
            if control.kind == "range" and control.options:
                self._set_value(control, int(control.options[0]))
            return True
        if ch == curses.KEY_END:
            if control.kind == "range" and len(control.options) > 1:
                self._set_value(control, int(control.options[1]))
            return True
        if ch in (10, 13, curses.KEY_ENTER):
            self._activate(control)
            return True
        if ch in ("h", "H") and control.kind == "color":
            self._adjust(control, -1)
            return True
        if ch in ("s", "S") and control.kind == "color":
            self._adjust_color_sat(control, -1)
            return True
        if ch == curses.KEY_PPAGE:
            self.offset = max(0, self.offset - 5)
            return True
        if ch == curses.KEY_NPAGE:
            self.offset += 5
            return True
        return False

    def _ensure_focus_visible(self) -> None:
        visible_controls = [row for row in self.rows if row.kind == "control"]
        if not visible_controls:
            return
        target = visible_controls[min(self.focus, len(visible_controls) - 1)]
        for index, row in enumerate(self.rows):
            if row is target:
                if index < self.offset:
                    self.offset = index
                elif index >= self.offset + 14:
                    self.offset = index - 13
                return

    def on_wheel(self, direction: int, mx: int, my: int) -> bool:
        control = self._selected_control()
        if control and control.kind in ("range", "dropdown", "color"):
            self._adjust(control, direction * (5 if control.kind == "range" else 1))
        else:
            self.offset = max(0, self.offset + direction)
        return True

    def hints(self) -> str:
        return "↑↓ control · ←→ adjust · Enter activate · wheel adjust/scroll"


# ---------------------------------------------------------------------------
# Tester page
# ---------------------------------------------------------------------------

class TesterPage(Page):
    name = "Tester"

    def __init__(self, app: Any) -> None:
        super().__init__(app)
        self.pressed: set = set()
        self.paused = False
        self.last_poll = 0.0
        self.error = ""

    def on_enter(self) -> None:
        self.pressed.clear()
        self.error = ""
        self.last_poll = 0.0

    def poll(self) -> None:
        if self.paused or time.monotonic() - self.last_poll < 0.12:
            return
        self.last_poll = time.monotonic()
        if not self.app.client or not self.app.valid or not self.app.connected:
            return
        rows, cols = self.app.rows, self.app.cols
        if rows <= 0 or cols <= 0:
            return
        bytes_per_row = (cols + 7) // 8
        total_bytes = rows * bytes_per_row
        data = bytearray()
        try:
            if self.protocol >= 12:
                rows_per_query = max(1, 28 // max(1, bytes_per_row))
                for row in range(0, rows, rows_per_query):
                    chunk = self.app.client.read_matrix_state(row, timeout=0.25)
                    if not chunk:
                        break
                    wanted = min(28, total_bytes - len(data))
                    data.extend(chunk[:max(0, wanted)])
            else:
                data.extend(self.app.client.read_matrix_state(0, timeout=0.25))
        except ViaError as exc:
            self.error = str(exc)
            self.paused = True
            self.app.set_status(str(exc), "bad")
            return
        pressed = set()
        for row in range(rows):
            for col in range(cols):
                byte_index = row * bytes_per_row + (bytes_per_row - 1 - col // 8)
                bit = col % 8
                if byte_index >= len(data):
                    continue
                if (data[byte_index] >> bit) & 1:
                    pressed.add((row, col))
        if pressed != self.pressed:
            self.pressed = pressed
            self.app.request_redraw()

    def _matrix_key_label(self, row: int, col: int) -> str:
        if not self.app.keymap or not self.app.definition:
            return ""
        layer = min(self.app.keymap_page.layer, len(self.app.keymap) - 1)
        index = row * self.app.cols + col
        if 0 <= layer < len(self.app.keymap) and 0 <= index < len(self.app.keymap[layer]):
            value = self.app.keymap[layer][index]
            if value == 0:
                return ""
            return compact(self.db.label(value, self.protocol, self.app.custom_names(), self.app.macro_names()), "/")
        return ""

    def render(self, screen: Screen, rect: Tuple[int, int, int, int]) -> None:
        x, y, w, h = rect
        screen.put(y, x, "Matrix tester", "title")
        if not self.app.connected or not self.app.valid:
            screen.put(y + 2, x, "Connect a keyboard with a definition to test its matrix.", "dim")
            return
        status = "PAUSED" if self.paused else "LIVE"
        style = "warn" if self.paused else "good"
        screen.put(y, x + 15, status, style)
        screen.put(y, x + 22, f"{len(self.pressed)} pressed · {self.app.rows}×{self.app.cols}", "dim")
        if self.error:
            screen.put(y, x + w - 40, truncate(self.error, 38), "bad")

        grid_y = y + 2
        available_w = w - 7
        cell_w = max(3, min(8, available_w // max(1, self.app.cols) - 1))
        cell_h = 2
        grid_w = self.app.cols * (cell_w + 1)
        grid_x = x + 5 + max(0, (available_w - grid_w) // 2)
        for row in range(self.app.rows):
            ry = grid_y + row * cell_h
            screen.put(ry, x, f"R{row}", "dim")
            for col in range(self.app.cols):
                cx = grid_x + col * (cell_w + 1)
                is_pressed = (row, col) in self.pressed
                style = "pressed" if is_pressed else ("key_mod" if (row + col) % 2 else "key_alpha")
                label = self._matrix_key_label(row, col)
                text = pad_text(truncate(label, cell_w), cell_w, "center")
                screen.put(ry, cx, text, style)
                self.add_hotspot(cx, ry, cell_w, 1, f"tester.{row}.{col}", lambda: None)
        grid_h = self.app.rows * cell_h
        if grid_y + grid_h < y + h:
            screen.put(y + h - 2, x + 2, "Press keys on the keyboard · P pause · R clear", "dim")
        button_y = y + h - 2
        pause_w = 13
        clear_w = 8
        pause_x = x + w - 1 - pause_w - clear_w - 2
        clear_x = x + w - 1 - clear_w
        screen.button(button_y, pause_x, pause_w, "Resume" if self.paused else "Pause", "field")
        screen.button(button_y, clear_x, clear_w, "Clear", "field")
        self.add_hotspot(pause_x, button_y, pause_w, 1, "tester.pause", self.toggle_pause)
        self.add_hotspot(clear_x, button_y, clear_w, 1, "tester.clear", self.clear_pressed)

    def toggle_pause(self) -> None:
        self.paused = not self.paused
        if not self.paused:
            self.error = ""
            self.last_poll = 0.0
        self.app.set_status("Matrix test paused." if self.paused else "Matrix test running.", "info")

    def clear_pressed(self) -> None:
        self.pressed.clear()
        self.app.request_redraw()

    def handle_key(self, ch: Any) -> bool:
        if ch in ("p", "P"):
            self.toggle_pause()
            return True
        if ch in ("r", "R"):
            self.clear_pressed()
            return True
        return False

    def hints(self) -> str:
        return "Press keys on the keyboard · P pause/resume · R clear · polling 8 Hz"


# ---------------------------------------------------------------------------
# Settings page
# ---------------------------------------------------------------------------

class SettingsPage(Page):
    name = "Settings"

    def __init__(self, app: Any) -> None:
        super().__init__(app)
        self.focus = 0
        self.actions: List[Tuple[str, Callable[[], None], bool]] = []
        self.offset = 0
        self.action_offset = 0
        self.action_cols = 1

    def _actions(self) -> List[Tuple[str, Callable[[], None], bool]]:
        connected = self.app.connected
        valid = self.app.valid
        return [
            ("Connect / rescan", self.app.open_device_picker, True),
            ("Demo keyboard", self.app.connect_demo, True),
            ("Reload state", self.app.reload_from_device, connected),
            ("Reload definition", self.app.reload_definition, connected),
            ("Import definition…", self.app.load_definition_prompt, True),
            ("Save layout…", self.app.save_layout_prompt, connected and valid),
            ("Load layout…", self.app.load_layout_prompt, connected and valid),
            ("Reset keymap…", self._reset_keymap, connected and valid),
            ("Reset EEPROM…", self._reset_eeprom, connected and valid),
            ("Bootloader…", self._bootloader, connected),
            ("Protocol log", self.app.show_log, True),
            ("Help", self.app.show_help, True),
        ]

    def _reset_keymap(self) -> None:
        self.app.open_modal(ConfirmModal(
            self.app,
            "Reset keymap",
            "Write the keyboard's default keymap to all layers? This cannot be undone unless you saved a layout file.",
            self._do_reset_keymap,
            yes_label="Reset keymap",
            danger=True,
        ))

    def _do_reset_keymap(self) -> None:
        if not self.app.client:
            return
        try:
            self.app.client.reset_keymap()
            self.app.reload_from_device()
            self.app.set_status("Keymap reset to firmware defaults.", "ok")
        except ViaError as exc:
            self.app.set_status(str(exc), "bad")

    def _reset_eeprom(self) -> None:
        self.app.open_modal(ConfirmModal(
            self.app,
            "Reset EEPROM",
            "Reset all keyboard settings, including the keymap, macros and layout options? This is a full EEPROM reset.",
            self._do_reset_eeprom,
            yes_label="Reset EEPROM",
            danger=True,
        ))

    def _do_reset_eeprom(self) -> None:
        if not self.app.client:
            return
        try:
            self.app.client.eeprom_reset()
            self.app.reload_from_device()
            self.app.set_status("EEPROM reset. State reloaded from the keyboard.", "ok")
        except ViaError as exc:
            self.app.set_status(str(exc), "bad")

    def _bootloader(self) -> None:
        self.app.open_modal(ConfirmModal(
            self.app,
            "Jump to bootloader",
            "The keyboard will disconnect and enter its bootloader. You will need to reconnect it after flashing.",
            self._do_bootloader,
            yes_label="Jump",
            danger=True,
        ))

    def _do_bootloader(self) -> None:
        if not self.app.client:
            return
        try:
            self.app.client.jump_to_bootloader()
            self.app.disconnect_device()
            self.app.set_status("Keyboard asked to enter the bootloader.", "ok")
        except ViaError as exc:
            self.app.set_status(str(exc), "bad")

    def render(self, screen: Screen, rect: Tuple[int, int, int, int]) -> None:
        x, y, w, h = rect
        screen.put(y, x, "Settings", "title")
        screen.put(y, x + 11, "device, definition, maintenance and permissions", "dim")
        self.actions = self._actions()

        body_y = y + 2
        cursor = body_y
        definition = self.app.definition
        descriptor = self.app.descriptor

        # Device card.
        card_h = 7
        screen.box(cursor, x, card_h, w, "border", "Device", "title")
        name = definition.name if self.app.valid else (descriptor.name if descriptor else "No keyboard")
        screen.put(cursor + 1, x + 2, "Keyboard", "dim")
        screen.put(cursor + 1, x + 14, truncate(name, w - 16), "text")
        screen.put(cursor + 2, x + 2, "Transport", "dim")
        transport = descriptor.path if descriptor else "—"
        tag = "demo" if descriptor and descriptor.demo else "raw HID" if descriptor else ""
        screen.put(cursor + 2, x + 14, truncate(f"{transport}  {tag}", w - 16), "text")
        screen.put(cursor + 3, x + 2, "Protocol", "dim")
        screen.put(cursor + 3, x + 14, truncate(self.app.client.protocol_name(self.app.protocol) if self.app.client else "—", w - 16), "text")
        screen.put(cursor + 4, x + 2, "Firmware", "dim")
        screen.put(cursor + 4, x + 14, format_firmware_version(self.app.state.firmware_version), "text")
        screen.put(cursor + 5, x + 2, "Layout", "dim")
        screen.put(cursor + 5, x + 14, truncate(f"{self.app.layer_count} layers · {self.app.rows}×{self.app.cols} matrix · {self.app.encoder_count} encoder(s) · {self.app.state.macro_count} macros", w - 16), "text")
        cursor += card_h

        # Actions card.
        actions_h = 8
        if cursor + actions_h > y + h:
            screen.put(cursor + 1, x + 2, "Resize the terminal to see all settings.", "warn")
            return
        screen.box(cursor, x, actions_h, w, "border", "Actions", "title")
        cols = max(1, min(4, (w - 2) // 20))
        self.action_cols = cols
        rows_visible = max(1, (actions_h - 2) // 2)
        total_rows = max(1, (len(self.actions) + cols - 1) // cols)
        focus_row = self.focus // cols
        if focus_row < self.action_offset:
            self.action_offset = focus_row
        elif focus_row >= self.action_offset + rows_visible:
            self.action_offset = focus_row - rows_visible + 1
        self.action_offset = max(0, min(self.action_offset, max(0, total_rows - rows_visible)))
        bw = max(14, (w - 2) // cols - 1)
        for index, (label, _callback, enabled) in enumerate(self.actions):
            row = index // cols
            col = index % cols
            if row < self.action_offset or row >= self.action_offset + rows_visible:
                continue
            bx = x + 1 + col * (bw + 1)
            by = cursor + 1 + (row - self.action_offset) * 2
            if by + 1 >= cursor + actions_h:
                break
            style = "selected" if index == self.focus and enabled else "field"
            if not enabled:
                style = "dim"
            screen.put(by, bx, pad_text(label, bw, "center"), style)
            if enabled:
                self.add_hotspot(bx, by, bw, 1, f"settings.action.{index}", lambda i=index: self._run_action(i))
            if index == self.focus:
                screen.put(by + 1, bx, "▔" * min(bw, text_width(label) + 2), "accent")
        if total_rows > rows_visible:
            first = self.action_offset * cols + 1
            last = min(len(self.actions), (self.action_offset + rows_visible) * cols)
            screen.put(cursor, x + w - 14, f" {first}-{last}/{len(self.actions)} ", "dim")
            screen.scrollbar(cursor + 1, x + w - 2, actions_h - 2, self.action_offset, total_rows, rows_visible, "accent")
        cursor += actions_h

        # Definition and permissions.
        if cursor + 6 <= y + h:
            screen.box(cursor, x, 5, w, "border", "Definition", "title")
            screen.put(cursor + 1, x + 2, "Name", "dim")
            screen.put(cursor + 1, x + 12, truncate(definition.name, w - 14), "text")
            screen.put(cursor + 2, x + 2, "Path", "dim")
            screen.put(cursor + 2, x + 12, truncate(definition.path or "—", w - 14), "dim")
            screen.put(cursor + 3, x + 2, "VID:PID", "dim")
            screen.put(cursor + 3, x + 12, f"{definition.vendor_id:04X}:{definition.product_id:04X}" if self.app.valid else "—", "text")
            cursor += 5

        if cursor + 4 <= y + h:
            screen.put(cursor + 1, x + 1, "Permissions: /dev/hidraw* needs read/write access. See docs/udev.md.", "dim")
            screen.put(cursor + 2, x + 1, "Shortcuts: Ctrl+Q quit · F1 help · F2 protocol log · Ctrl+D device · Ctrl+R reload.", "dim")
            screen.put(cursor + 3, x + 1, "No network access, no tray icon, no WebEngine — just this terminal.", "dim")

    def _run_action(self, index: int) -> None:
        if 0 <= index < len(self.actions):
            _label, callback, enabled = self.actions[index]
            if enabled:
                callback()

    def handle_key(self, ch: Any) -> bool:
        if not self.actions:
            self.actions = self._actions()
        if ch == curses.KEY_UP:
            self.focus = max(0, self.focus - self.action_cols)
            return True
        if ch == curses.KEY_DOWN:
            self.focus = min(len(self.actions) - 1, self.focus + self.action_cols)
            return True
        if ch == curses.KEY_LEFT:
            self.focus = max(0, self.focus - 1)
            return True
        if ch == curses.KEY_RIGHT:
            self.focus = min(len(self.actions) - 1, self.focus + 1)
            return True
        if ch in (10, 13, curses.KEY_ENTER):
            self._run_action(self.focus)
            return True
        return False

    def on_wheel(self, direction: int, mx: int, my: int) -> bool:
        if not self.actions:
            self.actions = self._actions()
        self.focus = max(
            0, min(len(self.actions) - 1, self.focus + direction * self.action_cols)
        )
        return True

    def hints(self) -> str:
        return "↑↓←→ action · Enter run · Ctrl+D connect · Ctrl+R reload"


# ---------------------------------------------------------------------------
# Page collection
# ---------------------------------------------------------------------------

def create_pages(app: Any) -> List[Page]:
    return [
        KeymapPage(app),
        LayoutPage(app),
        MacrosPage(app),
        LightingPage(app),
        TesterPage(app),
        SettingsPage(app),
    ]
