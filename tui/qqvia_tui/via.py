# QQVia TUI - HID and VIA protocol client
# Copyright (C) 2026 QQVia contributors
# SPDX-License-Identifier: MIT
"""Raw HID transport, in-process demo keyboard and VIA protocol client.

Ported from src/core/hid.cpp, src/core/demo.cpp and src/core/via.cpp.  The
transport always exchanges fixed 32-byte reports, exactly like the Qt core.
"""

from __future__ import annotations

import errno
import os
import select
import struct
import time
from dataclasses import dataclass, field
from typing import Callable, Dict, List, Optional, Tuple

from . import macros
from .keycodes import KeycodeDatabase, database


REPORT_SIZE = 32
MAX_CHUNK = 28

GET_PROTOCOL_VERSION = 0x01
GET_KEYBOARD_VALUE = 0x02
SET_KEYBOARD_VALUE = 0x03
GET_KEYCODE = 0x04
SET_KEYCODE = 0x05
RESET_KEYMAP = 0x06
CUSTOM_SET_VALUE = 0x07
CUSTOM_GET_VALUE = 0x08
CUSTOM_SAVE = 0x09
EEPROM_RESET = 0x0A
BOOTLOADER_JUMP = 0x0B
MACRO_GET_COUNT = 0x0C
MACRO_GET_BUFFER_SIZE = 0x0D
MACRO_GET_BUFFER = 0x0E
MACRO_SET_BUFFER = 0x0F
MACRO_RESET = 0x10
GET_LAYER_COUNT = 0x11
GET_BUFFER = 0x12
SET_BUFFER = 0x13
GET_ENCODER = 0x14
SET_ENCODER = 0x15
UNHANDLED = 0xFF

VALUE_UPTIME = 0x01
VALUE_LAYOUT_OPTIONS = 0x02
VALUE_SWITCH_MATRIX_STATE = 0x03
VALUE_FIRMWARE_VERSION = 0x04
VALUE_DEVICE_INDICATION = 0x05
VALUE_KEYCODES_VERSION = 0x06


class ViaError(Exception):
    pass


@dataclass
class DeviceDescriptor:
    name: str = ""
    manufacturer: str = ""
    serial: str = ""
    path: str = ""
    vendor_id: int = 0
    product_id: int = 0
    demo: bool = False

    def id_string(self) -> str:
        return f"{self.vendor_id & 0xFFFF:04X}:{self.product_id & 0xFFFF:04X}"


@dataclass
class DeviceState:
    protocol: int = 0
    firmware_version: int = 0
    keycodes_version: int = 0
    layer_count: int = 0
    macro_count: int = 0
    macro_buffer_size: int = 0
    macros_supported: bool = False
    encoders_supported: bool = False


class Transport:
    def descriptor(self) -> DeviceDescriptor:
        raise NotImplementedError

    def open(self) -> None:
        raise NotImplementedError

    def close(self) -> None:
        raise NotImplementedError

    def is_open(self) -> bool:
        raise NotImplementedError

    def send_report(self, report: bytes) -> None:
        raise NotImplementedError

    def read_report(self, timeout: float) -> bytes:
        raise NotImplementedError

    def supports_reset(self) -> bool:
        return True

    def supports_bootloader(self) -> bool:
        return True


# ---------------------------------------------------------------------------
# Demo keyboard
# ---------------------------------------------------------------------------

DEMO_ROWS = 5
DEMO_COLS = 15
DEMO_LAYERS = 4
DEMO_ENCODERS = 1


@dataclass
class DemoState:
    keymap: List[int] = field(default_factory=list)
    encoders: List[int] = field(default_factory=list)
    macros: bytearray = field(default_factory=bytearray)
    layout_options: int = 0
    custom: Dict[int, bytes] = field(default_factory=dict)
    uptime: int = 1234


_demo_state: Optional[DemoState] = None


def _kc(code: str, db: KeycodeDatabase) -> int:
    value = db.parse_expression(code, 13)
    return value if value is not None else 0


def _set_key(keymap: List[int], layer: int, row: int, col: int, code: str, db: KeycodeDatabase) -> None:
    index = layer * DEMO_ROWS * DEMO_COLS + row * DEMO_COLS + col
    if 0 <= index < len(keymap):
        keymap[index] = _kc(code, db)


