# QQVia TUI - VIA keyboard definitions and KLE parsing
# Copyright (C) 2026 QQVia contributors
# SPDX-License-Identifier: MIT
"""Keyboard definition loading and KLE layout geometry.

Ported from src/core/definition.cpp.  The layout parser keeps the same cursor
semantics as VIA: rotation clusters, nested arrays, compound ISO keys and
per-option keys all behave like the Qt application.
"""

from __future__ import annotations

import json
import math
import re
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any, Dict, Iterable, List, Optional, Tuple

ALPHA = "alpha"
MOD = "mod"
ACCENT = "accent"

# Legend alignment used by KLE / kle-serial.
_ALIGNMENT = (
    (0, 6, 2, 8, 9, 11, 3, 5, 1, 4, 7, 10),
    (1, 7, -1, -1, 9, 11, 4, -1, -1, -1, -1, 10),
    (3, -1, 5, -1, 9, 11, -1, -1, 4, -1, -1, 10),
    (4, -1, -1, -1, 9, 11, -1, -1, -1, -1, -1, 10),
    (0, 6, 2, 8, 10, -1, 3, 5, 1, 4, 7, -1),
    (1, 7, -1, -1, 10, -1, 4, -1, -1, -1, -1, -1),
    (3, -1, 5, -1, 10, -1, -1, -1, 4, -1, -1, -1),
    (4, -1, -1, -1, 10, -1, -1, -1, -1, -1, -1, -1),
)


def _normalize_labels(text: str, alignment: int) -> List[str]:
    alignment = max(0, min(7, alignment))
    incoming = text.split("\n")
    out = [""] * 12
    for index, value in enumerate(incoming[:12]):
        destination = _ALIGNMENT[alignment][index]
        if destination >= 0:
            out[destination] = value.strip()
    return out


def _parse_pair(text: str) -> Optional[Tuple[int, int]]:
    if not text.strip():
        return None
    normalized = text.replace("\uff0c", ",")
    parts = normalized.split(",")
    if len(parts) != 2:
        return None
    try:
        return int(parts[0].strip(), 10), int(parts[1].strip(), 10)
    except (TypeError, ValueError):
        return None


def _rotate_point(px: float, py: float, rx: float, ry: float, angle: float) -> Tuple[float, float]:
    if not angle:
        return px, py
    radians = math.radians(angle)
    cos_a = math.cos(radians)
    sin_a = math.sin(radians)
    dx = px - rx
    dy = py - ry
    # QTransform::rotate() in Qt's y-down coordinate system.
    return rx + cos_a * dx - sin_a * dy, ry + sin_a * dx + cos_a * dy


@dataclass
class LayoutKey:
    x: float = 0.0
    y: float = 0.0
    w: float = 1.0
    h: float = 1.0
    x2: float = 0.0
    y2: float = 0.0
    w2: float = 0.0
    h2: float = 0.0
    r: float = 0.0
    rx: float = 0.0
    ry: float = 0.0
    decal: bool = False
    row: int = -1
    col: int = -1
    group: int = -1
    option: int = 0
    encoder: int = -1
    led: int = -1
    color: str = ALPHA

    def is_matrix_key(self) -> bool:
        return self.row >= 0 and self.col >= 0

    def is_encoder(self) -> bool:
        return self.encoder >= 0

    def rects(self) -> List[Tuple[float, float, float, float]]:
        """Return the (possibly compound) rectangles in layout units."""
        result = [(self.x, self.y, self.w, self.h)]
        if self.w2 > 0.001 or self.h2 > 0.001:
            result.append((
                self.x + self.x2,
                self.y + self.y2,
                self.w2 if self.w2 > 0.001 else self.w,
                self.h2 if self.h2 > 0.001 else self.h,
            ))
        return result

    def bounds(self) -> Tuple[float, float, float, float]:
        min_x = min_y = float("inf")
        max_x = max_y = float("-inf")
        for x, y, w, h in self.rects():
            for px, py in ((x, y), (x + w, y), (x, y + h), (x + w, y + h)):
                rx, ry = _rotate_point(px, py, self.rx, self.ry, self.r)
                min_x = min(min_x, rx)
                min_y = min(min_y, ry)
                max_x = max(max_x, rx)
                max_y = max(max_y, ry)
        return min_x, min_y, max_x, max_y

    def center(self) -> Tuple[float, float]:
        min_x, min_y, max_x, max_y = self.bounds()
        return (min_x + max_x) * 0.5, (min_y + max_y) * 0.5


