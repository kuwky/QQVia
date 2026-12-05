# QQVia TUI - terminal drawing primitives
# Copyright (C) 2026 QQVia contributors
# SPDX-License-Identifier: MIT
"""Small curses helpers: safe text drawing, a theme and mouse hotspots."""

from __future__ import annotations

import curses
import unicodedata
from dataclasses import dataclass
from typing import Callable, Dict, List, Optional, Tuple


def char_width(char: str) -> int:
    if not char:
        return 0
    if unicodedata.combining(char):
        return 0
    return 2 if unicodedata.east_asian_width(char) in ("W", "F") else 1


def text_width(text: str) -> int:
    return sum(char_width(char) for char in text)


def truncate(text: str, width: int, ellipsis: str = "…") -> str:
    if width <= 0:
        return ""
    if text_width(text) <= width:
        return text
    if width == 1:
        return ellipsis[:1]
    out = ""
    used = 0
    limit = width - text_width(ellipsis)
    for char in text:
        w = char_width(char)
        if used + w > limit:
            break
        out += char
        used += w
    return out + ellipsis


def pad_text(text: str, width: int, align: str = "left", ellipsis: str = "…") -> str:
    if width <= 0:
        return ""
    fitted = truncate(text, width, ellipsis)
    remaining = width - text_width(fitted)
    if remaining <= 0:
        return fitted
    if align == "right":
        return " " * remaining + fitted
    if align == "center":
        left = remaining // 2
        return " " * left + fitted + " " * (remaining - left)
    return fitted + " " * remaining


def compact(text: str, separator: str = " / ") -> str:
    """Collapse a multi-line keycode legend into a single display line."""
    parts = [part.strip() for part in str(text).splitlines() if part.strip()]
    return separator.join(parts)


def wrap_text(text: str, width: int) -> List[str]:
    if width <= 0:
        return []
    lines: List[str] = []
    for paragraph in text.split("\n"):
        if not paragraph:
            lines.append("")
            continue
        current = ""
        for word in paragraph.split(" "):
            candidate = word if not current else current + " " + word
            if text_width(candidate) <= width:
                current = candidate
                continue
            if current:
                lines.append(current)
            while text_width(word) > width:
                chunk = truncate(word, width, "")
                lines.append(chunk)
                word = word[len(chunk):]
            current = word
        if current or not lines:
            lines.append(current)
    return lines


@dataclass
class Hotspot:
    x: int
    y: int
    w: int
    h: int
    id: str
    on_click: Optional[Callable[[], None]] = None
    on_double: Optional[Callable[[], None]] = None
    on_wheel: Optional[Callable[[int], None]] = None
    tooltip: str = ""

    def contains(self, mx: int, my: int) -> bool:
        return self.x <= mx < self.x + self.w and self.y <= my < self.y + self.h


class Theme:
    """Semantic color/attribute styles with a 256-colour and 8-colour path."""

    def __init__(self, stdscr: "curses.window") -> None:
        self._styles: Dict[str, int] = {}
        self.color = False
        self.extended = False
        self._next_pair = 1
        try:
            self.color = bool(curses.has_colors())
        except Exception:
            self.color = False
        if self.color:
            try:
                curses.start_color()
                try:
                    curses.use_default_colors()
                    self.extended = True
                except curses.error:
                    self.extended = False
                if curses.COLORS >= 256:
                    self.extended = True
            except curses.error:
                self.color = False
        self._build()

    def _pair(self, fg: int, bg: int, attr: int = 0) -> int:
        if not self.color:
            return attr
        pair = self._next_pair
        if pair >= curses.COLOR_PAIRS:
            return attr
        try:
            curses.init_pair(pair, fg, bg)
        except curses.error:
            return attr
        self._next_pair += 1
        return curses.color_pair(pair) | attr

    def _build(self) -> None:
        if not self.color:
            self._styles = {
                "text": 0,
                "dim": curses.A_DIM if hasattr(curses, "A_DIM") else 0,
                "border": curses.A_DIM if hasattr(curses, "A_DIM") else 0,
                "title": curses.A_BOLD,
                "accent": curses.A_BOLD,
                "good": curses.A_BOLD,
                "warn": curses.A_BOLD,
                "bad": curses.A_BOLD,
                "selected": curses.A_REVERSE | curses.A_BOLD,
                "selected_dim": curses.A_REVERSE,
                "key_alpha": 0,
                "key_mod": curses.A_BOLD,
                "key_accent": curses.A_BOLD,
                "key_selected": curses.A_REVERSE | curses.A_BOLD,
                "pressed": curses.A_REVERSE | curses.A_BOLD,
                "field": curses.A_REVERSE,
                "focused": curses.A_REVERSE | curses.A_BOLD,
                "tab_active": curses.A_REVERSE | curses.A_BOLD,
                "tab_inactive": curses.A_DIM if hasattr(curses, "A_DIM") else 0,
                "group": curses.A_BOLD,
                "bar_fill": curses.A_REVERSE,
                "bar_empty": 0,
                "shadow": curses.A_DIM if hasattr(curses, "A_DIM") else 0,
                "header": curses.A_REVERSE,
            }
            return

        white = 252 if self.extended else curses.COLOR_WHITE
        grey = 245 if self.extended else curses.COLOR_WHITE
        dark = 240 if self.extended else curses.COLOR_BLUE
        cyan = 51 if self.extended else curses.COLOR_CYAN
        magenta = 213 if self.extended else curses.COLOR_MAGENTA
        green = 114 if self.extended else curses.COLOR_GREEN
        yellow = 221 if self.extended else curses.COLOR_YELLOW
        red = 203 if self.extended else curses.COLOR_RED
        blue = 75 if self.extended else curses.COLOR_BLUE
        black = 16 if self.extended else curses.COLOR_BLACK
        bg = -1 if self.extended else curses.COLOR_BLACK
        key_bg = 235 if self.extended else bg

        self._styles = {
            "text": self._pair(white, bg),
            "dim": self._pair(grey, bg),
            "border": self._pair(dark, bg),
            "title": self._pair(cyan, bg, curses.A_BOLD),
            "accent": self._pair(cyan, bg, curses.A_BOLD),
            "good": self._pair(green, bg),
            "warn": self._pair(yellow, bg),
            "bad": self._pair(red, bg),
            "selected": self._pair(black, cyan, curses.A_BOLD),
            "selected_dim": self._pair(white, 238 if self.extended else curses.COLOR_BLUE),
            "key_alpha": self._pair(white, key_bg),
            "key_mod": self._pair(blue, key_bg),
            "key_accent": self._pair(magenta, key_bg),
            "key_selected": self._pair(black, cyan, curses.A_BOLD),
            "pressed": self._pair(black, green, curses.A_BOLD),
            "field": self._pair(white, 236 if self.extended else curses.COLOR_BLUE),
            "focused": self._pair(white, 24 if self.extended else curses.COLOR_BLUE, curses.A_BOLD),
            "tab_active": self._pair(black, cyan, curses.A_BOLD),
            "tab_inactive": self._pair(grey, bg),
            "group": self._pair(magenta, bg, curses.A_BOLD),
            "bar_fill": self._pair(black, cyan, curses.A_BOLD),
            "bar_empty": self._pair(dark, bg),
            "shadow": self._pair(238 if self.extended else dark, bg),
            "header": self._pair(white, 236 if self.extended else curses.COLOR_BLUE),
            "orange": self._pair(215 if self.extended else curses.COLOR_YELLOW, bg),
        }

    def __getitem__(self, name: str) -> int:
        return self._styles.get(name, 0)