def build_demo_defaults(db: KeycodeDatabase) -> DemoState:
    state = DemoState()
    state.keymap = [0] * (DEMO_LAYERS * DEMO_ROWS * DEMO_COLS)
    state.encoders = [0] * (DEMO_LAYERS * 2)

    row0 = ["KC_ESC", "KC_1", "KC_2", "KC_3", "KC_4", "KC_5", "KC_6", "KC_7",
            "KC_8", "KC_9", "KC_0", "KC_MINS", "KC_EQL", "KC_BSPC"]
    for col, code in enumerate(row0):
        _set_key(state.keymap, 0, 0, col, code, db)
    _set_key(state.keymap, 0, 0, 14, "KC_NO", db)

    row1 = ["KC_TAB", "KC_Q", "KC_W", "KC_E", "KC_R", "KC_T", "KC_Y",
            "KC_U", "KC_I", "KC_O", "KC_P", "KC_LBRC", "KC_RBRC", "KC_BSLS"]
    for col, code in enumerate(row1):
        _set_key(state.keymap, 0, 1, col, code, db)

    row2 = ["KC_CAPS", "KC_A", "KC_S", "KC_D", "KC_F", "KC_G", "KC_H",
            "KC_J", "KC_K", "KC_L", "KC_SCLN", "KC_QUOT", "KC_ENT"]
    for col, code in enumerate(row2):
        _set_key(state.keymap, 0, 2, col, code, db)

    row3 = ["KC_LSFT", "KC_Z", "KC_X", "KC_C", "KC_V", "KC_B", "KC_N",
            "KC_M", "KC_COMM", "KC_DOT", "KC_SLSH", "KC_RSFT"]
    for col, code in enumerate(row3):
        _set_key(state.keymap, 0, 3, col, code, db)

    row4 = ["KC_LCTL", "KC_LGUI", "KC_LALT", "KC_SPC", "KC_RALT", "MO(1)", "MO(2)"]
    for col, code in enumerate(row4):
        _set_key(state.keymap, 0, 4, col, code, db)

    fkeys = ["KC_F1", "KC_F2", "KC_F3", "KC_F4", "KC_F5", "KC_F6",
             "KC_F7", "KC_F8", "KC_F9", "KC_F10", "KC_F11", "KC_F12"]
    for col, code in enumerate(fkeys):
        _set_key(state.keymap, 1, 0, col, code, db)
    _set_key(state.keymap, 1, 0, 12, "KC_PSCR", db)
    _set_key(state.keymap, 1, 0, 13, "KC_DEL", db)
    _set_key(state.keymap, 1, 0, 14, "KC_NO", db)
    _set_key(state.keymap, 1, 2, 9, "KC_LEFT", db)
    _set_key(state.keymap, 1, 2, 10, "KC_DOWN", db)
    _set_key(state.keymap, 1, 2, 11, "KC_UP", db)
    _set_key(state.keymap, 1, 2, 12, "KC_RGHT", db)
    _set_key(state.keymap, 1, 1, 11, "KC_HOME", db)
    _set_key(state.keymap, 1, 1, 12, "KC_PGUP", db)
    _set_key(state.keymap, 1, 3, 10, "KC_END", db)
    _set_key(state.keymap, 1, 3, 11, "KC_PGDN", db)

    media = ["KC_TRNS", "KC_MPLY", "KC_MPRV", "KC_MNXT", "KC_VOLD", "KC_VOLU", "KC_MUTE"]
    for col, code in enumerate(media):
        _set_key(state.keymap, 2, 0, col, code, db)

    light = ["KC_TRNS", "UG_TOGG", "UG_NEXT", "UG_PREV", "UG_HUEU", "UG_HUED",
             "UG_SATU", "UG_SATD", "UG_VALU", "UG_VALD", "UG_SPDU", "UG_SPDD"]
    for col, code in enumerate(light):
        _set_key(state.keymap, 3, 0, col, code, db)

    state.encoders[0] = _kc("KC_VOLD", db)
    state.encoders[1] = _kc("KC_VOLU", db)
    state.encoders[2] = _kc("KC_PGDN", db)
    state.encoders[3] = _kc("KC_PGUP", db)

    macro_list: macros.MacroList = []
    for expression in ("Hello from QQVia!", "{KC_LCTL,KC_C}", "QQVia {50} macro"):
        sequence, _ = macros.parse_expression(expression)
        macro_list.append(sequence or [])
    while len(macro_list) < 8:
        macro_list.append([])
    buffer = bytearray(macros.to_buffer(macro_list, 13, db))
    buffer.extend(b"\0" * max(0, 512 - len(buffer)))
    state.macros = buffer[:512] if len(buffer) > 512 else buffer

    state.custom = {
        0x0001: bytes([200]),       # brightness
        0x0002: bytes([3]),         # effect
        0x0003: bytes([128]),       # speed
        0x0004: bytes([170, 210]),  # hue, saturation
        0x0005: bytes([5]),         # knob step
        0x0006: bytes([0]),         # knob reverse
    }
    return state


