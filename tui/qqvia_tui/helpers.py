# QQVia TUI - shared UI helpers
# Copyright (C) 2026 QQVia contributors
# SPDX-License-Identifier: MIT
"""Layout option packing, showIf expressions and small formatters.

Ported from src/ui/uicommon.cpp.
"""

from __future__ import annotations

import re
from typing import Dict, Iterable, List, Optional

from .definitions import Definition


def bit_size_for_choices(count: int) -> int:
    bits = 1
    while (1 << bits) < max(1, count):
        bits += 1
    return bits


def layout_choice_count(definition: Definition, group: int) -> int:
    if group < 0 or group >= len(definition.layout_labels):
        return 0
    return max(0, len(definition.layout_labels[group]) - 1)


def layout_group_count(definition: Definition) -> int:
    return len(definition.layout_labels)


def pack_layout_options(definition: Definition, options: Dict[int, int]) -> int:
    packed = 0
    for group in range(layout_group_count(definition)):
        choices = layout_choice_count(definition, group)
        if choices <= 0:
            continue
        bits = bit_size_for_choices(choices)
        choice = max(0, min(choices - 1, int(options.get(group, 0))))
        packed = ((packed << bits) | choice) & 0xFFFFFFFF
    return packed


def unpack_layout_options(definition: Definition, packed: int) -> Dict[int, int]:
    options: Dict[int, int] = {}
    for group in range(layout_group_count(definition) - 1, -1, -1):
        choices = layout_choice_count(definition, group)
        if choices <= 0:
            continue
        bits = bit_size_for_choices(choices)
        mask = (1 << bits) - 1
        options[group] = int(packed & mask)
        packed >>= bits
    return options


class _ExpressionParser:
    def __init__(self, text: str, values: Dict[str, int]) -> None:
        self.text = text
        self.values = values
        self.pos = 0
        self.failed = False

    def evaluate(self) -> "tuple[bool, bool]":
        self.pos = 0
        self.failed = False
        value = self._parse_or()
        self._skip_space()
        good = not self.failed and self.pos >= len(self.text)
        return good and value != 0, good

    def _skip_space(self) -> None:
        while self.pos < len(self.text) and self.text[self.pos].isspace():
            self.pos += 1

    def _consume(self, token: str) -> bool:
        self._skip_space()
        if self.text.startswith(token, self.pos):
            self.pos += len(token)
            return True
        return False

    def _parse_or(self) -> int:
        value = self._parse_and()
        while True:
            self._skip_space()
            if self.text.startswith("||", self.pos):
                self.pos += 2
                right = self._parse_and()
                value = 1 if (value != 0 or right != 0) else 0
            else:
                break
        return value

    def _parse_and(self) -> int:
        value = self._parse_compare()
        while True:
            self._skip_space()
            if self.text.startswith("&&", self.pos):
                self.pos += 2
                right = self._parse_compare()
                value = 1 if (value != 0 and right != 0) else 0
            else:
                break
        return value

    def _parse_compare(self) -> int:
        left = self._parse_unary()
        self._skip_space()
        for operator in ("==", "!=", ">=", "<=", ">", "<"):
            if self.text.startswith(operator, self.pos):
                self.pos += len(operator)
                right = self._parse_unary()
                if operator == "==":
                    return 1 if left == right else 0
                if operator == "!=":
                    return 1 if left != right else 0
                if operator == ">=":
                    return 1 if left >= right else 0
                if operator == "<=":
                    return 1 if left <= right else 0
                if operator == ">":
                    return 1 if left > right else 0
                return 1 if left < right else 0
        return left

    def _parse_unary(self) -> int:
        self._skip_space()
        if self._consume("!"):
            return 1 if self._parse_unary() == 0 else 0
        if self._consume("-"):
            return -self._parse_unary()
        return self._parse_primary()

    def _parse_primary(self) -> int:
        self._skip_space()
        if self.pos >= len(self.text):
            self.failed = True
            return 0
        if self._consume("("):
            value = self._parse_or()
            if not self._consume(")"):
                self.failed = True
            return value
        if self.text[self.pos] == "{":
            self.pos += 1
            start = self.pos
            while self.pos < len(self.text) and self.text[self.pos] != "}":
                self.pos += 1
            if self.pos >= len(self.text):
                self.failed = True
                return 0
            identifier = self.text[start:self.pos].strip()
            self.pos += 1
            return self.values.get(identifier, 0)
        if self.text[self.pos].isdigit():
            number = self._read_number()
            try:
                return int(number, 0)
            except (TypeError, ValueError):
                try:
                    return int(number, 10)
                except (TypeError, ValueError):
                    self.failed = True
                    return 0
        start = self.pos
        while self.pos < len(self.text) and (
            self.text[self.pos].isalnum() or self.text[self.pos] == "_"
        ):
            self.pos += 1
        if start == self.pos:
            self.failed = True
            return 0
        return self.values.get(self.text[start:self.pos], 0)

    def _read_number(self) -> str:
        start = self.pos
        if self.text[self.pos:self.pos + 2].lower() == "0x":
            self.pos += 2
            while self.pos < len(self.text) and self.text[self.pos] in "0123456789abcdefABCDEF":
                self.pos += 1
        else:
            while self.pos < len(self.text) and self.text[self.pos].isdigit():
                self.pos += 1
        return self.text[start:self.pos]


def evaluate_show_if(expression: str, values: Dict[str, int]) -> "tuple[bool, bool]":
    if not expression.strip():
        return True, True
    return _ExpressionParser(expression, values).evaluate()


def format_firmware_version(version: int) -> str:
    major = (version >> 16) & 0xFF
    minor = (version >> 8) & 0xFF
    patch = version & 0xFF
    return f"{major}.{minor}.{patch} (0x{version & 0xFFFFFFFF:08X})"


def format_uptime(seconds: int) -> str:
    days, remainder = divmod(int(seconds), 86400)
    hours, remainder = divmod(remainder, 3600)
    minutes, secs = divmod(remainder, 60)
    if days > 0:
        return f"{days}d {hours}h {minutes}m"
    return f"{hours:02d}:{minutes:02d}:{secs:02d}"


def numeric_value(value: bytes) -> int:
    out = 0
    for byte in value[:4]:
        out = (out << 8) | byte
    return out


def byte_string(value: int, width: int) -> bytes:
    width = max(1, min(4, width))
    return (int(value) & ((1 << (width * 8)) - 1)).to_bytes(width, "big")


def decode_label_text(value: bytes) -> str:
    value = value.split(b"\0", 1)[0]
    try:
        return value.decode("utf-8", "replace")
    except Exception:
        return value.decode("latin-1", "replace")
