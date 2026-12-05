# QQVia TUI - application shell and entry point
# Copyright (C) 2026 QQVia contributors
# SPDX-License-Identifier: MIT
"""Curses application, device lifecycle, file I/O and self-test."""

from __future__ import annotations

import argparse
import curses
import json
import locale
import os
import re
import sys
import time
import traceback
from pathlib import Path
from typing import Any, Callable, Dict, List, Optional, Tuple

from . import __version__
from . import macros as macro_mod
from .definitions import Definition
from .helpers import (
    evaluate_show_if,
    pack_layout_options,
    unpack_layout_options,
)
from .keycodes import KeycodeDatabase
from .modals import (
    ConfirmModal,
    DevicePickerModal,
    HelpModal,
    KeycodePickerModal,
    LogModal,
    PromptModal,
    parse_keycode_expression,
)
from .pages import (
    KeymapPage,
    LayoutPage,
    LightingPage,
    MacrosPage,
    Page,
    Selection,
    SettingsPage,
    TesterPage,
    create_pages,
)
from .runtime import Runtime, init_runtime, runtime
from .ui import Hotspot, Screen, Theme, pad_text, text_width, truncate
from .via import (
    Client,
    DemoTransport,
    DeviceDescriptor,
    DeviceState,
    HidTransport,
    Transport,
    ViaError,
    enumerate_devices,
)