def demo_state(db: Optional[KeycodeDatabase] = None) -> DemoState:
    global _demo_state
    if _demo_state is None:
        _demo_state = build_demo_defaults(db or database())
    return _demo_state


def reset_demo_state() -> None:
    global _demo_state
    _demo_state = build_demo_defaults(database())


class DemoTransport(Transport):
    def __init__(self) -> None:
        self._open = False
        self._pending = b""

    def descriptor(self) -> DeviceDescriptor:
        return DeviceDescriptor(
            name="QQVia Demo 65",
            manufacturer="QQVia",
            serial="DEMO-0001",
            path="demo://keyboard",
            vendor_id=0x1209,
            product_id=0x0001,
            demo=True,
        )

    def open(self) -> None:
        self._open = True

    def close(self) -> None:
        self._open = False

    def is_open(self) -> bool:
        return self._open

    def send_report(self, report: bytes) -> None:
        if not self._open:
            raise ViaError("The demo keyboard is not open.")
        self._pending = self._handle(report)

    def read_report(self, timeout: float) -> bytes:
        if not self._open:
            raise ViaError("The demo keyboard is not open.")
        out = self._pending
        self._pending = b""
        return out

    def supports_bootloader(self) -> bool:
        return False

    def _handle(self, command: bytes) -> bytes:
        reply = bytearray(REPORT_SIZE)
        if command:
            reply[0] = command[0]
        if not command:
            return bytes(reply)

        def arg(index: int) -> int:
            return command[index] if index < len(command) else 0

        command_id = command[0]
        state = demo_state()

        if command_id == GET_PROTOCOL_VERSION:
            reply[1] = 0x00
            reply[2] = 0x0D
        elif command_id == GET_KEYBOARD_VALUE:
            value_id = arg(1)
            reply[1] = value_id
            if value_id == VALUE_LAYOUT_OPTIONS:
                reply[2] = (state.layout_options >> 24) & 0xFF
                reply[3] = (state.layout_options >> 16) & 0xFF
                reply[4] = (state.layout_options >> 8) & 0xFF
                reply[5] = state.layout_options & 0xFF
            elif value_id == VALUE_UPTIME:
                value = state.uptime
                reply[2] = (value >> 24) & 0xFF
                reply[3] = (value >> 16) & 0xFF
                reply[4] = (value >> 8) & 0xFF
                reply[5] = value & 0xFF
            elif value_id == VALUE_FIRMWARE_VERSION:
                reply[2:6] = b"\x00\x01\x00\x00"
            elif value_id == VALUE_KEYCODES_VERSION:
                reply[2:6] = b"\x00\x00\x00\x09"
            elif value_id == VALUE_SWITCH_MATRIX_STATE:
                offset = arg(2)
                bytes_per_row = (DEMO_COLS + 7) // 8
                out = 3
                row = 0
                while row < DEMO_ROWS and row + offset < DEMO_ROWS:
                    for _ in range(bytes_per_row):
                        if out < REPORT_SIZE:
                            reply[out] = 0
                            out += 1
                    row += 1
            else:
                reply[0] = UNHANDLED
        elif command_id == SET_KEYBOARD_VALUE:
            value_id = arg(1)
            if value_id == VALUE_LAYOUT_OPTIONS:
                state.layout_options = (
                    (arg(2) << 24) | (arg(3) << 16) | (arg(4) << 8) | arg(5)
                )
            elif value_id != VALUE_DEVICE_INDICATION:
                reply[0] = UNHANDLED
        elif command_id == GET_KEYCODE:
            layer, row, col = arg(1), arg(2), arg(3)
            index = layer * DEMO_ROWS * DEMO_COLS + row * DEMO_COLS + col
            value = state.keymap[index] if 0 <= index < len(state.keymap) else 0
            reply[4] = (value >> 8) & 0xFF
            reply[5] = value & 0xFF
        elif command_id == SET_KEYCODE:
            layer, row, col = arg(1), arg(2), arg(3)
            index = layer * DEMO_ROWS * DEMO_COLS + row * DEMO_COLS + col
            if 0 <= index < len(state.keymap):
                state.keymap[index] = ((arg(4) << 8) | arg(5)) & 0xFFFF
        elif command_id == RESET_KEYMAP:
            defaults = build_demo_defaults(database())
            state.keymap = defaults.keymap
            state.encoders = defaults.encoders
        elif command_id == GET_LAYER_COUNT:
            reply[1] = DEMO_LAYERS
        elif command_id == GET_BUFFER:
            offset = (arg(1) << 8) | arg(2)
            size = min(arg(3), MAX_CHUNK)
            keymap = state.keymap
            for index in range(size):
                byte_index = offset + index
                key_index = byte_index // 2
                high = (byte_index % 2) == 0
                value = keymap[key_index] if 0 <= key_index < len(keymap) else 0
                reply[4 + index] = ((value >> 8) & 0xFF) if high else (value & 0xFF)
        elif command_id == SET_BUFFER:
            offset = (arg(1) << 8) | arg(2)
            size = min(arg(3), MAX_CHUNK)
            keymap = state.keymap
            for index in range(size):
                byte_index = offset + index
                key_index = byte_index // 2
                if key_index < 0 or key_index >= len(keymap):
                    continue
                value = arg(4 + index)
                if byte_index % 2 == 0:
                    keymap[key_index] = (keymap[key_index] & 0x00FF) | (value << 8)
                else:
                    keymap[key_index] = (keymap[key_index] & 0xFF00) | value
        elif command_id == GET_ENCODER:
            layer, index, direction = arg(1), arg(2), 1 if arg(3) else 0
            slot = layer * 2 + direction
            value = state.encoders[slot] if index == 0 and slot < len(state.encoders) else 0
            reply[4] = (value >> 8) & 0xFF
            reply[5] = value & 0xFF
        elif command_id == SET_ENCODER:
            layer, index, direction = arg(1), arg(2), 1 if arg(3) else 0
            slot = layer * 2 + direction
            if index == 0 and slot < len(state.encoders):
                state.encoders[slot] = ((arg(4) << 8) | arg(5)) & 0xFFFF
        elif command_id == MACRO_GET_COUNT:
            reply[1] = 8
        elif command_id == MACRO_GET_BUFFER_SIZE:
            reply[1] = (len(state.macros) >> 8) & 0xFF
            reply[2] = len(state.macros) & 0xFF
        elif command_id == MACRO_GET_BUFFER:
            offset = (arg(1) << 8) | arg(2)
            size = min(arg(3), MAX_CHUNK)
            for index in range(size):
                if offset + index < len(state.macros):
                    reply[4 + index] = state.macros[offset + index]
        elif command_id == MACRO_SET_BUFFER:
            offset = (arg(1) << 8) | arg(2)
            size = min(arg(3), MAX_CHUNK)
            if offset + size > len(state.macros):
                state.macros.extend(b"\0" * (offset + size - len(state.macros)))
            for index in range(size):
                state.macros[offset + index] = arg(4 + index)
        elif command_id == MACRO_RESET:
            for index in range(len(state.macros)):
                state.macros[index] = 0
        elif command_id == CUSTOM_GET_VALUE:
            channel, value_id = arg(1), arg(2)
            reply[1] = channel
            reply[2] = value_id
            value = state.custom.get((channel << 8) | value_id, b"")
            for index, byte in enumerate(value):
                if 3 + index < REPORT_SIZE:
                    reply[3 + index] = byte
        elif command_id == CUSTOM_SET_VALUE:
            channel, value_id = arg(1), arg(2)
            value = bytearray(command[3:])
            while len(value) > 1 and value[-1] == 0:
                value.pop()
            state.custom[(channel << 8) | value_id] = bytes(value)
        elif command_id == CUSTOM_SAVE:
            pass
        elif command_id == EEPROM_RESET:
            reset_demo_state()
        elif command_id == BOOTLOADER_JUMP:
            reply[0] = UNHANDLED
        else:
            reply[0] = UNHANDLED
        return bytes(reply)