@dataclass
class Layout:
    keys: List[LayoutKey] = field(default_factory=list)
    option_keys: Dict[int, Dict[int, List[LayoutKey]]] = field(default_factory=dict)
    min_x: float = 0.0
    min_y: float = 0.0
    width: float = 0.0
    height: float = 0.0

    def visible_keys(self, selected: Optional[Dict[int, int]] = None) -> List[LayoutKey]:
        selected = selected or {}
        out = list(self.keys)
        for group, options in self.option_keys.items():
            choice = int(selected.get(group, 0))
            if choice not in options:
                choice = 0
            if choice in options:
                out.extend(options[choice])
        return out

    def max_group(self) -> int:
        return max(self.option_keys.keys(), default=-1)


@dataclass
class Definition:
    path: str = ""
    name: str = ""
    error: str = ""
    vendor_id: int = 0
    product_id: int = 0
    rows: int = 0
    cols: int = 0
    valid: bool = False
    keymap_kle: List[Any] = field(default_factory=list)
    raw_menus: List[Dict[str, Any]] = field(default_factory=list)
    custom_keycodes: List[Dict[str, Any]] = field(default_factory=list)
    keycode_modules: List[str] = field(default_factory=list)
    layout_label_text: List[str] = field(default_factory=list)
    layout_labels: List[List[str]] = field(default_factory=list)
    layout: Layout = field(default_factory=Layout)

    def custom_keycode_name(self, index: int) -> str:
        if 0 <= index < len(self.custom_keycodes):
            item = self.custom_keycodes[index]
            if isinstance(item, dict):
                short_name = str(item.get("shortName", ""))
                if short_name:
                    return short_name
                name = str(item.get("name", ""))
                if name:
                    return name
        return f"CUSTOM({index})"

    def custom_keycode_names(self) -> List[str]:
        return [self.custom_keycode_name(i) for i in range(len(self.custom_keycodes))]

    def encoder_count(self) -> int:
        maximum = -1

        def consider(key: LayoutKey) -> None:
            nonlocal maximum
            if key.encoder >= 0:
                maximum = max(maximum, key.encoder)

        for key in self.layout.keys:
            consider(key)
        for options in self.layout.option_keys.values():
            for keys in options.values():
                for key in keys:
                    consider(key)
        return maximum + 1


def parse_id_number(value: Any) -> Tuple[int, bool]:
    """Parse VIA vendor/product ids, accepting strings and JSON numbers."""
    if isinstance(value, bool) or value is None:
        return 0, False
    if isinstance(value, (int, float)):
        return int(value) & 0xFFFF, True
    text = str(value).strip()
    if not text:
        return 0, False
    try:
        if text.lower().startswith("0x"):
            number = int(text[2:], 16)
        elif re.search(r"[a-fA-F]", text):
            number = int(text, 16)
        else:
            number = int(text, 10)
    except (TypeError, ValueError):
        return 0, False
    return number & 0xFFFF, True


def _pivot_point(key: LayoutKey) -> Tuple[float, float]:
    second_rect = (key.x > key.x + key.x2) if key.y2 == 0 else (key.y2 < 0)
    if second_rect:
        return key.x + key.x2, key.y + key.y2
    return key.x, key.y


def _find_pivot(keys: List[LayoutKey]) -> Optional[LayoutKey]:
    if not keys:
        return None
    best = keys[0]
    for key in keys:
        if key.y < best.y or (abs((key.y + 1.0) - (best.y + 1.0)) < 1e-9 and key.x < best.x):
            best = key
    return best