class Screen:
    def __init__(self, stdscr: "curses.window", theme: Theme) -> None:
        self.std = stdscr
        self.theme = theme
        self.h, self.w = stdscr.getmaxyx()

    def attr(self, style: str | int | None) -> int:
        if style is None:
            return 0
        if isinstance(style, int):
            return style
        return self.theme[style]

    def put(self, y: int, x: int, text: str, style: str | int | None = None) -> None:
        if not text or y < 0 or y >= self.h or x >= self.w:
            return
        # A stray newline would make curses move the cursor and corrupt the
        # whole frame.  Callers draw single lines, so flatten it defensively.
        if "\n" in text or "\r" in text:
            text = text.replace("\r", " ").replace("\n", " ")
        if x < 0:
            # Clip the left side while respecting wide characters.
            cut = -x
            while cut > 0 and text:
                cut -= char_width(text[0])
                text = text[1:]
            x = 0
        available = self.w - x
        if available <= 0:
            return
        text = truncate(text, available, "")
        if not text:
            return
        try:
            self.std.addstr(y, x, text, self.attr(style))
        except curses.error:
            pass

    def fill(self, y: int, x: int, h: int, w: int, char: str = " ", style: str | int | None = None) -> None:
        if w <= 0 or h <= 0:
            return
        line = char * w
        for row in range(max(0, y), min(self.h, y + h)):
            self.put(row, x, line, style)

    def hline(self, y: int, x: int, w: int, char: str = "─", style: str | int | None = "border") -> None:
        if w > 0:
            self.put(y, x, char * w, style)

    def vline(self, y: int, x: int, h: int, char: str = "│", style: str | int | None = "border") -> None:
        for row in range(y, y + h):
            self.put(row, x, char, style)

    def box(
        self,
        y: int,
        x: int,
        h: int,
        w: int,
        style: str | int | None = "border",
        title: str = "",
        title_style: str | int = "title",
        fill: bool = True,
    ) -> None:
        if h < 2 or w < 2:
            return
        if fill:
            self.fill(y + 1, x + 1, h - 2, w - 2, " ", "text")
        self.put(y, x, "┌" + "─" * (w - 2) + "┐", style)
        self.put(y + h - 1, x, "└" + "─" * (w - 2) + "┘", style)
        for row in range(y + 1, y + h - 1):
            self.put(row, x, "│", style)
            self.put(row, x + w - 1, "│", style)
        if title and w > 8:
            label = " " + truncate(title, w - 6) + " "
            self.put(y, x + 2, label, title_style)

    def button(
        self,
        y: int,
        x: int,
        w: int,
        label: str,
        style: str | int = "field",
        focused: bool = False,
    ) -> None:
        if w < 2:
            return
        chosen = "focused" if focused else style
        self.put(y, x, pad_text(" " + label + " ", w, "center"), chosen)

    def scrollbar(
        self,
        y: int,
        x: int,
        h: int,
        offset: int,
        total: int,
        visible: int,
        style: str = "accent",
    ) -> None:
        if h <= 0 or total <= visible:
            return
        thumb = max(1, int(h * visible / max(1, total)))
        max_offset = max(1, total - visible)
        start = int((h - thumb) * offset / max_offset)
        for row in range(h):
            active = start <= row < start + thumb
            self.put(y + row, x, "█" if active else "│", style if active else "border")

    def center_rect(self, width: int, height: int, margin: int = 2) -> Tuple[int, int, int, int]:
        w = max(20, min(width, self.w - margin * 2))
        h = max(5, min(height, self.h - margin * 2))
        return (self.w - w) // 2, (self.h - h) // 2, h, w

    def shadow(self, y: int, x: int, h: int, w: int) -> None:
        self.fill(y + 1, x + 2, h, 1, " ", "shadow")
        self.fill(y + h, x + 2, 1, max(0, w - 1), " ", "shadow")