# ---------------------------------------------------------------------------
# Raw HID transport
# ---------------------------------------------------------------------------

def _read_text(path: os.PathLike[str] | str) -> str:
    try:
        with open(path, "r", encoding="utf-8", errors="replace") as handle:
            return handle.read().strip()
    except OSError:
        return ""


def _read_binary(path: os.PathLike[str] | str) -> bytes:
    try:
        with open(path, "rb") as handle:
            return handle.read()
    except OSError:
        return b""


def _read_item_value(descriptor: bytes, start: int, size: int) -> int:
    value = 0
    for index in range(size):
        if start + index < len(descriptor):
            value |= descriptor[start + index] << (8 * index)
    return value


def is_raw_hid_descriptor(descriptor: bytes) -> bool:
    if not descriptor:
        return False
    usage_page = 0
    local_usages: List[int] = []
    index = 0
    while index < len(descriptor):
        prefix = descriptor[index]
        index += 1
        if prefix == 0xFE:
            if index + 1 >= len(descriptor):
                break
            data_size = descriptor[index]
            index += 2 + data_size
            continue
        size = prefix & 0x03
        if size == 3:
            size = 4
        if index + size > len(descriptor):
            break
        value = _read_item_value(descriptor, index, size)
        index += size
        item_type = (prefix >> 2) & 0x03
        tag = (prefix >> 4) & 0x0F

        if item_type == 1:  # global
            if tag == 0:
                usage_page = value
        elif item_type == 2:  # local
            if tag == 0:
                local_usages.append(value)
        elif item_type == 0:  # main
            collection = tag == 10
            end_collection = tag == 12
            if collection:
                for usage in local_usages:
                    page = usage_page
                    item_id = usage & 0xFFFF
                    if size == 4:
                        page = (usage >> 16) & 0xFFFF
                        item_id = usage & 0xFFFF
                    if page == 0xFF60 and item_id == 0x61:
                        return True
            if collection or end_collection or tag in (8, 9, 11):
                local_usages.clear()
    return False