def parse_via_layout(kle: Iterable[Any]) -> Tuple[Optional[Layout], str]:
    """Parse a VIA KLE keymap array into a Layout."""

    class State:
        def __init__(self) -> None:
            self.x = 0.0
            self.y = 0.0
            self.rotation_x = 0.0
            self.rotation_y = 0.0
            self.w = 1.0
            self.h = 1.0
            self.r = 0.0
            self.rx = 0.0
            self.ry = 0.0
            self.x2 = 0.0
            self.y2 = 0.0
            self.w2 = 0.0
            self.h2 = 0.0
            self.decal = False
            self.color = "#cccccc"
            self.text_color = "#000000"

    raw: List[Tuple[LayoutKey, str]] = []
    color_counts: Dict[str, int] = {}
    current = State()
    cluster_x = 0.0
    cluster_y = 0.0
    align = 4

    def process_value(value: Any) -> None:
        nonlocal align
        if isinstance(value, list):
            for nested in value:
                process_value(nested)
            return
        if isinstance(value, dict):
            def number(name: str) -> Optional[float]:
                candidate = value.get(name)
                if isinstance(candidate, (int, float)) and not isinstance(candidate, bool):
                    return float(candidate)
                return None

            origin = number("rx")
            if origin is not None:
                nonlocal_cluster_x = origin
                # Assignment through a mutable container avoids a second nonlocal.
                cluster[0] = nonlocal_cluster_x
                current.rotation_x = origin
                current.rx = origin
                current.x = cluster[0]
                current.y = cluster[1]
            origin = number("ry")
            if origin is not None:
                cluster[1] = origin
                current.rotation_y = origin
                current.ry = origin
                current.x = cluster[0]
                current.y = cluster[1]

            delta = number("x")
            if delta is not None:
                current.x += delta
            delta = number("y")
            if delta is not None:
                current.y += delta

            for name, attribute in (
                ("w", "w"), ("h", "h"), ("r", "r"), ("x2", "x2"),
                ("y2", "y2"), ("w2", "w2"), ("h2", "h2"),
            ):
                candidate = number(name)
                if candidate is not None:
                    setattr(current, attribute, candidate)

            decal = value.get("d")
            if isinstance(decal, bool):
                current.decal = decal
            alignment = value.get("a")
            if isinstance(alignment, (int, float)) and not isinstance(alignment, bool):
                align = int(alignment)
            color = value.get("c")
            if isinstance(color, str):
                current.color = color
            text_color = value.get("t")
            if isinstance(text_color, str):
                current.text_color = text_color
            return
        if not isinstance(value, str):
            return

        labels = _normalize_labels(value, align)
        row_col_text = labels[0]
        group_text = labels[8]
        encoder_text = labels[4]
        led_text = labels[6]

        key = LayoutKey(
            x=current.x, y=current.y, w=current.w, h=current.h,
            r=current.r, rx=current.rx, ry=current.ry,
            x2=current.x2, y2=current.y2, w2=current.w2, h2=current.h2,
            decal=current.decal,
        )

        if encoder_text.lower().startswith("e"):
            try:
                key.encoder = int(encoder_text[1:], 10)
            except ValueError:
                pass
        if led_text.lower().startswith("l"):
            try:
                key.led = int(led_text[1:], 10)
            except ValueError:
                pass

        pair = _parse_pair(group_text)
        if pair is not None:
            key.group, key.option = pair

        if key.decal or (key.encoder >= 0 and not row_col_text):
            key.row = key.col = -1
        else:
            pair = _parse_pair(row_col_text)
            if pair is not None:
                key.row, key.col = pair
            else:
                key.row = key.col = -1

        raw.append((key, current.color + ":" + current.text_color))
        color_counts[current.color + ":" + current.text_color] = (
            color_counts.get(current.color + ":" + current.text_color, 0) + 1
        )

        current.x += current.w
        current.w = 1.0
        current.h = 1.0
        current.x2 = current.y2 = current.w2 = current.h2 = 0.0
        current.decal = False

    # A one-element list keeps the cluster mutably shared with process_value.
    cluster = [cluster_x, cluster_y]

    for row in kle:
        if not isinstance(row, list):
            continue
        for value in row:
            process_value(value)
        current.y += 1.0
        current.x = current.rotation_x

    if not raw:
        return None, "The definition has an empty keymap."

    sorted_colors = sorted(color_counts.items(), key=lambda item: (-item[1], item[0]))
    color_map: Dict[str, str] = {}
    if len(sorted_colors) > 0:
        color_map[sorted_colors[0][0]] = ALPHA
    if len(sorted_colors) > 1:
        color_map[sorted_colors[1][0]] = MOD
    if len(sorted_colors) > 2:
        color_map[sorted_colors[2][0]] = ACCENT

    flat: List[LayoutKey] = []
    for key, color_key in raw:
        key.color = color_map.get(color_key, ALPHA)
        flat.append(key)

    base: List[LayoutKey] = []
    groups: Dict[int, Dict[int, List[LayoutKey]]] = {}
    for key in flat:
        if key.group >= 0:
            groups.setdefault(key.group, {}).setdefault(key.option, []).append(key)
        else:
            base.append(key)

    defaults: List[LayoutKey] = [key for key in base if not key.decal]
    for group in groups.values():
        for key in group.get(0, []):
            if not key.decal:
                defaults.append(key)
    if not defaults:
        defaults = list(flat)

    min_x = min(key.bounds()[0] for key in defaults)
    min_y = min(key.bounds()[1] for key in defaults)
    max_x = max(key.bounds()[2] for key in defaults)
    max_y = max(key.bounds()[3] for key in defaults)

    layout = Layout(
        min_x=min_x,
        min_y=min_y,
        width=max(0.1, max_x - min_x),
        height=max(0.1, max_y - min_y),
    )

    for key in base:
        key.x -= min_x
        key.y -= min_y
        key.rx -= min_x
        key.ry -= min_y
        layout.keys.append(key)

    for group_index, options in groups.items():
        zero = options.get(0, [])
        zero_pivot = _find_pivot(zero)
        if zero_pivot is None:
            for option_index, keys in options.items():
                normalized: List[LayoutKey] = []
                for key in keys:
                    key.x -= min_x
                    key.y -= min_y
                    key.rx -= min_x
                    key.ry -= min_y
                    normalized.append(key)
                layout.option_keys.setdefault(group_index, {})[option_index] = normalized
            continue
        zero_point = _pivot_point(zero_pivot)
        for option_index, keys in options.items():
            pivot = _find_pivot(keys)
            delta_x = delta_y = 0.0
            if pivot is not None:
                pivot_point = _pivot_point(pivot)
                delta_x = pivot_point[0] - zero_point[0]
                delta_y = pivot_point[1] - zero_point[1]
            normalized = []
            for key in keys:
                key.x -= delta_x + min_x
                key.y -= delta_y + min_y
                key.rx -= min_x
                key.ry -= min_y
                normalized.append(key)
            layout.option_keys.setdefault(group_index, {})[option_index] = normalized

    return layout, ""