class App:
    def __init__(
        self,
        rt: Runtime,
        start_demo: bool = False,
        start_device: Optional[str] = None,
        forced_definition: Optional[str] = None,
    ) -> None:
        self.runtime = rt
        self.start_demo = start_demo
        self.start_device = start_device
        self.forced_definition = forced_definition
        self.client: Optional[Client] = None
        self.definition = Definition()
        self.state = DeviceState()
        self.uptime = 0
        self.keymap: List[List[int]] = []
        self.layer_count = 0
        self.rows = 0
        self.cols = 0
        self.encoder_count = 0
        self.encoder_values: List[List[Tuple[int, int]]] = []
        self.options: Dict[int, int] = {}
        self.macros: macro_mod.MacroList = []
        self.custom_values: Dict[Tuple[int, int], bytes] = {}
        self.data_epoch = 0

        self.stdscr: Optional["curses.window"] = None
        self.screen: Optional[Screen] = None
        self.theme: Optional[Theme] = None
        self.pages: List[Page] = create_pages(self)
        self.keymap_page: KeymapPage = self.pages[0]
        self.page_index = 0
        self.modals: List[Any] = []
        self.base_hotspots: List[Hotspot] = []
        self.tab_rects: List[Tuple[int, int, int, int]] = []
        self.last_click: Optional[Tuple[str, float]] = None
        self.last_mouse: Tuple[int, int, float] = (-1, -1, 0.0)
        self._suppress_release = False
        self.mouse_x = -1
        self.mouse_y = -1
        self.running = True
        self.status = "Ready"
        self.status_level = "info"
        self.status_time = time.monotonic()
        self.log_lines: List[str] = []
        self.custom_save_due: Optional[float] = None
        self._empty_state = DeviceState()

    # -- simple properties ----------------------------------------------
    @property
    def db(self) -> KeycodeDatabase:
        return self.runtime.db

    @property
    def protocol(self) -> int:
        return self.state.protocol

    @property
    def connected(self) -> bool:
        return bool(self.client and self.client.connected)

    @property
    def valid(self) -> bool:
        return bool(self.definition and self.definition.valid)

    @property
    def descriptor(self) -> DeviceDescriptor:
        if self.client:
            return self.client.descriptor()
        return DeviceDescriptor()

    def custom_names(self) -> List[str]:
        return self.definition.custom_keycode_names() if self.valid else []

    def macro_names(self) -> List[str]:
        return [f"M{i}" for i in range(self.state.macro_count)]

    def request_redraw(self) -> None:
        pass

    def set_status(self, text: str, level: str = "info") -> None:
        self.status = text
        self.status_level = level
        self.status_time = time.monotonic()

    # -- logging ---------------------------------------------------------
    def log(self, line: str) -> None:
        self.log_lines.append(line)
        if len(self.log_lines) > 500:
            self.log_lines = self.log_lines[-500:]

    def clear_log(self) -> None:
        self.log_lines = []
        self.set_status("Protocol log cleared.", "info")

    # -- modals ----------------------------------------------------------
    def open_modal(self, modal: Any) -> None:
        self.modals.append(modal)
        self.request_redraw()

    def close_modal(self) -> None:
        if self.modals:
            self.modals.pop()
        self.request_redraw()

    def show_help(self) -> None:
        self.open_modal(HelpModal(self))

    def show_log(self) -> None:
        self.open_modal(LogModal(self))

    def open_device_picker(self) -> None:
        self.open_modal(DevicePickerModal(self))

    # -- hotspots and mouse ---------------------------------------------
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
        if w > 0 and h > 0:
            self.base_hotspots.append(Hotspot(x, y, w, h, ident, on_click, on_double, on_wheel))

    def _dispatch_click(self, mx: int, my: int, force_double: bool = False) -> None:
        if self.modals:
            self.modals[-1].handle_click(mx, my, double=force_double)
            return
        for hotspot in reversed(self.base_hotspots):
            if not hotspot.contains(mx, my):
                continue
            now = time.monotonic()
            is_double = force_double or bool(
                self.last_click
                and self.last_click[0] == hotspot.id
                and now - self.last_click[1] < 0.45
            )
            if is_double:
                self.last_click = None
                if hotspot.on_double:
                    hotspot.on_double()
                elif hotspot.on_click:
                    hotspot.on_click()
            else:
                self.last_click = (hotspot.id, now)
                if hotspot.on_click:
                    hotspot.on_click()
            return

    def _dispatch_wheel(self, direction: int, mx: int, my: int) -> None:
        if self.modals:
            # A wheel event over a modal must never leak through to the page
            # behind it, even when the modal itself ignores the scroll.
            self.modals[-1].handle_wheel(direction, mx, my)
            return
        for hotspot in reversed(self.base_hotspots):
            if hotspot.contains(mx, my) and hotspot.on_wheel:
                hotspot.on_wheel(direction)
                return
        self.pages[self.page_index].on_wheel(direction, mx, my)

    def handle_mouse(self) -> None:
        try:
            event = curses.getmouse()
        except curses.error:
            return
        # ncurses builds differ: some return (id, x, y, z, bstate), older ones
        # return (id, x, y, bstate).
        if len(event) >= 5:
            _id, mx, my, _z, bstate = event[:5]
        else:
            _id, mx, my, bstate = event
        self.mouse_x, self.mouse_y = mx, my

        up = bool(bstate & getattr(curses, "BUTTON4_PRESSED", 0))
        down = bool(bstate & getattr(curses, "BUTTON5_PRESSED", 0))
        if up or down:
            self._dispatch_wheel(-1 if up else 1, mx, my)
            return

        pressed = bool(bstate & getattr(curses, "BUTTON1_PRESSED", 0))
        released = bool(bstate & getattr(curses, "BUTTON1_RELEASED", 0))
        clicked = bool(bstate & getattr(curses, "BUTTON1_CLICKED", 0))
        double = bool(bstate & getattr(curses, "BUTTON1_DOUBLE_CLICKED", 0))
        if not (pressed or released or clicked or double):
            return

        now = time.monotonic()
        last_x, last_y, last_t = self.last_mouse
        if (mx, my) == (last_x, last_y) and now - last_t < 0.02:
            return
        self.last_mouse = (mx, my, now)

        if double:
            # ncurses already recognised a double click.
            self._suppress_release = True
            self._dispatch_click(mx, my, force_double=True)
            return
        if pressed:
            # A separate press event: suppress the matching release, and use
            # our own timing to recognise a second press.
            self._suppress_release = True
            self._dispatch_click(mx, my)
            return
        if clicked:
            # A click synthesised by ncurses; ignore it if we already handled
            # the press that produced it.
            if self._suppress_release:
                self._suppress_release = False
                return
            self._dispatch_click(mx, my)
            return
        if released:
            if self._suppress_release:
                self._suppress_release = False
                return
            self._dispatch_click(mx, my)

    # -- device lifecycle ------------------------------------------------
    def connect_demo(self) -> None:
        try:
            self.connect_transport(DemoTransport())
        except ViaError as exc:
            self.set_status(str(exc), "bad")

    def connect_transport(self, transport: Transport) -> None:
        if self.client:
            self.client.disconnect()
            self.client = None
        client = Client(transport, self.log)
        self.set_status("Connecting…", "info")
        try:
            client.connect()
        except ViaError as exc:
            client.disconnect()
            self.set_status(str(exc), "bad")
            raise
        self.client = client
        self.state = client.state
        descriptor = client.descriptor()
        if self.forced_definition:
            definition = self.runtime.definition_for_path(self.forced_definition)
        else:
            definition = self.runtime.definition_for_device(
                descriptor.vendor_id, descriptor.product_id, descriptor.demo
            )
        self.definition = definition
        self.rows = definition.rows if definition.valid else 0
        self.cols = definition.cols if definition.valid else 0
        self.encoder_count = definition.encoder_count() if definition.valid else 0
        self.keymap = []
        self.encoder_values = []
        self.options = {}
        self.macros = []
        self.custom_values = {}
        self.load_state()
        self.set_status(
            f"Connected to {definition.name if definition.valid else descriptor.name}.",
            "ok" if definition.valid else "warn",
        )
        self.data_epoch += 1
        self.pages[self.page_index].on_enter()

    def disconnect_device(self) -> None:
        if self.client:
            self.client.disconnect()
        self.client = None
        self.state = DeviceState()
        self.definition = Definition()
        self.keymap = []
        self.encoder_values = []
        self.options = {}
        self.macros = []
        self.layer_count = 0
        self.rows = self.cols = 0
        self.encoder_count = 0
        self.data_epoch += 1
        self.set_status("Disconnected.", "warn")

    def load_state(self) -> None:
        if not self.client:
            return
        self.state = self.client.state
        try:
            self.uptime = self.client.read_uptime()
        except ViaError:
            self.uptime = 0
        if not self.definition.valid:
            self.keymap = []
            self.encoder_values = []
            self.options = {}
            self.macros = []
            self.layer_count = 0
            return
        self.rows = self.definition.rows
        self.cols = self.definition.cols
        self.layer_count = max(1, int(self.state.layer_count or 1))
        try:
            keymap = self.client.read_keymap(self.rows, self.cols, self.layer_count)
            for layer in keymap:
                if len(layer) < self.rows * self.cols:
                    layer.extend([0] * (self.rows * self.cols - len(layer)))
            self.keymap = keymap
        except ViaError as exc:
            self.keymap = [[0] * (self.rows * self.cols) for _ in range(self.layer_count)]
            self.set_status(f"Could not read the keymap: {exc}", "warn")

        self.encoder_count = self.definition.encoder_count()
        self.encoder_values = []
        for layer in range(self.layer_count):
            values: List[Tuple[int, int]] = []
            for encoder in range(self.encoder_count):
                try:
                    ccw = self.client.read_encoder(layer, encoder, False)
                    cw = self.client.read_encoder(layer, encoder, True)
                except ViaError:
                    ccw = cw = 0
                values.append((ccw, cw))
            self.encoder_values.append(values)

        if self.definition.layout_labels:
            try:
                packed = self.client.read_layout_options()
                self.options = unpack_layout_options(self.definition, packed)
            except ViaError:
                self.options = {i: 0 for i in range(len(self.definition.layout_labels))}
        else:
            self.options = {}

        self.macros = []
        self.custom_values = {}
        if self.state.macros_supported:
            try:
                buffer = self.client.read_macro_buffer()
                self.macros = macro_mod.parse_buffer(
                    buffer, self.protocol, self.state.macro_count, self.db
                )
            except ViaError as exc:
                self.macros = [[] for _ in range(max(0, self.state.macro_count))]
                self.set_status(f"Could not read macros: {exc}", "warn")
        else:
            self.macros = [[] for _ in range(max(0, self.state.macro_count))]

        self.data_epoch += 1

    def reload_from_device(self) -> None:
        if not self.client:
            self.set_status("Connect a keyboard first.", "warn")
            return
        self.load_state()
        self.pages[self.page_index].on_enter()
        self.set_status("Reloaded keyboard state.", "ok")

    def reload_definition(self) -> None:
        if not self.client:
            self.set_status("Connect a keyboard first.", "warn")
            return
        descriptor = self.client.descriptor()
        if self.forced_definition:
            definition = self.runtime.definition_for_path(self.forced_definition)
        elif descriptor.demo:
            definition = self.runtime.definition_for_path(self.runtime.data_dir / "demo.json")
        else:
            path = self.runtime.index.path_for(descriptor.vendor_id, descriptor.product_id)
            if path is not None:
                definition = self.runtime.definition_for_path(path)
            else:
                definition = Definition(
                    name="Unknown keyboard",
                    error=(
                        f"No VIA definition for {descriptor.vendor_id:04X}:{descriptor.product_id:04X}. "
                        "Import one from Settings."
                    ),
                )
        self.definition = definition
        self.rows = definition.rows if definition.valid else 0
        self.cols = definition.cols if definition.valid else 0
        self.encoder_count = definition.encoder_count() if definition.valid else 0
        self.load_state()
        self.pages[self.page_index].on_enter()
        if definition.valid:
            self.set_status(f"Loaded definition: {definition.name}.", "ok")
        else:
            self.set_status(definition.error, "bad")

    def load_definition_prompt(self) -> None:
        initial = str(self.definition.path) if self.valid and self.definition.path else ""

        def validate(text: str) -> Optional[str]:
            path = Path(text).expanduser()
            if not path.is_file():
                return f"File not found: {path}"
            return None

        def submit(text: str) -> None:
            path = Path(text).expanduser()
            definition = self.runtime.definition_for_path(path)
            self.forced_definition = str(path)
            if not definition.valid:
                self.set_status(definition.error, "bad")
                return
            self.definition = definition
            self.rows = definition.rows
            self.cols = definition.cols
            self.encoder_count = definition.encoder_count()
            self.load_state()
            self.pages[self.page_index].on_enter()
            self.set_status(f"Loaded definition: {definition.name}.", "ok")

        self.open_modal(PromptModal(
            self,
            "Import keyboard definition",
            "Path to a VIA JSON definition:",
            initial=initial,
            validator=validate,
            on_submit=submit,
        ))

    # -- save and load layout -------------------------------------------
    def _code_for(self, value: int) -> str:
        code = self.db.code_for(value, self.protocol)
        if code:
            return code
        return "KC_NO" if value == 0 else f"0x{value:04X}"

    def save_layout_prompt(self) -> None:
        if not self.connected or not self.valid:
            self.set_status("Connect a keyboard with a valid definition first.", "warn")
            return
        name = re.sub(r"[^A-Za-z0-9._-]+", "-", self.definition.name).strip("-") or "keyboard"
        initial = str(Path.home() / f"qqvia-{name}.json")

        def validate(text: str) -> Optional[str]:
            if not text.strip():
                return "Enter a file name."
            return None

        def submit(text: str) -> None:
            path = Path(text).expanduser()
            if path.suffix.lower() != ".json":
                path = path.with_suffix(path.suffix + ".json" if path.suffix else ".json")
            try:
                self.save_layout_file(path)
                self.set_status(f"Saved layout to {path}.", "ok")
            except (OSError, ValueError, ViaError) as exc:
                self.set_status(str(exc), "bad")

        self.open_modal(PromptModal(
            self,
            "Save layout",
            "Save the keymap, macros and encoders to:",
            initial=initial,
            validator=validate,
            on_submit=submit,
        ))

    def save_layout_file(self, path: Path) -> None:
        if not self.connected or not self.valid:
            raise ViaError("No keyboard with a valid definition is connected.")
        if len(self.keymap) < self.layer_count:
            raise ViaError("The keymap has not been loaded yet.")
        root: Dict[str, Any] = {
            "name": self.definition.name,
            "vendorProductId": (self.definition.vendor_id << 16) | self.definition.product_id,
            "layers": [],
        }
        for layer in range(self.layer_count):
            values = self.keymap[layer]
            if len(values) != self.rows * self.cols:
                raise ValueError(f"Layer {layer} has the wrong number of keys.")
            root["layers"].append([self._code_for(value) for value in values])
        if self.state.macros_supported:
            root["macros"] = [macro_mod.to_expression(sequence) for sequence in self.macros]
        if self.encoder_count > 0 and self.encoder_values:
            encoders = []
            for encoder in range(self.encoder_count):
                layers_array = []
                for layer in range(self.layer_count):
                    pair = (0, 0)
                    if layer < len(self.encoder_values) and encoder < len(self.encoder_values[layer]):
                        pair = self.encoder_values[layer][encoder]
                    layers_array.append([self._code_for(pair[0]), self._code_for(pair[1])])
                encoders.append(layers_array)
            root["encoders"] = encoders
        path.parent.mkdir(parents=True, exist_ok=True)
        with open(path, "w", encoding="utf-8") as handle:
            json.dump(root, handle, indent=2, ensure_ascii=False)
            handle.write("\n")

    def load_layout_prompt(self) -> None:
        if not self.connected or not self.valid:
            self.set_status("Connect a keyboard with a valid definition first.", "warn")
            return
        initial = str(Path.home())

        def validate(text: str) -> Optional[str]:
            path = Path(text).expanduser()
            if not path.is_file():
                return f"File not found: {path}"
            return None

        def submit(text: str) -> None:
            try:
                unknown = self.load_layout_file(Path(text).expanduser())
            except (OSError, ValueError, ViaError) as exc:
                self.set_status(str(exc), "bad")
                return
            if unknown:
                self.set_status(f"Loaded layout; {unknown} unknown keycodes were cleared.", "warn")
            else:
                self.set_status("Layout loaded from file.", "ok")

        self.open_modal(PromptModal(
            self,
            "Load layout",
            "Path to a saved VIA layout JSON:",
            initial=initial,
            validator=validate,
            on_submit=submit,
        ))

    def load_layout_file(self, path: Path) -> int:
        if not self.connected or not self.valid:
            raise ViaError("Connect a keyboard with a valid definition first.")
        with open(path, "r", encoding="utf-8") as handle:
            root = json.load(handle)
        if not isinstance(root, dict):
            raise ValueError("The layout file is not a JSON object.")
        expected = (self.definition.vendor_id << 16) | self.definition.product_id
        saved = root.get("vendorProductId", -1)
        if isinstance(saved, str):
            try:
                saved = int(saved, 16) if saved.lower().startswith("0x") else int(saved, 10)
            except ValueError:
                saved = -1
        try:
            saved = int(saved)
        except (TypeError, ValueError):
            saved = -1
        if saved != expected:
            raise ValueError(
                f"This layout was created for a different keyboard "
                f"({root.get('name', 'unknown')})."
            )
        layers = root.get("layers", [])
        if not isinstance(layers, list) or len(layers) != self.layer_count:
            raise ValueError(
                f"The file has {len(layers) if isinstance(layers, list) else 0} layers "
                f"but this keyboard has {self.layer_count}."
            )

        def parse_code(raw: Any) -> Tuple[int, bool]:
            code = str(raw).strip()
            if not code:
                return 0, True
            try:
                if code.lower().startswith("0x"):
                    return int(code[2:], 16) & 0xFFFF, True
                if code.isdigit() or (code.startswith("-") and code[1:].isdigit()):
                    return int(code, 10) & 0xFFFF, True
            except ValueError:
                return 0, False
            value = self.db.parse_expression(code, self.protocol)
            return (value, True) if value is not None else (0, False)

        keymap: List[List[int]] = []
        unknown = 0
        for layer_index, layer_value in enumerate(layers):
            if not isinstance(layer_value, list) or len(layer_value) != self.rows * self.cols:
                raise ValueError(
                    f"Layer {layer_index} has {len(layer_value) if isinstance(layer_value, list) else 0} "
                    f"keys; this keyboard needs {self.rows * self.cols}."
                )
            values = []
            for raw in layer_value:
                value, ok = parse_code(raw)
                if not ok:
                    unknown += 1
                values.append(value)
            keymap.append(values)
        self.client.write_keymap(keymap, self.cols)

        if self.state.macros_supported and "macros" in root:
            macro_values = root.get("macros", [])
            if not isinstance(macro_values, list) or len(macro_values) != self.state.macro_count:
                raise ValueError(
                    f"The file has {len(macro_values) if isinstance(macro_values, list) else 0} "
                    f"macros but this keyboard has {self.state.macro_count}."
                )
            parsed: macro_mod.MacroList = []
            for index, text in enumerate(macro_values):
                sequence, error = macro_mod.parse_expression(str(text))
                if error:
                    raise ValueError(f"Macro {index} is invalid: {error}")
                parsed.append(sequence or [])
            buffer = macro_mod.to_buffer(parsed, self.protocol, self.db)
            if len(buffer) > self.state.macro_buffer_size:
                raise ValueError(
                    f"The macros need {len(buffer)} bytes but the keyboard has "
                    f"{self.state.macro_buffer_size}."
                )
            self.client.write_macro_buffer(buffer)

        if self.encoder_count > 0 and "encoders" in root:
            encoders = root.get("encoders", [])
            if not isinstance(encoders, list) or len(encoders) != self.encoder_count:
                raise ValueError(
                    f"The file has {len(encoders) if isinstance(encoders, list) else 0} "
                    f"encoders but this keyboard has {self.encoder_count}."
                )
            for encoder, layers_array in enumerate(encoders):
                if not isinstance(layers_array, list) or len(layers_array) != self.layer_count:
                    raise ValueError(f"Encoder {encoder} has the wrong number of layers.")
                for layer, pair in enumerate(layers_array):
                    if not isinstance(pair, list) or len(pair) != 2:
                        raise ValueError(f"Encoder {encoder} layer {layer} needs two keycodes.")
                    ccw, ok_ccw = parse_code(pair[0])
                    cw, ok_cw = parse_code(pair[1])
                    if not ok_ccw or not ok_cw:
                        unknown += 1
                    self.client.write_encoder(layer, encoder, False, ccw)
                    self.client.write_encoder(layer, encoder, True, cw)
        self.load_state()
        return unknown

    # -- custom values ---------------------------------------------------
    def schedule_custom_save(self, delay: float = 0.45) -> None:
        self.custom_save_due = time.monotonic() + delay

    def _flush_custom_save(self) -> None:
        if self.custom_save_due is None:
            return
        if time.monotonic() < self.custom_save_due:
            return
        self.custom_save_due = None
        if not self.client:
            return
        try:
            self.client.save_custom_values()
        except ViaError as exc:
            self.set_status(f"Could not save custom values: {exc}", "bad")

    def tick(self) -> None:
        self._flush_custom_save()
        if self.modals:
            return
        if self.page_index == 4:
            tester = self.pages[4]
            if isinstance(tester, TesterPage):
                tester.poll()

    # -- key handling ----------------------------------------------------
    def switch_page(self, index: int) -> None:
        index = max(0, min(len(self.pages) - 1, index))
        if index == self.page_index:
            return
        self.page_index = index
        self.pages[index].on_enter()
        self.request_redraw()

    def handle_key(self, ch: Any) -> None:
        # get_wch() returns printable keys as one-character strings and may
        # return control keys such as Enter or Tab as strings too.  Normalize
        # those to integer codes so page handlers behave consistently.
        if isinstance(ch, str):
            if ch in ("\n", "\r"):
                ch = 10
            elif ch == "\t":
                ch = 9
            elif ch == "\x1b":
                ch = 27
            elif len(ch) == 1 and ord(ch) < 32:
                ch = ord(ch)
        if ch == 17:  # Ctrl+Q
            self.running = False
            return
        if self.modals:
            if self.modals[-1].handle_key(ch):
                return
        if ch == curses.KEY_RESIZE:
            self.request_redraw()
            return
        if ch == curses.KEY_F1 or ch == "?":
            self.show_help()
            return
        if ch == curses.KEY_F2:
            self.show_log()
            return
        if ch == 4:  # Ctrl+D
            self.open_device_picker()
            return
        if ch == 18:  # Ctrl+R
            self.reload_from_device()
            return
        if ch == 9:  # Tab
            self.switch_page((self.page_index + 1) % len(self.pages))
            return
        if ch == curses.KEY_BTAB:
            self.switch_page((self.page_index - 1) % len(self.pages))
            return
        if isinstance(ch, str) and ch.isdigit() and ch != "0":
            index = int(ch) - 1
            if 0 <= index < len(self.pages):
                self.switch_page(index)
                return
        if self.pages[self.page_index].handle_key(ch):
            return
        if isinstance(ch, str) and ch in ("q", "Q"):
            # Never quit on a bare letter while typing, but pages consume text.
            return

    # -- rendering -------------------------------------------------------
    def _draw_header(self, screen: Screen) -> None:
        h, w = screen.h, screen.w
        screen.fill(0, 0, 1, w, " ", "header")
        screen.put(0, 1, "QQVia", "title")
        screen.put(0, 7, "TUI", "dim")
        descriptor = self.descriptor
        name = self.definition.name if self.valid else (descriptor.name if self.client else "No keyboard")
        detail = ""
        if self.client:
            detail = f"Protocol {self.protocol} · {self.layer_count} layers"
            if descriptor.demo:
                detail = "Demo · " + detail
            elif descriptor.vendor_id or descriptor.product_id:
                detail += f" · {descriptor.id_string()}"
        if name:
            screen.put(0, 11, truncate(name, max(4, w - 40)), "text")
        if detail:
            screen.put(0, max(12, w - 34 - len(detail)), truncate(detail, 33), "dim")
        pill = " Disconnected " if not self.connected else (" Demo " if descriptor.demo else " Connected ")
        style = "bad" if not self.connected else ("warn" if descriptor.demo else "good")
        pill_x = w - text_width(pill) - 1
        screen.put(0, pill_x, pill, style)
        self.add_hotspot(pill_x, 0, text_width(pill), 1, "header.device", self.open_device_picker)

    def _draw_tabs(self, screen: Screen) -> None:
        y = 1
        screen.put(y, 1, " ", "text")
        x = 2
        self.tab_rects = []
        for index, page in enumerate(self.pages):
            label = f" {index + 1} {page.name} "
            bw = text_width(label)
            active = index == self.page_index
            screen.put(y, x, label, "tab_active" if active else "tab_inactive")
            if active:
                screen.put(y + 1, x + 1, "▔" * max(1, bw - 2), "accent")
            self.add_hotspot(x, y, bw, 1, f"tab.{index}", lambda i=index: self.switch_page(i))
            self.tab_rects.append((x, y, bw, 1))
            x += bw
            if x >= screen.w - 2:
                break
        screen.hline(2, 0, screen.w, "─", "border")

    def _draw_footer(self, screen: Screen) -> None:
        h, w = screen.h, screen.w
        screen.hline(h - 2, 0, w, "─", "border")
        style = {
            "info": "dim", "ok": "good", "warn": "warn", "bad": "bad",
        }.get(self.status_level, "dim")
        hints = self.pages[self.page_index].hints()
        hint_w = min(max(20, w // 3), text_width(hints))
        status_w = max(8, w - hint_w - 3)
        screen.put(h - 1, 1, pad_text(" " + self.status, status_w - 1), style)
        screen.put(h - 1, w - hint_w - 1, truncate(hints, hint_w), "dim")

    def render(self) -> None:
        if self.stdscr is None:
            return
        if self.theme is None:
            self.theme = Theme(self.stdscr)
        screen = Screen(self.stdscr, self.theme)
        self.screen = screen
        self.base_hotspots = []
        self.stdscr.erase()
        if screen.h < 14 or screen.w < 54:
            screen.put(0, 0, "QQVia TUI needs at least 54×14 cells.", "warn")
            screen.put(1, 0, f"Current size: {screen.w}×{screen.h}. Resize the terminal.", "dim")
            self.stdscr.refresh()
            return
        self._draw_header(screen)
        self._draw_tabs(screen)
        body = (0, 3, screen.w, screen.h - 5)
        if self.modals:
            # Draw an opaque backdrop instead of the page; this keeps modal
            # overlays clean and avoids stray text bleeding around their edges.
            screen.fill(3, 0, screen.h - 5, screen.w, " ", "text")
        else:
            try:
                self.pages[self.page_index].render(screen, body)
            except Exception as exc:
                screen.put(4, 2, f"Page error: {exc}", "bad")
        self._draw_footer(screen)
        if self.modals:
            try:
                self.modals[-1].render(screen)
            except Exception as exc:
                screen.put(4, 2, f"Dialog error: {exc}", "bad")
        self.stdscr.refresh()

    # -- main loop -------------------------------------------------------
    def initial_connect(self) -> None:
        if self.start_demo:
            self.connect_demo()
            return
        devices = enumerate_devices()
        if self.start_device:
            for info in devices:
                if info.path == self.start_device:
                    try:
                        self.connect_transport(HidTransport(info))
                    except ViaError as exc:
                        self.set_status(str(exc), "bad")
                    return
            self.set_status(f"Device not found: {self.start_device}", "bad")
            self.open_device_picker()
            return
        raw = [info for info in devices if info.raw_hid]
        if len(raw) == 1:
            try:
                self.connect_transport(HidTransport(raw[0]))
                return
            except ViaError as exc:
                self.set_status(str(exc), "warn")
        self.open_device_picker()

    def run(self) -> int:
        os.environ.setdefault("ESCDELAY", "25")
        try:
            locale.setlocale(locale.LC_ALL, "")
        except locale.Error:
            try:
                locale.setlocale(locale.LC_ALL, "C.UTF-8")
            except locale.Error:
                pass
        stdscr = None
        try:
            stdscr = curses.initscr()
            self.stdscr = stdscr
            curses.noecho()
            curses.cbreak()
            # Ctrl+S and Ctrl+Q are used by the app; without this, the tty's
            # IXON flow control would swallow Ctrl+S and freeze the display.
            try:
                import termios

                fd = sys.stdin.fileno()
                attrs = termios.tcgetattr(fd)
                attrs[0] &= ~(termios.IXON | termios.IXOFF)
                termios.tcsetattr(fd, termios.TCSANOW, attrs)
            except (ImportError, OSError, ValueError):
                pass
            stdscr.keypad(True)
            stdscr.timeout(100)
            try:
                curses.curs_set(0)
            except curses.error:
                pass
            try:
                curses.mousemask(
                    curses.ALL_MOUSE_EVENTS
                    | getattr(curses, "REPORT_MOUSE_POSITION", 0)
                )
            except curses.error:
                pass
            self.theme = Theme(stdscr)
            self.initial_connect()
            while self.running:
                self.tick()
                self.render()
                try:
                    ch = stdscr.get_wch()
                except curses.error:
                    continue
                if ch == curses.KEY_MOUSE:
                    self.handle_mouse()
                elif ch == curses.KEY_RESIZE:
                    self.render()
                else:
                    self.handle_key(ch)
            return 0
        finally:
            if stdscr is not None:
                try:
                    stdscr.keypad(False)
                except curses.error:
                    pass
                try:
                    curses.nocbreak()
                    curses.echo()
                    curses.curs_set(1)
                except curses.error:
                    pass
                try:
                    curses.endwin()
                except curses.error:
                    pass


# ---------------------------------------------------------------------------
# Self-test
# ---------------------------------------------------------------------------

def run_self_test(root: Optional[str] = None) -> int:
    failures = 0
    checks = 0

    def check(name: str, function: Callable[[], Any]) -> None:
        nonlocal failures, checks
        checks += 1
        try:
            result = function()
            if result is False:
                raise AssertionError("returned False")
            print(f"  ✓ {name}")
        except Exception as exc:
            failures += 1
            print(f"  ✗ {name}: {exc}")

    print("QQVia TUI self-test")
    try:
        rt = init_runtime(Path(root).expanduser() if root else None)
    except Exception as exc:
        print(f"  ✗ runtime: {exc}")
        return 1
    db = rt.db
    print(f"  root: {rt.root}")
    print(f"  definitions indexed: {len(rt.index.entries)}")

    def keycodes() -> None:
        assert len(db.groups) >= 5, "no keycode groups"
        assert db.map_for_protocol(13), "empty v13 map"
        assert db.value_for("KC_A", 13) != 0
        for expression in (
            "KC_A", "MO(1)", "LT(2, KC_B)", "MT(MOD_LCTL, KC_A)",
            "LCTL(KC_C)", "LM(2, MOD_LSFT)", "OSM(MOD_LSFT)",
            "CUSTOM(0)", "MACRO(1)", "0x1234",
        ):
            value = db.parse_expression(expression, 13)
            if expression != "0x1234":
                assert value is not None, f"cannot parse {expression}"
        for value in (db.value_for("KC_A", 13), db.value_for("KC_ESC", 13)):
            advanced = db.advanced_expression(value, 13)
            if advanced:
                assert db.parse_expression(advanced, 13) == value, f"roundtrip failed: {advanced}"

    def layout() -> None:
        definition = rt.demo_definition
        assert definition.valid, definition.error
        assert definition.rows == 5 and definition.cols == 15
        assert len(definition.layout.keys) >= 60, len(definition.layout.keys)
        assert len(definition.layout_labels) == 1
        assert definition.encoder_count() == 1
        assert len(definition.layout.visible_keys({0: 0})) >= 60
        assert len(definition.layout.visible_keys({0: 1})) > len(
            definition.layout.visible_keys({0: 0})
        )

    def options() -> None:
        definition = rt.demo_definition
        packed = pack_layout_options(definition, {0: 1})
        assert packed == 1, packed
        assert unpack_layout_options(definition, packed) == {0: 1}
        packed = pack_layout_options(definition, {0: 0})
        assert unpack_layout_options(definition, packed) == {0: 0}

    def show_if() -> None:
        values = {"id_demo_effect": 3}
        visible, ok = evaluate_show_if("{id_demo_effect} >= 2", values)
        assert ok and visible
        values = {"id_demo_effect": 1}
        visible, ok = evaluate_show_if("{id_demo_effect} >= 2", values)
        assert ok and not visible
        visible, ok = evaluate_show_if("({a} == 1 && {b} != 2) || 0", {"a": 1, "b": 3})
        assert ok and visible

    def macro_language() -> None:
        expression = "Hello {KC_A} {+KC_LCTL}{-KC_LCTL} {50}"
        sequence, error = macro_mod.parse_expression(expression)
        assert not error and sequence, error
        assert macro_mod.to_expression(sequence or []) == expression
        assert macro_mod.validate_expression("unclosed {") is not None
        buffer = macro_mod.to_buffer([sequence or []], 13, db)
        parsed = macro_mod.parse_buffer(buffer, 13, 1, db)
        assert len(parsed) == 1 and any(a.type == "text" for a in parsed[0])

    def demo() -> None:
        reset_demo = __import__("qqvia_tui.via", fromlist=["reset_demo_state"]).reset_demo_state
        reset_demo()
        client = Client(DemoTransport())
        client.connect()
        try:
            assert client.state.protocol == 13, client.state.protocol
            assert client.state.layer_count == 4
            assert client.state.macros_supported
            assert client.state.macro_count == 8
            keymap = client.read_keymap(5, 15, 4)
            assert len(keymap) == 4 and len(keymap[0]) == 75
            assert keymap[0][0] == db.value_for("KC_ESC", 13)
            original = keymap[0][1]
            client.write_keycode(0, 0, 1, db.value_for("KC_A", 13))
            assert client.read_keycode(0, 0, 1) == db.value_for("KC_A", 13)
            client.write_keycode(0, 0, 1, original)
            encoder = client.read_encoder(0, 0, False)
            assert encoder == db.value_for("KC_VOLD", 13)
            client.write_layout_options(1)
            assert client.read_layout_options() == 1
            client.write_layout_options(0)
            assert client.get_custom_value(0, 1, 1) == b"\xc8"
            client.set_custom_value(0, 1, b"\x2a")
            assert client.get_custom_value(0, 1, 1) == b"\x2a"
            client.save_custom_values()
            matrix = client.read_matrix_state(0)
            assert len(matrix) > 0
            buffer = client.read_macro_buffer()
            parsed = macro_mod.parse_buffer(buffer, 13, 8, db)
            assert len(parsed) == 8
            assert any(a.type == "text" for a in parsed[0])
            client.write_macro_buffer(buffer)
            reset_demo()
        finally:
            client.disconnect()

    print("\nCore:")
    check("keycode database and expressions", keycodes)
    check("KLE layout parsing and encoders", layout)
    check("layout option packing", options)
    check("showIf evaluator", show_if)
    check("macro language and buffer", macro_language)
    check("demo keyboard over VIA protocol", demo)

    print(f"\n{checks - failures}/{checks} checks passed.")
    return 0 if failures == 0 else 1


# ---------------------------------------------------------------------------
# Entry point
# ---------------------------------------------------------------------------

def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        prog="qqvia-tui",
        description="A lightweight, mouse-friendly VIA keyboard configurator for the terminal.",
    )
    parser.add_argument("--demo", action="store_true", help="connect the built-in demo keyboard")
    parser.add_argument("--device", metavar="PATH", help="connect a specific /dev/hidrawN device")
    parser.add_argument("--definition", metavar="FILE", help="use a specific VIA definition JSON")
    parser.add_argument("--root", metavar="DIR", help="QQVia data root (contains data/ and definitions/)")
    parser.add_argument("--self-test", action="store_true", help="run non-interactive checks and exit")
    parser.add_argument("--version", action="version", version=f"QQVia TUI {__version__}")
    return parser


def main(argv: Optional[List[str]] = None) -> int:
    args = build_parser().parse_args(argv)
    root = Path(args.root).expanduser() if args.root else None
    if args.self_test:
        return run_self_test(str(root) if root else None)
    try:
        rt = init_runtime(root)
    except Exception as exc:
        print(f"qqvia-tui: {exc}", file=sys.stderr)
        return 1
    app = App(
        rt,
        start_demo=args.demo,
        start_device=args.device,
        forced_definition=args.definition,
    )
    try:
        return app.run()
    except KeyboardInterrupt:
        return 130
    except Exception:
        traceback.print_exc()
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
