# QQVia TUI - VIA keycode database
# Copyright (C) 2026 QQVia contributors
# SPDX-License-Identifier: MIT
"""Keycode maps, VIA expressions and display labels.

This is a dependency-free port of src/core/keycodes.cpp.  It reads the same
data/keycodes.json that the Qt application bundles.
"""

from __future__ import annotations

import json
from dataclasses import dataclass, field
from pathlib import Path
from typing import Dict, Iterable, List, Optional, Tuple


@dataclass
class KeycodeItem:
    code: str = ""
    name: str = ""
    title: str = ""
    keys: str = ""


@dataclass
class KeycodeGroup:
    id: str = ""
    label: str = ""
    items: List[KeycodeItem] = field(default_factory=list)


@dataclass
class QuantumRanges:
    mods: int = 0x0100
    mods_max: int = 0x1FFF
    mod_tap: int = 0x6000
    mod_tap_max: int = 0x7FFF
    layer_tap: int = 0x4000
    layer_tap_max: int = 0x4FFF
    layer_mod: int = 0x5900
    layer_mod_max: int = 0x59FF
    to: int = 0x5010
    to_max: int = 0x501F
    momentary: int = 0x5100
    momentary_max: int = 0x511F
    def_layer: int = 0x5200
    def_layer_max: int = 0x521F
    toggle_layer: int = 0x5300
    toggle_layer_max: int = 0x531F
    one_shot_layer: int = 0x5400
    one_shot_layer_max: int = 0x541F
    one_shot_mod: int = 0x5500
    one_shot_mod_max: int = 0x55FF
    layer_tap_toggle: int = 0x5800
    layer_tap_toggle_max: int = 0x581F
    layer_mod_mask: int = 0x000F
    macro: int = 0x5F12
    macro_max: int = 0x5F21
    custom: int = 0x5F80
    custom_max: int = 0x5F8F


# The order of these tables defines how nested modifier expressions render.
MODIFIERS: Tuple[Tuple[str, int], ...] = (
    ("LCTL", 0x0100), ("C", 0x0100), ("LSFT", 0x0200), ("S", 0x0200),
    ("LALT", 0x0400), ("A", 0x0400), ("LGUI", 0x0800), ("G", 0x0800),
    ("LCMD", 0x0800), ("LWIN", 0x0800), ("RCTL", 0x1100), ("RSFT", 0x1200),
    ("ALGR", 0x1400), ("RALT", 0x1400), ("RCMD", 0x1800), ("RWIN", 0x1800),
    ("RGUI", 0x1800), ("SCMD", 0x0A00), ("SWIN", 0x0A00), ("SGUI", 0x0A00),
    ("LSG", 0x0A00), ("LAG", 0x0C00), ("RSG", 0x1A00), ("RAG", 0x1C00),
    ("LCA", 0x0500), ("LSA", 0x0600), ("SAGR", 0x1600), ("RSA", 0x1600),
    ("RCS", 0x1300), ("LCAG", 0x0D00), ("MEH", 0x0700), ("HYPR", 0x0F00),
)

MOD_MASKS: Tuple[Tuple[str, int], ...] = (
    ("MOD_LCTL", 0x0001), ("MOD_LSFT", 0x0002), ("MOD_LALT", 0x0004),
    ("MOD_LGUI", 0x0008), ("MOD_RCTL", 0x0011), ("MOD_RSFT", 0x0012),
    ("MOD_RALT", 0x0014), ("MOD_RGUI", 0x0018), ("MOD_HYPR", 0x000F),
    ("MOD_MEH", 0x0007),
)


def _clean_token(token: str) -> str:
    return token.strip().upper().replace(" ", "")


def _modifier_value(token: str) -> Optional[int]:
    t = _clean_token(token)
    for name, value in MODIFIERS:
        if t == name:
            return value
    return None


def _modifier_mask(text: str) -> Optional[int]:
    out = 0
    for part in _clean_token(text).split("|"):
        if not part:
            return None
        found = False
        for name, value in MOD_MASKS:
            if part == name:
                out |= value
                found = True
                break
        if not found:
            return None
    return out if out else None


def mask_to_string(mask: int) -> str:
    parts: List[str] = []
    for name, value in MOD_MASKS:
        if value in (0x000F, 0x0007):
            continue
        if (mask & value) == value:
            parts.append(name)
    return " | ".join(parts) if parts else str(mask)


def _parse_int(text: str) -> Optional[int]:
    try:
        # Qt's toInt() accepts surrounding whitespace and a leading sign.
        value = int(text.strip(), 10)
    except (TypeError, ValueError):
        return None
    return value


