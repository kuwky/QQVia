# QQVia TUI - modal dialogs
# Copyright (C) 2026 QQVia contributors
# SPDX-License-Identifier: MIT
"""Keyboard-friendly modal dialogs with mouse hotspots."""

from __future__ import annotations

import curses
import time
from typing import Any, Callable, List, Optional, Tuple

from .definitions import Definition
from .helpers import evaluate_show_if
from .keycodes import KeycodeDatabase
from .textfield import TextField
from .ui import Hotspot, Screen, compact, pad_text, text_width, truncate, wrap_text
from .via import DemoTransport, DeviceDescriptor, HidDeviceInfo, HidTransport, Transport, ViaError, enumerate_devices


class Modal:
    def __init__(self, app: Any, title: str = "") -> None:
        self.app = app
        self.title = title
        self.hotspots: List[Hotspot] = []
        self.last_click: Optional[Tuple[str, float]] = None

    # -- geometry and rendering -----------------------------------------
    def frame(
        self,
        screen: Screen,
        width: int,
        height: int,
        margin: int = 2,
        shadow: bool = True,
    ) -> Tuple[int, int, int, int]:
        x, y, h, w = screen.center_rect(width, height, margin)
        if shadow:
            screen.shadow(y, x, h, w)
        screen.box(y, x, h, w, "border", self.title, "title")
        self.rect = (x, y, w, h)
        return x, y, w, h

    def add(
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
        if w > 0 and h > 0:
            self.hotspots.append(Hotspot(x, y, w, h, ident, on_click, on_double, on_wheel))

    def render(self, screen: Screen) -> None:
        self.hotspots = []

    def handle_key(self, ch: Any) -> bool:
        return False

    def handle_click(self, mx: int, my: int, double: bool = False) -> bool:
        for hotspot in reversed(self.hotspots):
            if hotspot.contains(mx, my):
                if double:
                    self.last_click = None
                    if hotspot.on_double:
                        hotspot.on_double()
                    elif hotspot.on_click:
                        hotspot.on_click()
                    return True
                now = time.monotonic()
                if (
                    self.last_click
                    and self.last_click[0] == hotspot.id
                    and now - self.last_click[1] < 0.45
                ):
                    if hotspot.on_double:
                        hotspot.on_double()
                    self.last_click = None
                else:
                    self.last_click = (hotspot.id, now)
                    if hotspot.on_click:
                        hotspot.on_click()
                return True
        return False

    def handle_wheel(self, direction: int, mx: int, my: int) -> bool:
        for hotspot in reversed(self.hotspots):
            if hotspot.contains(mx, my) and hotspot.on_wheel:
                hotspot.on_wheel(direction)
                return True
        return False

    def close(self) -> None:
        self.app.close_modal()

    @staticmethod
    def is_enter(ch: Any) -> bool:
        return ch in (10, 13, curses.KEY_ENTER)

    @staticmethod
    def is_escape(ch: Any) -> bool:
        return ch == 27


def parse_keycode_expression(
    db: KeycodeDatabase, protocol: int, text: str
) -> Tuple[Optional[int], str]:
    code = text.strip()
    if not code:
        return None, "Enter a keycode."
    try:
        if code.lower().startswith("0x"):
            value = int(code[2:], 16)
        elif code.isdigit() or (code.startswith("-") and code[1:].isdigit()):
            value = int(code, 10)
        else:
            parsed = db.parse_expression(code, protocol)
            if parsed is None:
                return None, f"Unknown keycode: {code}"
            value = parsed
    except ValueError:
        return None, f"Invalid keycode: {code}"
    if not 0 <= value <= 0xFFFF:
        return None, "Keycodes must fit in 16 bits."
    return value, ""


class PromptModal(Modal):
    def __init__(
        self,
        app: Any,
        title: str,
        label: str,
        initial: str = "",
        validator: Optional[Callable[[str], Optional[str]]] = None,
        on_submit: Optional[Callable[[str], None]] = None,
        hint: str = "",
    ) -> None:
        super().__init__(app, title)
        self.label = label
        self.field = TextField(initial)
        self.validator = validator
        self.on_submit = on_submit
        self.hint = hint
        self.error = ""

    def render(self, screen: Screen) -> None:
        self.hotspots = []
        x, y, w, h = self.frame(screen, 78, 10)
        screen.put(y + 1, x + 2, truncate(self.label, w - 4), "text")
        field_x = x + 2
        field_y = y + 3
        field_w = w - 4
        screen.box(field_y - 1, field_x - 1, 3, field_w + 2, "border")
        self.field.render(screen, field_y, field_x, field_w, True, "text")
        self.add(field_x - 1, field_y - 1, field_w + 2, 3, "prompt.field", lambda: None)

        if self.error:
            screen.put(y + 5, x + 2, truncate(self.error, w - 4), "bad")
        elif self.hint:
            screen.put(y + 5, x + 2, truncate(self.hint, w - 4), "dim")

        button_y = y + h - 2
        ok_w = 12
        cancel_w = 12
        ok_x = x + w - 2 - ok_w - cancel_w - 2
        cancel_x = x + w - 2 - cancel_w
        screen.button(button_y, ok_x, ok_w, "OK", "selected")
        screen.button(button_y, cancel_x, cancel_w, "Cancel", "field")
        self.add(ok_x, button_y, ok_w, 1, "prompt.ok", self.submit)
        self.add(cancel_x, button_y, cancel_w, 1, "prompt.cancel", self.close)

    def submit(self) -> None:
        text = self.field.text
        if self.validator:
            error = self.validator(text)
            if error:
                self.error = error
                return
        callback = self.on_submit
        self.close()
        if callback:
            callback(text)

    def handle_key(self, ch: Any) -> bool:
        if self.is_escape(ch):
            self.close()
            return True
        if self.is_enter(ch):
            self.submit()
            return True
        if ch in (curses.KEY_BACKSPACE, 8, 127):
            self.field.backspace()
            self.error = ""
            return True
        if ch == curses.KEY_DC:
            self.field.delete()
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
        if ch == 21:  # Ctrl+U
            self.field.kill_line()
            self.error = ""
            return True
        if ch == 1:  # Ctrl+A
            self.field.home()
            return True
        if ch == 5:  # Ctrl+E
            self.field.end()
            return True
        if isinstance(ch, str) and ch.isprintable():
            self.field.insert(ch)
            self.error = ""
            return True
        return False


class ConfirmModal(Modal):
    def __init__(
        self,
        app: Any,
        title: str,
        message: str,
        on_yes: Callable[[], None],
        yes_label: str = "Yes",
        danger: bool = False,
    ) -> None:
        super().__init__(app, title)
        self.message = message
        self.on_yes = on_yes
        self.yes_label = yes_label
        self.danger = danger

    def render(self, screen: Screen) -> None:
        self.hotspots = []
        lines = wrap_text(self.message, 68)
        height = max(8, len(lines) + 6)
        x, y, w, h = self.frame(screen, 74, height)
        for index, line in enumerate(lines[: h - 6]):
            screen.put(y + 2 + index, x + 2, truncate(line, w - 4), "text")
        button_y = y + h - 2
        yes_w = 14
        no_w = 12
        yes_x = x + w - 2 - yes_w - no_w - 2
        no_x = x + w - 2 - no_w
        screen.button(button_y, yes_x, yes_w, self.yes_label, "bad" if self.danger else "selected")
        screen.button(button_y, no_x, no_w, "Cancel", "field")
        self.add(yes_x, button_y, yes_w, 1, "confirm.yes", self.yes)
        self.add(no_x, button_y, no_w, 1, "confirm.no", self.close)

    def yes(self) -> None:
        callback = self.on_yes
        self.close()
        callback()

    def handle_key(self, ch: Any) -> bool:
        if self.is_escape(ch) or ch in ("n", "N"):
            self.close()
            return True
        if self.is_enter(ch) or ch in ("y", "Y"):
            self.yes()
            return True
        return False


class KeycodePickerModal(Modal):
    def __init__(
        self,
        app: Any,
        on_pick: Callable[[int], None],
        current: int = 0,
        title: str = "Choose keycode",
        protocol: Optional[int] = None,
    ) -> None:
        super().__init__(app, title)
        self.db: KeycodeDatabase = app.runtime.db
        self.on_pick = on_pick
        self.current = current
        self.protocol = protocol if protocol is not None else app.protocol
        self.group_index = 0
        self.query = ""
        self.selected = 0
        self.offset = 0
        self.list_rows = 1
        self.list_x = 0
        self.list_y = 0
        self.list_w = 0
        self._select_current_group()

    def _select_current_group(self) -> None:
        current_code = self.db.code_for(self.current, self.protocol)
        for index, group in enumerate(self.db.groups):
            for item_index, item in enumerate(group.items):
                if item.code == current_code:
                    self.group_index = index
                    self.selected = item_index
                    return

    def _items(self) -> List[Tuple[str, Any]]:
        query = self.query.strip().lower()
        if query:
            out: List[Tuple[str, Any]] = []
            for group in self.db.groups:
                for item in group.items:
                    haystack = f"{item.code} {item.name} {item.title}".lower()
                    if query in haystack:
                        out.append((group.label, item))
            return out
        if not self.db.groups:
            return []
        group = self.db.groups[max(0, min(self.group_index, len(self.db.groups) - 1))]
        return [(group.label, item) for item in group.items]

    def _clamp(self) -> None:
        items = self._items()
        if not items:
            self.selected = 0
            self.offset = 0
            return
        self.selected = max(0, min(self.selected, len(items) - 1))
        if self.selected < self.offset:
            self.offset = self.selected
        if self.selected >= self.offset + self.list_rows:
            self.offset = self.selected - self.list_rows + 1
        self.offset = max(0, min(self.offset, max(0, len(items) - self.list_rows)))

    def render(self, screen: Screen) -> None:
        self.hotspots = []
        x, y, w, h = self.frame(screen, 98, 30)
        screen.put(y, x + 2, " " + self.title + " ", "title")
        current_label = compact(self.db.label(self.current, self.protocol), "/")
        screen.put(y, x + w - 2 - text_width(current_label) - 1, truncate(current_label, w // 2), "dim")

        search_y = y + 1
        screen.put(search_y, x + 2, "Search", "dim")
        field_x = x + 10
        field_w = w - 14
        screen.fill(search_y, field_x, 1, field_w, " ", "field")
        shown = self.query if self.query else "type to filter…"
        screen.put(search_y, field_x, truncate(shown, field_w, ""), "text" if self.query else "dim")
        self.add(field_x, search_y, field_w, 1, "picker.search", lambda: None)

        body_y = y + 3
        body_h = h - 6
        self.list_rows = max(1, body_h)
        group_w = 20
        screen.vline(body_y, x + 1 + group_w, body_h, "│", "border")

        for index, group in enumerate(self.db.groups):
            row_y = body_y + index
            if row_y >= body_y + body_h:
                break
            active = index == self.group_index and not self.query
            label = truncate(group.label, group_w - 2)
            screen.put(row_y, x + 2, pad_text(label, group_w - 2), "selected" if active else "text")
            if active:
                screen.put(row_y, x + 1, "▌", "accent")
            gi = index
            self.add(x + 1, row_y, group_w, 1, f"picker.group.{index}", lambda i=gi: self._choose_group(i))

        self.list_x = x + 2 + group_w + 2
        self.list_y = body_y
        self.list_w = w - (self.list_x - x) - 3
        self._clamp()
        items = self._items()
        if not items:
            screen.put(body_y, self.list_x, "No keycodes match.", "dim")
        for row in range(body_h):
            index = self.offset + row
            if index >= len(items):
                break
            group_label, item = items[index]
            row_y = body_y + row
            selected = index == self.selected
            style = "selected" if selected else "text"
            name = compact(item.name or item.title or item.code, " / ")
            if self.query:
                prefix = f"[{group_label[:3]}] "
            else:
                prefix = ""
            code = item.code
            available = self.list_w
            code_part = pad_text(code, min(18, max(8, available // 3)), "right")
            name_part = pad_text(truncate(prefix + name, max(1, available - text_width(code_part) - 1)), available - text_width(code_part) - 1)
            line = name_part + " " + code_part
            screen.put(row_y, self.list_x, pad_text(line, available), style)
            if item.code == self.db.code_for(self.current, self.protocol):
                screen.put(row_y, x + w - 2, "●", "accent")
            item_index = index
            self.add(self.list_x, row_y, available, 1, f"picker.item.{index}", lambda i=item_index: self._pick_index(i))

        screen.scrollbar(body_y, x + w - 2, body_h, self.offset, len(items), body_h, "accent")

        footer_y = y + h - 2
        hint = "↑↓ move · Enter assign · Tab group · Ctrl+E advanced · Esc cancel"
        screen.put(footer_y, x + 2, truncate(hint, w - 24), "dim")
        advanced_w = 12
        adv_x = x + w - 2 - advanced_w
        screen.button(footer_y, adv_x, advanced_w, "Advanced", "field")
        self.add(adv_x, footer_y, advanced_w, 1, "picker.advanced", self._advanced)

    def _choose_group(self, index: int) -> None:
        self.group_index = index
        self.query = ""
        self.selected = 0
        self.offset = 0

    def _pick_index(self, index: int) -> None:
        items = self._items()
        if 0 <= index < len(items):
            self.selected = index
            self._assign_code(items[index][1].code)

    def handle_wheel(self, direction: int, mx: int, my: int) -> bool:
        self.selected += direction * 3
        self._clamp()
        return True

    def _assign_code(self, code: str) -> None:
        value = self.db.value_for(code, self.protocol)
        self._assign(value)

    def _assign(self, value: int) -> None:
        callback = self.on_pick
        self.close()
        callback(value)

    def _advanced(self) -> None:
        def validate(text: str) -> Optional[str]:
            _value, error = parse_keycode_expression(self.db, self.protocol, text)
            return error or None

        def submit(text: str) -> None:
            value, _error = parse_keycode_expression(self.db, self.protocol, text)
            if value is not None:
                self._assign(value)

        self.app.open_modal(PromptModal(
            self.app,
            "Advanced keycode",
            "Expression (KC_A, MO(1), MT(MOD_LCTL, KC_A), 0x1234):",
            initial=self.db.advanced_expression(self.current, self.protocol) or self.db.code_for(self.current, self.protocol),
            validator=validate,
            on_submit=submit,
        ))

    def handle_key(self, ch: Any) -> bool:
        if self.is_escape(ch):
            self.close()
            return True
        if self.is_enter(ch):
            items = self._items()
            if items:
                self._assign_code(items[self.selected][1].code)
            return True
        if ch == 9:  # Tab
            if self.db.groups:
                self.group_index = (self.group_index + 1) % len(self.db.groups)
                self.query = ""
                self.selected = 0
                self.offset = 0
            return True
        if ch == curses.KEY_UP:
            self.selected -= 1
            self._clamp()
            return True
        if ch == curses.KEY_DOWN:
            self.selected += 1
            self._clamp()
            return True
        if ch == curses.KEY_PPAGE:
            self.selected -= self.list_rows
            self._clamp()
            return True
        if ch == curses.KEY_NPAGE:
            self.selected += self.list_rows
            self._clamp()
            return True
        if ch == curses.KEY_HOME:
            self.selected = 0
            self._clamp()
            return True
        if ch == curses.KEY_END:
            self.selected = max(0, len(self._items()) - 1)
            self._clamp()
            return True
        if ch in (curses.KEY_BACKSPACE, 8, 127):
            self.query = self.query[:-1]
            self.selected = 0
            self.offset = 0
            return True
        if ch == 5:  # Ctrl+E
            self._advanced()
            return True
        if ch == 21:  # Ctrl+U
            self.query = ""
            self.selected = 0
            self.offset = 0
            return True
        if isinstance(ch, str) and ch.isprintable():
            self.query += ch
            self.selected = 0
            self.offset = 0
            return True
        return False

    def handle_wheel(self, direction: int, mx: int, my: int) -> bool:
        self.selected += direction * 3
        self._clamp()
        return True


class DevicePickerModal(Modal):
    def __init__(self, app: Any) -> None:
        super().__init__(app, "Connect a keyboard")
        self.entries: List[Tuple[str, str, str, Callable[[], Transport]]] = []
        self.selected = 0
        self.offset = 0
        self.error = ""
        self.rescan()

    def rescan(self) -> None:
        self.entries = []
        self.entries.append((
            "QQVia Demo 65",
            "1209:0001  demo://keyboard",
            "In-process demo keyboard",
            lambda: DemoTransport(),
        ))
        for info in enumerate_devices():
            tag = "raw HID" if info.raw_hid else "HID"
            name = info.name or "HID keyboard"
            manufacturer = info.manufacturer or info.serial or ""
            detail = f"{info.vendor_id:04X}:{info.product_id:04X}  {info.path}  {tag}"
            self.entries.append((name, detail, manufacturer, lambda i=info: HidTransport(i)))
        self.entries.sort(key=lambda entry: (not entry[0].startswith("QQVia Demo"), entry[0].lower()))

    def render(self, screen: Screen) -> None:
        self.hotspots = []
        x, y, w, h = self.frame(screen, 92, 24)
        screen.put(y, x + 2, " Connect a keyboard ", "title")
        screen.put(y + 1, x + 2, "Select a raw HID device or use the built-in demo.", "dim")
        list_y = y + 3
        list_h = h - 7
        self.offset = max(0, min(self.offset, max(0, len(self.entries) - list_h)))
        if self.selected < self.offset:
            self.offset = self.selected
        if self.selected >= self.offset + list_h:
            self.offset = self.selected - list_h + 1
        for row in range(list_h):
            index = self.offset + row
            if index >= len(self.entries):
                break
            name, detail, manufacturer, _factory = self.entries[index]
            row_y = list_y + row
            style = "selected" if index == self.selected else "text"
            screen.put(row_y, x + 2, pad_text(" " + truncate(name, w - 4) + " ", w - 4), style)
            if index == self.selected:
                screen.put(row_y, x + 1, "▌", "accent")
            if manufacturer:
                screen.put(row_y, x + w - 2 - min(24, len(manufacturer)), truncate(manufacturer, 24), "dim" if index != self.selected else "selected_dim")
            self.add(x + 1, row_y, w - 2, 1, f"device.{index}", lambda i=index: self.choose(i))
        if not self.entries:
            screen.put(list_y, x + 2, "No devices found. Connect a keyboard and rescan.", "dim")

        if self.error:
            screen.put(y + h - 4, x + 2, truncate(self.error, w - 4), "bad")
        else:
            detail = self.entries[self.selected][1] if self.entries else ""
            screen.put(y + h - 4, x + 2, " " + truncate(detail, w - 4), "dim")

        footer_y = y + h - 2
        screen.put(footer_y, x + 2, "↑↓ select · Enter connect · R rescan · Esc close", "dim")
        rescan_w = 9
        demo_w = 11
        rescan_x = x + w - 2 - rescan_w - demo_w - 1
        demo_x = x + w - 2 - demo_w
        screen.button(footer_y, rescan_x, rescan_w, "Rescan", "field")
        screen.button(footer_y, demo_x, demo_w, "Demo", "field")
        self.add(rescan_x, footer_y, rescan_w, 1, "device.rescan", self._rescan)
        self.add(demo_x, footer_y, demo_w, 1, "device.demo", self.use_demo)

    def _rescan(self) -> None:
        self.rescan()
        self.error = ""
        self.selected = 0
        self.offset = 0

    def use_demo(self) -> None:
        self.choose(0)

    def choose(self, index: int) -> None:
        if not 0 <= index < len(self.entries):
            return
        self.selected = index
        _name, _detail, _manufacturer, factory = self.entries[index]
        try:
            transport = factory()
        except Exception as exc:
            self.error = str(exc)
            return
        try:
            self.app.connect_transport(transport)
        except ViaError as exc:
            self.error = str(exc)
            return
        self.close()

    def handle_key(self, ch: Any) -> bool:
        if self.is_escape(ch):
            self.close()
            return True
        if ch == curses.KEY_UP:
            self.selected = max(0, self.selected - 1)
            return True
        if ch == curses.KEY_DOWN:
            self.selected = min(len(self.entries) - 1, self.selected + 1)
            return True
        if ch == curses.KEY_PPAGE:
            self.selected = max(0, self.selected - 8)
            return True
        if ch == curses.KEY_NPAGE:
            self.selected = min(len(self.entries) - 1, self.selected + 8)
            return True
        if self.is_enter(ch):
            self.choose(self.selected)
            return True
        if ch in ("r", "R"):
            self._rescan()
            return True
        if ch in ("d", "D"):
            self.use_demo()
            return True
        return False

    def handle_wheel(self, direction: int, mx: int, my: int) -> bool:
        self.selected = max(0, min(len(self.entries) - 1, self.selected + direction * 3))
        return True


class LogModal(Modal):
    def __init__(self, app: Any) -> None:
        super().__init__(app, "Protocol log")
        self.offset = 0
        self.follow = True

    def render(self, screen: Screen) -> None:
        self.hotspots = []
        x, y, w, h = self.frame(screen, 104, 32)
        lines = self.app.log_lines
        body_h = h - 4
        total = len(lines)
        if self.follow:
            self.offset = max(0, total - body_h)
        self.offset = max(0, min(self.offset, max(0, total - body_h)))
        if not lines:
            screen.put(y + 2, x + 2, "No protocol frames yet.", "dim")
        for row in range(body_h):
            index = self.offset + row
            if index >= total:
                break
            line = lines[index]
            style = "text"
            if "✖" in line or "unsupported" in line:
                style = "bad"
            elif "→" in line:
                style = "dim"
            elif "←" in line:
                style = "good"
            screen.put(y + 2 + row, x + 2, truncate(line, w - 4), style)
        screen.scrollbar(y + 2, x + w - 2, body_h, self.offset, total, body_h, "accent")
        footer_y = y + h - 2
        screen.put(footer_y, x + 2, "↑↓ scroll · F follow tail · C clear · Esc close", "dim")
        clear_w = 7
        clear_x = x + w - 2 - clear_w
        screen.button(footer_y, clear_x, clear_w, "Clear", "field")
        self.add(clear_x, footer_y, clear_w, 1, "log.clear", self.app.clear_log)

    def handle_key(self, ch: Any) -> bool:
        if self.is_escape(ch):
            self.close()
            return True
        if ch == curses.KEY_UP:
            self.follow = False
            self.offset = max(0, self.offset - 1)
            return True
        if ch == curses.KEY_DOWN:
            self.offset += 1
            return True
        if ch == curses.KEY_PPAGE:
            self.follow = False
            self.offset = max(0, self.offset - 12)
            return True
        if ch == curses.KEY_NPAGE:
            self.offset += 12
            return True
        if ch in ("f", "F"):
            self.follow = True
            return True
        if ch in ("c", "C"):
            self.app.clear_log()
            self.offset = 0
            return True
        return False

    def handle_wheel(self, direction: int, mx: int, my: int) -> bool:
        self.follow = False
        self.offset = max(0, self.offset + direction * 3)
        return True


def help_text() -> str:
    return """QQVia TUI

A lightweight, mouse-friendly VIA keyboard configurator.  Everything runs
locally: no browser, no network access, no tray icon.

GLOBAL
  Ctrl+Q          Quit
  F1 / ?          This help
  F2              Protocol frame log
  Ctrl+D          Connect a device
  Ctrl+R          Reload keyboard state
  1 … 6           Switch page
  Tab / Shift+Tab Next / previous page
  Mouse           Click tabs, keys, buttons and lists
  Wheel           Scroll lists, change layers, adjust controls

KEYMAP
  Arrows          Move between keycaps
  Enter           Open the keycode picker
  A               Advanced keycode expression
  C               Clear the selected key
  D               Switch encoder direction
  [ / ]           Previous / next layer
  PageUp/PageDown Previous / next layer
  S / L           Save / load a layout file
  Click a key     Select it; double-click opens the picker

KEYCODE PICKER
  Type            Filter by name or code
  Enter           Assign the highlighted keycode
  Tab             Next keycode group
  Ctrl+E          Advanced expression
  Esc             Cancel

LAYOUT
  Click Off/On or ‹ › to switch a layout option.  Changes are written
  to the keyboard immediately.

MACROS
  Tab             Switch between the slot list and the editor
  Ctrl+S          Validate and write all macro slots
  I               Insert a keycode at the cursor
  C               Clear the current slot

LIGHTING & CUSTOM
  Arrows          Move between controls / adjust values
  Enter           Toggle, press or cycle a control
  PageUp/PageDown Scroll
  Wheel           Adjust the focused value or scroll

TESTER
  P               Pause / resume matrix polling
  R               Clear the pressed keys

SETTINGS
  Arrows / Enter  Choose an action
  Includes reload, reset keymap/EEPROM, bootloader jump and definition import.

Device permissions: if /dev/hidraw* is not readable, install the udev rule
described in docs/udev.md (or run the TUI as a user in the right group).
"""


class HelpModal(Modal):
    def __init__(self, app: Any) -> None:
        super().__init__(app, "Help")
        self.offset = 0
        self.lines: List[str] = []
        for line in help_text().splitlines():
            self.lines.extend(wrap_text(line, 78))

    def render(self, screen: Screen) -> None:
        self.hotspots = []
        x, y, w, h = self.frame(screen, 84, 34)
        lines = self.lines
        body_h = h - 4
        self.offset = max(0, min(self.offset, max(0, len(lines) - body_h)))
        for row in range(body_h):
            index = self.offset + row
            if index >= len(lines):
                break
            line = lines[index]
            style = "title" if index == 0 else ("accent" if line and not line.startswith(" ") and line.upper() == line else "text")
            if line.startswith("  "):
                style = "dim" if style == "text" else style
            screen.put(y + 2 + row, x + 2, truncate(line, w - 4), style)
        screen.scrollbar(y + 2, x + w - 2, body_h, self.offset, len(lines), body_h, "accent")
        screen.put(y + h - 2, x + 2, "↑↓ scroll · Esc close", "dim")

    def handle_key(self, ch: Any) -> bool:
        if self.is_escape(ch) or ch in ("q", "Q"):
            self.close()
            return True
        if ch == curses.KEY_UP:
            self.offset = max(0, self.offset - 1)
            return True
        if ch == curses.KEY_DOWN:
            self.offset += 1
            return True
        if ch == curses.KEY_PPAGE:
            self.offset = max(0, self.offset - 12)
            return True
        if ch == curses.KEY_NPAGE:
            self.offset += 12
            return True
        if ch == curses.KEY_HOME:
            self.offset = 0
            return True
        if ch == curses.KEY_END:
            self.offset = len(self.lines)
            return True
        return False

    def handle_wheel(self, direction: int, mx: int, my: int) -> bool:
        self.offset = max(0, self.offset + direction * 3)
        return True
