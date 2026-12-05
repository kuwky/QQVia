# QQVia TUI - VIA macro expressions and buffer format
# Copyright (C) 2026 QQVia contributors
# SPDX-License-Identifier: MIT
"""VIA macro language, ported from src/core/macros.cpp."""

from __future__ import annotations

import re
from dataclasses import dataclass, field
from typing import List, Optional

from .keycodes import KeycodeDatabase

TAP = 1
DOWN = 2
UP = 3
DELAY = 4
PREFIX = 1
DELAY_TERMINATOR = 124  # '|'
MACRO_TERMINATOR = 0

TAP_ACTION = "tap"
DOWN_ACTION = "down"
UP_ACTION = "up"
DELAY_ACTION = "delay"
TEXT_ACTION = "text"


@dataclass
class MacroAction:
    type: str = TAP_ACTION
    keycode: str = ""
    delay: int = 0
    text: str = ""


MacroSequence = List[MacroAction]
MacroList = List[MacroSequence]

_DIGITS = re.compile(r"^\d+$")


def validate_expression(expression: str) -> Optional[str]:
    """Return an error message, or None when the expression is valid."""
    index = 0
    size = len(expression)
    while index < size:
        char = expression[index]
        if char == "\\" and index + 1 < size and expression[index + 1] == "{":
            index += 2
            continue
        if char != "{":
            index += 1
            continue
        end = index + 1
        while end < size and expression[end] != "}":
            end += 1
        if end >= size:
            return "Unclosed keycode block: missing '}'."
        content = expression[index + 1:end].strip()
        if not content:
            return "Empty {} block. Use \\{} to type a literal brace."
        if _DIGITS.match(content):
            try:
                milliseconds = int(content, 10)
            except ValueError:
                return "Delays must be between 0 and 9999 ms."
            if milliseconds > 9999:
                return "Delays must be between 0 and 9999 ms."
        else:
            body = content
            if body.startswith(("+", "-")):
                body = body[1:]
            for keycode in body.split(","):
                key = keycode.strip()
                if not key:
                    continue
                if _db().parse_expression(key, 13) is None:
                    return f"Unknown keycode: {key}"
        index = end + 1
    return None


def parse_expression(expression: str) -> "tuple[Optional[MacroSequence], str]":
    error = validate_expression(expression)
    if error:
        return None, error
    out: MacroSequence = []
    index = 0
    text = ""

    def flush_text() -> None:
        nonlocal text
        if text:
            out.append(MacroAction(TEXT_ACTION, "", 0, text))
            text = ""

    size = len(expression)
    while index < size:
        char = expression[index]
        if char == "\\" and index + 1 < size and expression[index + 1] == "{":
            text += "{"
            index += 2
            continue
        if char != "{":
            text += char
            index += 1
            continue

        flush_text()
        end = index + 1
        while end < size and expression[end] != "}":
            end += 1
        content = expression[index + 1:end].strip()
        index = end + 1

        if _DIGITS.match(content):
            out.append(MacroAction(DELAY_ACTION, "", int(content, 10), ""))
            continue

        body = content
        action = ""
        if body.startswith(("+", "-")):
            action = body[0]
            body = body[1:]
        keycodes = [k.strip().upper() for k in body.split(",") if k.strip()]

        if action:
            if keycodes:
                out.append(MacroAction(DOWN_ACTION if action == "+" else UP_ACTION, keycodes[0], 0, ""))
        elif len(keycodes) == 1:
            out.append(MacroAction(TAP_ACTION, keycodes[0], 0, ""))
        else:
            # A chord is down events in order, followed by ups in reverse.
            for keycode in keycodes:
                out.append(MacroAction(DOWN_ACTION, keycode, 0, ""))
            for keycode in reversed(keycodes):
                out.append(MacroAction(UP_ACTION, keycode, 0, ""))
    flush_text()
    return out, ""


def to_expression(sequence: MacroSequence) -> str:
    parts: List[str] = []
    for action in sequence:
        if action.type == TAP_ACTION:
            parts.append("{" + action.keycode + "}")
        elif action.type == DOWN_ACTION:
            parts.append("{+" + action.keycode + "}")
        elif action.type == UP_ACTION:
            parts.append("{-" + action.keycode + "}")
        elif action.type == DELAY_ACTION:
            parts.append("{" + str(action.delay) + "}")
        else:
            parts.append(action.text.replace("{", "\\{"))
    return "".join(parts)


