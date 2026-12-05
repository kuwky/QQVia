# QQVia TUI - runtime paths and shared data
# Copyright (C) 2026 QQVia contributors
# SPDX-License-Identifier: MIT
"""Locate QQVia data files and hold the loaded databases."""

from __future__ import annotations

import os
from dataclasses import dataclass, field
from pathlib import Path
from typing import Dict, Optional

from .definitions import (
    Definition,
    DefinitionIndex,
    definition_from_file,
    load_builtin_menus,
)
from .keycodes import KeycodeDatabase, load_database


def find_root() -> Path:
    env = os.environ.get("QQVIA_ROOT")
    candidates = []
    if env:
        candidates.append(Path(env).expanduser())
    here = Path(__file__).resolve()
    candidates.extend([
        here.parents[2],  # repo root: tui/qqvia_tui/runtime.py
        Path.cwd(),
        *Path.cwd().resolve().parents,
        here.parents[1],
        Path("/usr/share/qqvia"),
        Path("/usr/local/share/qqvia"),
    ])
    seen = set()
    for candidate in candidates:
        try:
            resolved = candidate.resolve()
        except OSError:
            continue
        if resolved in seen:
            continue
        seen.add(resolved)
        if (resolved / "data" / "keycodes.json").is_file() and (
            resolved / "definitions" / "index.json"
        ).is_file():
            return resolved
    raise FileNotFoundError(
        "Could not find QQVia data. Set QQVIA_ROOT to the repository root."
    )


@dataclass
class Runtime:
    root: Path
    db: KeycodeDatabase
    builtin_menus: Dict[str, object]
    index: DefinitionIndex
    demo_definition: Definition
    _definitions: Dict[int, Definition] = field(default_factory=dict)
    _demo: Optional[Definition] = None

    @property
    def data_dir(self) -> Path:
        return self.root / "data"

    @property
    def definitions_dir(self) -> Path:
        return self.root / "definitions"

    def definition_for_path(self, path: Path | str) -> Definition:
        return definition_from_file(Path(path).expanduser(), self.builtin_menus)

    def definition_for_device(self, vendor_id: int, product_id: int, demo: bool = False) -> Definition:
        if demo:
            if self._demo is None:
                self._demo = definition_from_file(
                    self.data_dir / "demo.json", self.builtin_menus
                )
            return self._demo
        cache_key = ((vendor_id & 0xFFFF) << 16) | (product_id & 0xFFFF)
        if cache_key in self._definitions:
            return self._definitions[cache_key]
        path = self.index.path_for(vendor_id, product_id)
        if path is None:
            definition = Definition(
                path="",
                name="Unknown keyboard",
                error=(
                    f"No VIA definition for {vendor_id & 0xFFFF:04X}:"
                    f"{product_id & 0xFFFF:04X}. Import one from Settings."
                ),
            )
        else:
            definition = definition_from_file(path, self.builtin_menus)
        self._definitions[cache_key] = definition
        return definition


_runtime: Optional[Runtime] = None


def init_runtime(root: Optional[Path] = None) -> Runtime:
    global _runtime
    root = root or find_root()
    db = load_database(root / "data" / "keycodes.json")
    menus = load_builtin_menus(root / "data" / "menus.json")
    index = DefinitionIndex(root / "definitions" / "index.json", root / "definitions").load()
    demo = definition_from_file(root / "data" / "demo.json", menus)
    _runtime = Runtime(root=root, db=db, builtin_menus=menus, index=index, demo_definition=demo)
    return _runtime


def runtime() -> Runtime:
    if _runtime is None:
        return init_runtime()
    return _runtime


def database() -> KeycodeDatabase:
    return runtime().db