@dataclass
class HidDeviceInfo:
    path: str = ""
    name: str = ""
    manufacturer: str = ""
    serial: str = ""
    vendor_id: int = 0
    product_id: int = 0
    bus: int = 0
    raw_hid: bool = False


def describe_error(code: Optional[int] = None) -> str:
    code = errno.EIO if code is None else code
    if code == errno.EACCES:
        return ("Permission denied. Install the udev rule from docs/udev.md or grant "
                "read/write access to /dev/hidraw*.")
    if code == errno.ENOENT:
        return "The device disappeared. Reconnect it and refresh."
    if code == errno.EBUSY:
        return "The device is busy. Close other configurators using it."
    return os.strerror(code)


def enumerate_devices() -> List[HidDeviceInfo]:
    devices: List[HidDeviceInfo] = []
    base_dir = "/sys/class/hidraw"
    try:
        entries = sorted(os.listdir(base_dir))
    except OSError:
        return devices
    for entry in entries:
        if not entry.startswith("hidraw"):
            continue
        base = os.path.join(base_dir, entry)
        uevent = _read_text(os.path.join(base, "device", "uevent"))
        if not uevent:
            continue
        info = HidDeviceInfo(path=os.path.join("/dev", entry))
        for line in uevent.splitlines():
            if "=" not in line:
                continue
            key, value = line.split("=", 1)
            if key == "HID_ID":
                parts = value.split(":")
                if len(parts) == 3:
                    try:
                        info.bus = int(parts[0], 16)
                        info.vendor_id = int(parts[1], 16) & 0xFFFF
                        info.product_id = int(parts[2], 16) & 0xFFFF
                    except ValueError:
                        pass
            elif key == "HID_NAME":
                info.name = value
            elif key == "HID_UNIQ":
                info.serial = value
        if info.vendor_id == 0 and info.product_id == 0:
            continue
        info.raw_hid = is_raw_hid_descriptor(
            _read_binary(os.path.join(base, "device", "report_descriptor"))
        )
        for candidate in (
            os.path.join(base, "device", "..", "..", "manufacturer"),
            os.path.join(base, "device", "..", "..", "..", "manufacturer"),
            os.path.join(base, "device", "manufacturer"),
        ):
            text = _read_text(candidate)
            if text:
                info.manufacturer = text
                break
        devices.append(info)

    devices.sort(key=lambda item: (not item.raw_hid, item.name, item.path))
    return devices


