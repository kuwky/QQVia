// QQVia TUI - runtime paths and shared data
// Copyright (C) 2026 QQVia contributors
// SPDX-License-Identifier: MIT

use std::collections::HashMap;
use std::env;
use std::path::{Path, PathBuf};

use serde_json::Value;

use crate::definitions::{definition_from_file, load_builtin_menus, Definition, DefinitionIndex};
use crate::keycodes::KeycodeDatabase;

pub fn find_root() -> Result<PathBuf, String> {
    let mut candidates: Vec<PathBuf> = Vec::new();
    if let Ok(value) = env::var("QQVIA_ROOT") {
        if !value.is_empty() {
            candidates.push(expand_tilde(&value));
        }
    }
    if let Ok(exe) = env::current_exe() {
        candidates.extend(exe.ancestors().map(|path| path.to_path_buf()));
    }
    if let Ok(cwd) = env::current_dir() {
        candidates.extend(cwd.ancestors().map(|path| path.to_path_buf()));
    }
    candidates.push(PathBuf::from("/usr/share/qqvia"));
    candidates.push(PathBuf::from("/usr/local/share/qqvia"));

    let mut seen = std::collections::HashSet::new();
    for candidate in candidates {
        let Ok(resolved) = candidate.canonicalize() else {
            continue;
        };
        if !seen.insert(resolved.clone()) {
            continue;
        }
        if resolved.join("data/keycodes.json").is_file()
            && resolved.join("definitions/index.json").is_file()
        {
            return Ok(resolved);
        }
    }
    Err("Could not find QQVia data. Set QQVIA_ROOT or relocate the data/ and definitions/ directories.".to_string())
}

pub fn expand_tilde(text: &str) -> PathBuf {
    if text == "~" {
        if let Ok(home) = env::var("HOME") {
            return PathBuf::from(home);
        }
    }
    if let Some(rest) = text.strip_prefix("~/") {
        if let Ok(home) = env::var("HOME") {
            return PathBuf::from(home).join(rest);
        }
    }
    PathBuf::from(text)
}

pub struct Runtime {
    pub root: PathBuf,
    pub db: KeycodeDatabase,
    pub builtin_menus: HashMap<String, Value>,
    pub index: DefinitionIndex,
    pub demo_definition: Definition,
    definitions: HashMap<u32, Definition>,
}

impl Runtime {
    pub fn data_dir(&self) -> PathBuf {
        self.root.join("data")
    }

    pub fn definitions_dir(&self) -> PathBuf {
        self.root.join("definitions")
    }

    pub fn definition_for_path(&self, path: &Path) -> Definition {
        definition_from_file(path, &self.builtin_menus)
    }

    pub fn definition_for_device(
        &mut self,
        vendor_id: u16,
        product_id: u16,
        demo: bool,
    ) -> Definition {
        if demo {
            return self.demo_definition.clone();
        }
        let cache_key = ((vendor_id as u32) << 16) | product_id as u32;
        if let Some(definition) = self.definitions.get(&cache_key) {
            return definition.clone();
        }
        let definition = match self.index.path_for(vendor_id, product_id) {
            Some(path) => self.definition_for_path(&path),
            None => Definition {
                name: "Unknown keyboard".to_string(),
                error: format!(
                    "No VIA definition for {vendor_id:04X}:{product_id:04X}. Import one from Settings."
                ),
                ..Default::default()
            },
        };
        self.definitions.insert(cache_key, definition.clone());
        definition
    }
}

pub fn init_runtime(root: Option<PathBuf>) -> Result<Runtime, String> {
    let root = match root {
        Some(path) => path
            .canonicalize()
            .map_err(|error| format!("Cannot open {}: {error}", path.display()))?,
        None => find_root()?,
    };
    let db = KeycodeDatabase::load(&root.join("data/keycodes.json"))?;
    let builtin_menus = load_builtin_menus(&root.join("data/menus.json"));
    let mut index = DefinitionIndex::new(
        root.join("definitions/index.json"),
        root.join("definitions"),
    );
    index.load();
    let demo_definition = definition_from_file(&root.join("data/demo.json"), &builtin_menus);
    Ok(Runtime {
        root,
        db,
        builtin_menus,
        index,
        demo_definition,
        definitions: HashMap::new(),
    })
}