def load_builtin_menus(path: Path) -> Dict[str, Any]:
    try:
        with open(path, "r", encoding="utf-8") as handle:
            data = json.load(handle)
        return data if isinstance(data, dict) else {}
    except (OSError, ValueError):
        return {}


def definition_from_json(
    obj: Dict[str, Any],
    source: str,
    builtin_menus: Dict[str, Any],
) -> Definition:
    definition = Definition(path=source)

    name_value = obj.get("name")
    if isinstance(name_value, str):
        definition.name = name_value
    elif isinstance(name_value, dict):
        options = name_value.get("options", [])
        definition.name = str(options[0]) if isinstance(options, list) and options else "Unnamed keyboard"
    else:
        definition.name = "Unnamed keyboard"

    definition.vendor_id, ok_vid = parse_id_number(obj.get("vendorId", ""))
    definition.product_id, ok_pid = parse_id_number(obj.get("productId", ""))
    matrix = obj.get("matrix", {})
    if isinstance(matrix, dict):
        try:
            definition.rows = int(matrix.get("rows", 0))
            definition.cols = int(matrix.get("cols", 0))
        except (TypeError, ValueError):
            definition.rows = definition.cols = 0

    if not ok_vid or not ok_pid or definition.rows <= 0 or definition.cols <= 0:
        definition.error = "Missing vendorId, productId or matrix dimensions."
        return definition

    layouts = obj.get("layouts", {})
    if not isinstance(layouts, dict):
        layouts = {}
    keymap = layouts.get("keymap", [])
    definition.keymap_kle = keymap if isinstance(keymap, list) else []
    if not definition.keymap_kle:
        definition.error = "The definition has no layouts.keymap."
        return definition

    label_values = layouts.get("labels", [])
    if isinstance(label_values, list):
        for label_value in label_values:
            choices: List[str] = []
            if isinstance(label_value, str):
                choices = [label_value, "Off", "On"]
            elif isinstance(label_value, list):
                choices = [str(value) for value in label_value]
            if choices:
                definition.layout_labels.append(choices)
                definition.layout_label_text.append(choices[0])

    # Expand built-in menu names.  The Qt parser appends the whole built-in
    # array as one item; flattening it here makes string menus usable.
    menus = obj.get("menus", [])
    if isinstance(menus, list):
        for menu_value in menus:
            if isinstance(menu_value, str):
                builtin = builtin_menus.get(menu_value)
                if isinstance(builtin, list):
                    for menu_object in builtin:
                        if isinstance(menu_object, dict):
                            definition.raw_menus.append(menu_object)
                elif isinstance(builtin, dict):
                    definition.raw_menus.append(builtin)
            elif isinstance(menu_value, dict):
                definition.raw_menus.append(menu_value)
    if not definition.raw_menus:
        lighting = obj.get("lighting", "")
        if isinstance(lighting, str) and lighting and lighting != "none":
            builtin = builtin_menus.get(lighting)
            if isinstance(builtin, list):
                for menu_object in builtin:
                    if isinstance(menu_object, dict):
                        definition.raw_menus.append(menu_object)
            elif isinstance(builtin, dict):
                definition.raw_menus.append(builtin)

    custom = obj.get("customKeycodes", [])
    definition.custom_keycodes = [v for v in custom if isinstance(v, dict)] if isinstance(custom, list) else []

    modules = obj.get("keycodes", [])
    if isinstance(modules, list):
        definition.keycode_modules = [str(value) for value in modules if isinstance(value, str)]

    layout, error = parse_via_layout(definition.keymap_kle)
    if layout is None:
        definition.error = error
        return definition
    definition.layout = layout
    definition.valid = True
    definition.error = ""
    return definition