class HidTransport(Transport):
    def __init__(self, info: HidDeviceInfo) -> None:
        self.info = info
        self.fd = -1
        self.use_report_id = True

    def descriptor(self) -> DeviceDescriptor:
        return DeviceDescriptor(
            name=self.info.name or "HID keyboard",
            manufacturer=self.info.manufacturer,
            serial=self.info.serial,
            path=self.info.path,
            vendor_id=self.info.vendor_id,
            product_id=self.info.product_id,
            demo=False,
        )

    def open(self) -> None:
        self.close()
        try:
            self.fd = os.open(self.info.path, os.O_RDWR | os.O_NONBLOCK | os.O_CLOEXEC)
        except OSError as exc:
            raise ViaError(f"Cannot open {self.info.path}: {describe_error(exc.errno)}") from exc

    def close(self) -> None:
        if self.fd >= 0:
            try:
                os.close(self.fd)
            except OSError:
                pass
            self.fd = -1

    def is_open(self) -> bool:
        return self.fd >= 0

    def send_report(self, report: bytes) -> None:
        if self.fd < 0:
            raise ViaError("Device is not open.")
        payload = (bytes(report) + b"\0" * REPORT_SIZE)[:REPORT_SIZE]
        last_error = None
        for _attempt in range(2):
            buffer = (b"\0" if self.use_report_id else b"") + payload
            written = 0
            failed = False
            while written < len(buffer):
                try:
                    count = os.write(self.fd, buffer[written:])
                except OSError as exc:
                    if exc.errno in (errno.EAGAIN, errno.EWOULDBLOCK):
                        if not select.select([], [self.fd], [], 0.5)[1]:
                            failed = True
                            break
                        continue
                    if exc.errno in (errno.EINVAL, errno.EOPNOTSUPP):
                        self.use_report_id = not self.use_report_id
                        failed = True
                        break
                    raise ViaError(f"USB write failed: {describe_error(exc.errno)}") from exc
                if count <= 0:
                    failed = True
                    break
                written += count
            if not failed:
                return
        raise ViaError("USB write failed after retrying both report layouts.")

    def read_report(self, timeout: float) -> bytes:
        if self.fd < 0:
            raise ViaError("Device is not open.")
        try:
            ready = select.select([self.fd], [], [], timeout)[0]
        except OSError as exc:
            raise ViaError(f"USB poll failed: {describe_error(exc.errno)}") from exc
        if not ready:
            return b""
        try:
            data = os.read(self.fd, 64)
        except OSError as exc:
            if exc.errno in (errno.EAGAIN, errno.EWOULDBLOCK):
                return b""
            raise ViaError(f"USB read failed: {describe_error(exc.errno)}") from exc
        if len(data) > REPORT_SIZE and data and data[0] == 0:
            data = data[1:]
        if len(data) > REPORT_SIZE:
            data = data[:REPORT_SIZE]
        return data


# ---------------------------------------------------------------------------
# VIA client
# ---------------------------------------------------------------------------

LogHandler = Callable[[str], None]


def hex_dump(data: bytes, max_bytes: int = 32) -> str:
    count = min(max_bytes, len(data))
    parts = [f"{byte:02X}" for byte in data[:count]]
    if len(data) > count:
        parts.append("…")
    return " ".join(parts)


