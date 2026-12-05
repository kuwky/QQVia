# QQVia TUI - single line text editor
# Copyright (C) 2026 QQVia contributors
# SPDX-License-Identifier: MIT
"""A tiny horizontal-scrolling line editor used by prompts and macros."""

from __future__ import annotations

import curses
from dataclasses import dataclass, field

from .ui import Screen, char_width, text_width, truncate


@dataclass
class TextField:
    text: str = ""
    cursor: int = 0
    scroll: int = 0
    placeholder: str = ""

    def set_text(self, text: str) -> None:
        self.text = text
        self.cursor = len(text)
        self.scroll = 0

    def insert(self, value: str) -> None:
        value = value.replace("\n", " ").replace("\r", " ")
        self.text = self.text[:self.cursor] + value + self.text[self.cursor:]
        self.cursor += len(value)

    def backspace(self) -> None:
        if self.cursor > 0:
            self.text = self.text[:self.cursor - 1] + self.text[self.cursor:]
            self.cursor -= 1

    def delete(self) -> None:
        if self.cursor < len(self.text):
            self.text = self.text[:self.cursor] + self.text[self.cursor + 1:]

    def left(self) -> None:
        self.cursor = max(0, self.cursor - 1)

    def right(self) -> None:
        self.cursor = min(len(self.text), self.cursor + 1)

    def home(self) -> None:
        self.cursor = 0

    def end(self) -> None:
        self.cursor = len(self.text)

    def clear(self) -> None:
        self.text = ""
        self.cursor = 0

    def kill_line(self) -> None:
        self.clear()

    def _window(self, width: int) -> str:
        if width <= 0:
            return ""
        # Keep the cursor visible with a one-cell right margin.
        before = text_width(self.text[:self.cursor])
        if before < self.scroll:
            self.scroll = before
        if before - self.scroll >= width:
            self.scroll = before - width + 1
        if self.scroll < 0:
            self.scroll = 0
        out = ""
        used = 0
        skipped = 0
        for char in self.text:
            w = char_width(char)
            if skipped + w <= self.scroll:
                skipped += w
                continue
            if used + w > width:
                break
            out += char
            used += w
        return out

    def render(
        self,
        screen: Screen,
        y: int,
        x: int,
        width: int,
        focused: bool = True,
        style: str = "field",
    ) -> None:
        if width <= 0:
            return
        screen.fill(y, x, 1, width, " ", style)
        visible = self._window(width)
        if self.text:
            screen.put(y, x, truncate(visible, width, ""), style)
        elif self.placeholder:
            screen.put(y, x, truncate(self.placeholder, width, ""), "dim")
        if focused:
            cursor_pos = text_width(self.text[:self.cursor]) - self.scroll
            if cursor_pos < 0:
                cursor_pos = 0
            if cursor_pos < width:
                char = self.text[self.cursor] if self.cursor < len(self.text) else " "
                screen.put(y, x + cursor_pos, char, "focused")