def definition_from_file(
    path: Path,
    builtin_menus: Dict[str, Any],
) -> Definition:
    try:
        with open(path, "r", encoding="utf-8") as handle:
            obj = json.load(handle)
    except OSError as exc:
        return Definition(path=str(path), error=f"Cannot open {path}: {exc}")
    except ValueError as exc:
        return Definition(path=str(path), error=f"JSON error in {path}: {exc}")
    if not isinstance(obj, dict):
        return Definition(path=str(path), error=f"JSON error in {path}: not an object")
    return definition_from_json(obj, str(path), builtin_menus)


class DefinitionIndex:
    """VID/PID -> definition path index."""

    def __init__(self, index_path: Path, definitions_root: Path) -> None:
        self.index_path = index_path
        self.definitions_root = definitions_root
        self.entries: List[Dict[str, Any]] = []
        self.by_id: Dict[Tuple[int, int], str] = {}
        self._loaded = False

    def load(self) -> "DefinitionIndex":
        if self._loaded:
            return self
        try:
            with open(self.index_path, "r", encoding="utf-8") as handle:
                root = json.load(handle)
            entries = root.get("definitions", []) if isinstance(root, dict) else []
            if isinstance(entries, list):
                self.entries = [entry for entry in entries if isinstance(entry, dict)]
        except (OSError, ValueError):
            self.entries = []
        for entry in self.entries:
            try:
                key = (int(entry.get("vid", 0)) & 0xFFFF, int(entry.get("pid", 0)) & 0xFFFF)
            except (TypeError, ValueError):
                continue
            path = str(entry.get("path", ""))
            if path and key not in self.by_id:
                self.by_id[key] = path
        self._loaded = True
        return self

    @property
    def loaded(self) -> bool:
        return self._loaded

    def path_for(self, vendor_id: int, product_id: int) -> Optional[Path]:
        self.load()
        relative = self.by_id.get((vendor_id & 0xFFFF, product_id & 0xFFFF))
        if not relative:
            return None
        return self.definitions_root / relative

    def search(self, text: str, limit: int = 30) -> List[Dict[str, Any]]:
        self.load()
        query = text.strip().lower()
        if not query:
            return self.entries[:limit]
        matches = []
        for entry in self.entries:
            name = str(entry.get("name", "")).lower()
            if query in name:
                matches.append(entry)
                if len(matches) >= limit:
                    break
        return matches