class KeycodeDatabase:
    """Loaded-keycode database shared by the TUI."""

    def __init__(self, path: Optional[Path] = None) -> None:
        self.path = path
        self._loaded = False
        self.groups: List[KeycodeGroup] = []
        self.items_by_code: Dict[str, KeycodeItem] = {}
        self.maps: Dict[str, Dict[str, int]] = {}
        self.reverse: Dict[str, Dict[int, str]] = {}
        self.ranges: Dict[str, QuantumRanges] = {}

    # -- loading ---------------------------------------------------------
    def load(self, path: Optional[Path] = None) -> "KeycodeDatabase":
        if self._loaded:
            return self
        if path is not None:
            self.path = path
        if self.path is None:
            raise FileNotFoundError("keycodes.json path is not set")
        with open(self.path, "r", encoding="utf-8") as handle:
            root = json.load(handle)

        for map_name, raw in root.get("maps", {}).items():
            mapping: Dict[str, int] = {}
            if isinstance(raw, dict):
                for key, value in raw.items():
                    if isinstance(value, (int, float)):
                        mapping[str(key)] = int(value)
            self.maps[str(map_name)] = mapping

        for group_value in root.get("groups", []):
            if not isinstance(group_value, dict):
                continue
            group = KeycodeGroup(
                id=str(group_value.get("id", "")),
                label=str(group_value.get("label", "")),
            )
            for item_value in group_value.get("keycodes", []):
                if not isinstance(item_value, dict):
                    continue
                item = KeycodeItem(
                    code=str(item_value.get("code", "")),
                    name=str(item_value.get("name", "")),
                    title=str(item_value.get("title", "")),
                    keys=str(item_value.get("keys", "")),
                )
                if not item.code:
                    continue
                if item.code not in self.items_by_code:
                    self.items_by_code[item.code] = item
                group.items.append(item)
            if group.items:
                self.groups.append(group)

        for name in self.maps:
            self._build_reverse(name)
        self._loaded = True
        return self

    def _build_reverse(self, map_name: str) -> None:
        mapping = self.maps.get(map_name, {})
        reverse: Dict[int, str] = {}
        # QMap iterates in sorted key order; preserve that for stable labels.
        for code in sorted(mapping.keys()):
            if code.startswith("_"):
                continue
            value = mapping[code]
            if value not in reverse:
                reverse[value] = code
        self.reverse[map_name] = reverse

        def read(key: str, fallback: int) -> int:
            return int(mapping.get(key, fallback))

        r = QuantumRanges(
            mods=read("_QK_MODS", 0x0100),
            mods_max=read("_QK_MODS_MAX", 0x1FFF),
            mod_tap=read("_QK_MOD_TAP", 0x6000),
            mod_tap_max=read("_QK_MOD_TAP_MAX", 0x7FFF),
            layer_tap=read("_QK_LAYER_TAP", 0x4000),
            layer_tap_max=read("_QK_LAYER_TAP_MAX", 0x4FFF),
            layer_mod=read("_QK_LAYER_MOD", 0x5900),
            layer_mod_max=read("_QK_LAYER_MOD_MAX", 0x59FF),
            to=read("_QK_TO", 0x5010),
            to_max=read("_QK_TO_MAX", 0x501F),
            momentary=read("_QK_MOMENTARY", 0x5100),
            momentary_max=read("_QK_MOMENTARY_MAX", 0x511F),
            def_layer=read("_QK_DEF_LAYER", 0x5200),
            def_layer_max=read("_QK_DEF_LAYER_MAX", 0x521F),
            toggle_layer=read("_QK_TOGGLE_LAYER", 0x5300),
            toggle_layer_max=read("_QK_TOGGLE_LAYER_MAX", 0x531F),
            one_shot_layer=read("_QK_ONE_SHOT_LAYER", 0x5400),
            one_shot_layer_max=read("_QK_ONE_SHOT_LAYER_MAX", 0x541F),
            one_shot_mod=read("_QK_ONE_SHOT_MOD", 0x5500),
            one_shot_mod_max=read("_QK_ONE_SHOT_MOD_MAX", 0x55FF),
            layer_tap_toggle=read("_QK_LAYER_TAP_TOGGLE", 0x5800),
            layer_tap_toggle_max=read("_QK_LAYER_TAP_TOGGLE_MAX", 0x581F),
            layer_mod_mask=read("_QK_LAYER_MOD_MASK", 0x0F),
            macro=read("_QK_MACRO", 0x5F12),
            macro_max=read("_QK_MACRO_MAX", 0x5F21),
            custom=read("_QK_KB", 0x5F80),
            custom_max=read("_QK_KB_MAX", 0x5F8F),
        )
        self.ranges[map_name] = r

    # -- lookups ---------------------------------------------------------
    @property
    def loaded(self) -> bool:
        return self._loaded

    def map_name_for_protocol(self, protocol: int) -> str:
        if protocol >= 13:
            return "v13"
        if protocol == 12:
            return "v12"
        if protocol == 11:
            return "v11"
        if protocol == 10:
            return "v10"
        return "default"

    def map_for_protocol(self, protocol: int) -> Dict[str, int]:
        return self.maps.get(self.map_name_for_protocol(protocol), {})

    def reverse_map_for_protocol(self, protocol: int) -> Dict[int, str]:
        return self.reverse.get(self.map_name_for_protocol(protocol), {})

    def ranges_for_protocol(self, protocol: int) -> QuantumRanges:
        return self.ranges.get(self.map_name_for_protocol(protocol), QuantumRanges())

    def value_for(self, code: str, protocol: int) -> int:
        return self.map_for_protocol(protocol).get(code.strip().upper(), 0)

    def code_for(self, value: int, protocol: int) -> str:
        return self.reverse_map_for_protocol(protocol).get(value & 0xFFFF, "")

    def item_for_code(self, code: str) -> Optional[KeycodeItem]:
        return self.items_by_code.get(code)

    def item_for_value(self, value: int, protocol: int) -> Optional[KeycodeItem]:
        code = self.code_for(value, protocol)
        return self.item_for_code(code) if code else None

    # -- expression parsing ---------------------------------------------
    def parse_expression(self, expression: str, protocol: int) -> Optional[int]:
        trimmed = expression.strip()
        if not trimmed:
            return None
        mapping = self.map_for_protocol(protocol)
        upper = trimmed.upper()
        if upper in mapping:
            return mapping[upper]

        open_pos = upper.find("(")
        if open_pos < 0:
            return None
        close_pos = upper.rfind(")")
        if close_pos <= open_pos:
            return None
        head = _clean_token(upper[:open_pos])
        inner = upper[open_pos + 1:close_pos].strip()
        r = self.ranges_for_protocol(protocol)

        if head in ("MO", "DF", "TG", "OSL", "TT", "TO"):
            layer = _parse_int(inner)
            if layer is None or layer < 0:
                return None
            base = {
                "MO": r.momentary,
                "DF": r.def_layer,
                "TG": r.toggle_layer,
                "OSL": r.one_shot_layer,
                "TT": r.layer_tap_toggle,
                "TO": r.to,
            }[head]
            return (base | (layer & 0xFF)) & 0xFFFF

        if head == "OSM":
            mods = _modifier_mask(inner)
            if mods is None:
                return None
            return (r.one_shot_mod | (mods & 0xFF)) & 0xFFFF

        if head == "LM":
            parts = inner.split(",")
            if len(parts) != 2:
                return None
            layer = _parse_int(parts[0])
            mods = _modifier_mask(parts[1])
            if layer is None or layer < 0 or mods is None:
                return None
            shift = 0
            mask = r.layer_mod_mask
            while (mask >> shift) > 1:
                shift += 1
            return (r.layer_mod | ((layer & 0xF) << shift) | (mods & mask)) & 0xFFFF

        if head in ("LT", "MT"):
            parts = inner.split(",")
            if len(parts) != 2:
                return None
            keycode = self.parse_expression(parts[1], protocol)
            if keycode is None:
                return None
            if head == "LT":
                layer = _parse_int(parts[0])
                if layer is None or layer < 0:
                    return None
                return (r.layer_tap | ((layer & 0xF) << 8) | (keycode & 0xFF)) & 0xFFFF
            mods = _modifier_mask(parts[0])
            if mods is None:
                return None
            return (r.mod_tap | ((mods & 0x1F) << 8) | (keycode & 0xFF)) & 0xFFFF

        if head in ("CUSTOM", "MACRO"):
            index = _parse_int(inner)
            if index is None or index < 0:
                return None
            if head == "CUSTOM":
                if r.custom_max < r.custom or r.custom + index > r.custom_max:
                    return None
                return (r.custom + index) & 0xFFFF
            if r.macro_max < r.macro or r.macro + index > r.macro_max:
                return None
            return (r.macro + index) & 0xFFFF

        mod = _modifier_value(head)
        if mod is None:
            return None
        inner_value = self.parse_expression(inner, protocol)
        if inner_value is None:
            return None
        return (mod | inner_value) & 0xFFFF

    # -- rendering -------------------------------------------------------
    def advanced_expression(self, value: int, protocol: int) -> str:
        r = self.ranges_for_protocol(protocol)
        reverse = self.reverse_map_for_protocol(protocol)

        ranges = (
            (r.mods, r.mods_max, "MODS"),
            (r.mod_tap, r.mod_tap_max, "MT"),
            (r.layer_tap, r.layer_tap_max, "LT"),
            (r.layer_mod, r.layer_mod_max, "LM"),
            (r.to, r.to_max, "TO"),
            (r.momentary, r.momentary_max, "MO"),
            (r.def_layer, r.def_layer_max, "DF"),
            (r.toggle_layer, r.toggle_layer_max, "TG"),
            (r.one_shot_layer, r.one_shot_layer_max, "OSL"),
            (r.one_shot_mod, r.one_shot_mod_max, "OSM"),
            (r.layer_tap_toggle, r.layer_tap_toggle_max, "TT"),
            (r.custom, r.custom_max, "CUSTOM"),
            (r.macro, r.macro_max, "MACRO"),
        )
        range_name = ""
        range_low = 0
        for low, high, name in ranges:
            if high >= low and low <= value <= high:
                range_name = name
                range_low = low
        if not range_name:
            return ""

        remainder = value - range_low

        def keycode_name(v: int) -> str:
            return reverse.get(v, "KC_NO")

        if range_name == "MODS":
            contained = keycode_name(value & 0x00FF)
            mod_value = value & 0x1F00
            combos = (
                ("HYPR", 0x0F00), ("MEH", 0x0700), ("LCAG", 0x0D00),
                ("LAG", 0x0C00), ("LCA", 0x0500), ("LSA", 0x0600),
                ("SAGR", 0x1600), ("RCS", 0x1300), ("RSG", 0x1A00),
                ("RAG", 0x1C00), ("SGUI", 0x0A00),
            )
            for name, combo in combos:
                if mod_value == combo:
                    return f"{name}({contained})"

            simple = (
                ("LCTL", 0x0100), ("LSFT", 0x0200), ("LALT", 0x0400),
                ("LGUI", 0x0800), ("RCTL", 0x1100), ("RSFT", 0x1200),
                ("RALT", 0x1400), ("RGUI", 0x1800),
            )
            names = [name for name, m in simple if (mod_value & m) == m]
            if not names:
                return "KC_NO"
            out = names[0]
            for name in names[1:]:
                out += "(" + name
            out += "(" + contained
            out += ")" * len(names)
            return out

        if range_name == "MT":
            mods = (remainder >> 8) & 0x1F
            return f"MT({mask_to_string(mods)}, {keycode_name(remainder & 0xFF)})"
        if range_name == "LT":
            return f"LT({remainder >> 8}, {keycode_name(remainder & 0xFF)})"
        if range_name == "LM":
            shift = 0
            mask = r.layer_mod_mask
            while (mask >> shift) > 1:
                shift += 1
            return f"LM({remainder >> shift}, {mask_to_string(remainder & mask)})"
        if range_name == "OSM":
            return f"OSM({mask_to_string(remainder & 0xFF)})"
        return f"{range_name}({remainder})"

    def label(
        self,
        value: int,
        protocol: int,
        custom_names: Optional[Iterable[str]] = None,
        macro_names: Optional[Iterable[str]] = None,
    ) -> str:
        r = self.ranges_for_protocol(protocol)
        custom_names = list(custom_names or [])
        macro_names = list(macro_names or [])
        if r.custom_max >= r.custom and r.custom <= value <= r.custom_max:
            index = value - r.custom
            if index < len(custom_names) and custom_names[index]:
                return custom_names[index]
            return f"USER({index})"
        if r.macro_max >= r.macro and r.macro <= value <= r.macro_max:
            index = value - r.macro
            if index < len(macro_names) and macro_names[index]:
                return f"M{index}"
            return f"MACRO({index})"

        item = self.item_for_value(value, protocol)
        if item is not None:
            if item.name:
                return item.name
            if item.title:
                return item.title
            return item.code
        advanced = self.advanced_expression(value, protocol)
        if advanced:
            return advanced
        return f"0x{value & 0xFFFF:04X}"

    def code_label(self, code: str) -> str:
        item = self.item_for_code(code)
        if item is not None:
            if item.name:
                return item.name
            if item.title:
                return item.title
        return code

    def code_short_label(self, code: str) -> str:
        item = self.item_for_code(code)
        if item is not None:
            if item.keys:
                return item.keys
            if item.name:
                return item.name
        return code


_db: Optional[KeycodeDatabase] = None


def database() -> KeycodeDatabase:
    """Return the shared database.  Call load_database() during startup."""
    global _db
    if _db is None:
        _db = KeycodeDatabase()
    return _db


def load_database(path: Path) -> KeycodeDatabase:
    global _db
    _db = KeycodeDatabase(path).load()
    return _db