def _db() -> KeycodeDatabase:
    # Imported lazily to avoid a circular import at module load.
    try:
        from . import runtime
        return runtime.database()
    except Exception:
        from .keycodes import database
        return database()


def to_bytes(sequence: MacroSequence, protocol: int, db: KeycodeDatabase) -> bytes:
    out = bytearray()
    modern = protocol >= 11
    for action in sequence:
        if action.type in (TAP_ACTION, DOWN_ACTION, UP_ACTION):
            value = db.value_for(action.keycode, protocol)
            if modern:
                out.append(PREFIX)
            out.append(TAP if action.type == TAP_ACTION else DOWN if action.type == DOWN_ACTION else UP)
            out.append(value & 0xFF)
        elif action.type == DELAY_ACTION:
            if not modern:
                continue
            out.append(PREFIX)
            out.append(DELAY)
            digits = str(max(0, min(9999, action.delay)))
            out.extend(ord(char) for char in digits)
            out.append(DELAY_TERMINATOR)
        elif action.type == TEXT_ACTION:
            for char in action.text:
                code = ord(char)
                if code < 0x100:
                    out.append(code)
    out.append(MACRO_TERMINATOR)
    return bytes(out)


def parse_buffer(buffer: bytes, protocol: int, macro_count: int, db: KeycodeDatabase) -> MacroList:
    macros: MacroList = []
    current: MacroSequence = []
    modern = protocol >= 11
    index = 0
    size = len(buffer)
    while index < size and len(macros) < macro_count:
        byte = buffer[index]
        if byte == MACRO_TERMINATOR:
            macros.append(current)
            current = []
            index += 1
            continue
        if modern and byte == PREFIX:
            if index + 1 >= size:
                break
            action = buffer[index + 1]
            if action in (TAP, DOWN, UP):
                if index + 2 >= size:
                    break
                value = buffer[index + 2]
                code = db.code_for(value, protocol) or str(value)
                current.append(MacroAction(
                    TAP_ACTION if action == TAP else DOWN_ACTION if action == DOWN else UP_ACTION,
                    code, 0, "",
                ))
                index += 3
                continue
            if action == DELAY:
                index += 2
                digits = ""
                while index < size:
                    value = buffer[index]
                    index += 1
                    if value == DELAY_TERMINATOR:
                        break
                    if 0x30 <= value <= 0x39:
                        digits += chr(value)
                if digits:
                    current.append(MacroAction(DELAY_ACTION, "", int(digits, 10), ""))
                continue
        if not modern and byte in (TAP, DOWN, UP):
            if index + 1 >= size:
                break
            value = buffer[index + 1]
            code = db.code_for(value, protocol) or str(value)
            current.append(MacroAction(
                TAP_ACTION if byte == TAP else DOWN_ACTION if byte == DOWN else UP_ACTION,
                code, 0, "",
            ))
            index += 2
            continue

        char = chr(byte)
        if current and current[-1].type == TEXT_ACTION:
            current[-1].text += char
        else:
            current.append(MacroAction(TEXT_ACTION, "", 0, char))
        index += 1

    while len(macros) < macro_count:
        macros.append([])
    return macros


def to_buffer(macros: MacroList, protocol: int, db: KeycodeDatabase) -> bytes:
    return b"".join(to_bytes(sequence, protocol, db) for sequence in macros)


def preview(sequence: MacroSequence, max_length: int = 80) -> str:
    text = ""
    for action in sequence:
        if action.type == TAP_ACTION:
            text += f"[{action.keycode}]"
        elif action.type == DOWN_ACTION:
            text += f"↓{action.keycode} "
        elif action.type == UP_ACTION:
            text += f"↑{action.keycode} "
        elif action.type == DELAY_ACTION:
            text += f"({action.delay} ms) "
        else:
            text += action.text
        if len(text) > max_length:
            return text[: max_length - 1] + "…"
    return text