class Client:
    def __init__(self, transport: Transport, log: Optional[LogHandler] = None) -> None:
        self.transport = transport
        self.state = DeviceState()
        self.connected = False
        self.log = log or (lambda _line: None)

    def descriptor(self) -> DeviceDescriptor:
        return self.transport.descriptor() if self.transport else DeviceDescriptor()

    def disconnect(self) -> None:
        if self.transport and self.transport.is_open():
            self.transport.close()
        self.connected = False

    def _set(self, message: str) -> None:
        self.log(message)

    def request(self, command: bytes, timeout: float = 0.9) -> bytes:
        if self.transport is None:
            raise ViaError("No transport available.")
        if not self.transport.is_open():
            raise ViaError("Device is not open.")
        out = (bytes(command) + b"\0" * REPORT_SIZE)[:REPORT_SIZE]

        for _attempt in range(2):
            self.log("→ " + hex_dump(out))
            try:
                self.transport.send_report(out)
            except ViaError as exc:
                self.log("✖ " + str(exc))
                raise
            try:
                data = self.transport.read_report(timeout)
            except ViaError as exc:
                self.log("✖ " + str(exc))
                raise
            if not data:
                self.log("… timeout, retrying")
                continue
            self.log("← " + hex_dump(data))
            command_id = out[0]
            if data[0] == UNHANDLED:
                raise ViaError(f"The keyboard does not support command 0x{command_id:02x}.")
            if data[0] != command_id:
                continue
            return (data + b"\0" * REPORT_SIZE)[:REPORT_SIZE]
        raise ViaError("The keyboard did not answer. Check that it is connected and unlocked.")

    @staticmethod
    def _u32(data: bytes, offset: int) -> int:
        if len(data) < offset + 4:
            return 0
        return struct.unpack_from(">I", data, offset)[0]

    def read_protocol_version(self) -> int:
        reply = self.request(bytes([GET_PROTOCOL_VERSION]))
        return (reply[1] << 8) | reply[2]

    def read_layer_count(self) -> int:
        reply = self.request(bytes([GET_LAYER_COUNT]))
        return reply[1]

    def read_layout_options(self) -> int:
        reply = self.request(bytes([GET_KEYBOARD_VALUE, VALUE_LAYOUT_OPTIONS]))
        return self._u32(reply, 2)

    def write_layout_options(self, options: int) -> None:
        options &= 0xFFFFFFFF
        self.request(bytes([
            SET_KEYBOARD_VALUE, VALUE_LAYOUT_OPTIONS,
            (options >> 24) & 0xFF, (options >> 16) & 0xFF,
            (options >> 8) & 0xFF, options & 0xFF,
        ]))

    def read_uptime(self) -> int:
        reply = self.request(bytes([GET_KEYBOARD_VALUE, VALUE_UPTIME]))
        return self._u32(reply, 2)

    def read_firmware_version(self) -> int:
        reply = self.request(bytes([GET_KEYBOARD_VALUE, VALUE_FIRMWARE_VERSION]))
        return self._u32(reply, 2)

    def read_keycodes_version(self) -> int:
        reply = self.request(bytes([GET_KEYBOARD_VALUE, VALUE_KEYCODES_VERSION]))
        return self._u32(reply, 2)

    def device_indication(self, value: int) -> None:
        self.request(bytes([SET_KEYBOARD_VALUE, VALUE_DEVICE_INDICATION, value & 0xFF]))

    def read_keycode(self, layer: int, row: int, col: int) -> int:
        reply = self.request(bytes([GET_KEYCODE, layer & 0xFF, row & 0xFF, col & 0xFF]))
        return (reply[4] << 8) | reply[5]

    def write_keycode(self, layer: int, row: int, col: int, keycode: int) -> None:
        self.request(bytes([
            SET_KEYCODE, layer & 0xFF, row & 0xFF, col & 0xFF,
            (keycode >> 8) & 0xFF, keycode & 0xFF,
        ]))

    def read_keymap(self, rows: int, cols: int, layers: int) -> List[List[int]]:
        length = rows * cols
        if length <= 0 or layers <= 0:
            raise ViaError("Invalid matrix dimensions.")
        out: List[List[int]] = []
        if self.state.protocol >= 8:
            byte_count = length * 2
            for layer in range(layers):
                keys: List[int] = []
                for offset in range(0, byte_count, MAX_CHUNK):
                    chunk = min(MAX_CHUNK, byte_count - offset)
                    absolute = layer * byte_count + offset
                    reply = self.request(bytes([
                        GET_BUFFER, (absolute >> 8) & 0xFF, absolute & 0xFF, chunk,
                    ]))
                    for index in range(0, chunk - 1, 2):
                        reply_index = 4 + index
                        if reply_index + 1 >= len(reply):
                            break
                        keys.append((reply[reply_index] << 8) | reply[reply_index + 1])
                while len(keys) < length:
                    keys.append(0)
                out.append(keys[:length])
        else:
            for layer in range(layers):
                keys = []
                for index in range(length):
                    keys.append(self.read_keycode(layer, index // cols, index % cols))
                out.append(keys)
        return out

    def write_keymap(self, keymap: List[List[int]], cols: int) -> None:
        flat = [value for layer in keymap for value in layer]
        if self.state.protocol >= 8:
            data = bytearray()
            for value in flat:
                data.extend(((value >> 8) & 0xFF, value & 0xFF))
            for offset in range(0, len(data), MAX_CHUNK):
                chunk = min(MAX_CHUNK, len(data) - offset)
                self.request(bytes([
                    SET_BUFFER, (offset >> 8) & 0xFF, offset & 0xFF, chunk,
                ]) + bytes(data[offset:offset + chunk]))
            return
        if cols <= 0:
            raise ViaError("Invalid matrix dimensions.")
        for layer, keys in enumerate(keymap):
            for index, value in enumerate(keys):
                self.write_keycode(layer, index // cols, index % cols, value)

    def reset_keymap(self) -> None:
        self.request(bytes([RESET_KEYMAP]))

    def read_encoder(self, layer: int, index: int, clockwise: bool) -> int:
        reply = self.request(bytes([GET_ENCODER, layer & 0xFF, index & 0xFF, 1 if clockwise else 0]))
        return (reply[4] << 8) | reply[5]

    def write_encoder(self, layer: int, index: int, clockwise: bool, keycode: int) -> None:
        self.request(bytes([
            SET_ENCODER, layer & 0xFF, index & 0xFF, 1 if clockwise else 0,
            (keycode >> 8) & 0xFF, keycode & 0xFF,
        ]))

    def read_macro_info(self) -> None:
        reply = self.request(bytes([MACRO_GET_COUNT]))
        self.state.macro_count = reply[1]
        reply = self.request(bytes([MACRO_GET_BUFFER_SIZE]))
        self.state.macro_buffer_size = (reply[1] << 8) | reply[2]
        self.state.macros_supported = (
            self.state.macro_count > 0 and self.state.macro_buffer_size > 0
        )

    def read_macro_buffer(self) -> bytes:
        if not self.state.macros_supported or self.state.macro_buffer_size <= 0:
            return b""
        out = bytearray()
        for offset in range(0, self.state.macro_buffer_size, MAX_CHUNK):
            chunk = min(MAX_CHUNK, self.state.macro_buffer_size - offset)
            reply = self.request(bytes([
                MACRO_GET_BUFFER, (offset >> 8) & 0xFF, offset & 0xFF, chunk,
            ]))
            out.extend(reply[4:4 + chunk])
        return bytes(out)

    def write_macro_buffer(self, buffer: bytes) -> None:
        if not self.state.macros_supported:
            raise ViaError("Macros are not supported by this keyboard.")
        if len(buffer) > self.state.macro_buffer_size:
            raise ViaError(f"The macro buffer is too small ({self.state.macro_buffer_size} bytes).")
        self.reset_macros()

        def set_chunk(offset: int, data: bytes) -> None:
            self.request(bytes([
                MACRO_SET_BUFFER, (offset >> 8) & 0xFF, offset & 0xFF, len(data),
            ]) + data)

        last_offset = self.state.macro_buffer_size - 1
        set_chunk(last_offset, b"\xff")
        for offset in range(0, len(buffer), MAX_CHUNK):
            set_chunk(offset, buffer[offset:offset + MAX_CHUNK])
        set_chunk(last_offset, b"\x00")

    def reset_macros(self) -> None:
        self.request(bytes([MACRO_RESET]))

    def get_custom_value(self, channel: int, value_id: int, expected: int = 1, timeout: float = 0.9) -> bytes:
        reply = self.request(bytes([CUSTOM_GET_VALUE, channel & 0xFF, value_id & 0xFF]), timeout)
        value = reply[3:3 + expected]
        if len(value) < expected:
            value += b"\0" * (expected - len(value))
        return value

    def set_custom_value(self, channel: int, value_id: int, value: bytes) -> None:
        self.request(bytes([CUSTOM_SET_VALUE, channel & 0xFF, value_id & 0xFF]) + bytes(value))

    def save_custom_values(self) -> None:
        self.request(bytes([CUSTOM_SAVE]))

    def read_matrix_state(self, offset: int, timeout: float = 0.9) -> bytes:
        reply = self.request(bytes([
            GET_KEYBOARD_VALUE, VALUE_SWITCH_MATRIX_STATE, offset & 0xFF,
        ]), timeout)
        return reply[3:]

    def eeprom_reset(self) -> None:
        self.request(bytes([EEPROM_RESET]), timeout=1.5)

    def jump_to_bootloader(self) -> None:
        self.request(bytes([BOOTLOADER_JUMP]))

    def connect(self) -> None:
        self.disconnect()
        if self.transport is None:
            raise ViaError("No transport available.")
        self.transport.open()
        self.state = DeviceState()
        try:
            self.state.protocol = self.read_protocol_version()
            if self.state.protocol < 9 or self.state.protocol > 0x0F:
                raise ViaError(
                    f"Unsupported VIA protocol version {self.state.protocol} "
                    "(expected 9 through 15)."
                )
            try:
                self.state.layer_count = self.read_layer_count()
            except ViaError:
                self.state.layer_count = 0
            if self.state.layer_count <= 0:
                self.state.layer_count = 4
            try:
                self.state.firmware_version = self.read_firmware_version()
            except ViaError:
                self.state.firmware_version = 0
            try:
                self.state.keycodes_version = self.read_keycodes_version()
            except ViaError:
                self.state.keycodes_version = 0
            try:
                self.read_macro_info()
            except ViaError:
                pass
        except Exception:
            self.disconnect()
            raise
        self.connected = True

    @staticmethod
    def protocol_name(protocol: int) -> str:
        return {
            9: "9 (VIA 2)", 13: "13 (VIA 3)",
        }.get(protocol, str(protocol))
