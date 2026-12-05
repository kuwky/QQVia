// QQVia TUI - VIA keycode database
// Copyright (C) 2026 QQVia contributors
// SPDX-License-Identifier: MIT

use std::collections::{BTreeMap, HashMap};
use std::fs;
use std::path::Path;

use serde_json::Value;

#[derive(Clone, Debug, Default)]
pub struct KeycodeItem {
    pub code: String,
    pub name: String,
    pub title: String,
    pub keys: String,
}

#[derive(Clone, Debug, Default)]
pub struct KeycodeGroup {
    pub id: String,
    pub label: String,
    pub items: Vec<KeycodeItem>,
}

#[derive(Clone, Debug)]
pub struct QuantumRanges {
    pub mods: u16,
    pub mods_max: u16,
    pub mod_tap: u16,
    pub mod_tap_max: u16,
    pub layer_tap: u16,
    pub layer_tap_max: u16,
    pub layer_mod: u16,
    pub layer_mod_max: u16,
    pub to: u16,
    pub to_max: u16,
    pub momentary: u16,
    pub momentary_max: u16,
    pub def_layer: u16,
    pub def_layer_max: u16,
    pub toggle_layer: u16,
    pub toggle_layer_max: u16,
    pub one_shot_layer: u16,
    pub one_shot_layer_max: u16,
    pub one_shot_mod: u16,
    pub one_shot_mod_max: u16,
    pub layer_tap_toggle: u16,
    pub layer_tap_toggle_max: u16,
    pub layer_mod_mask: u16,
    pub macro_base: u16,
    pub macro_max: u16,
    pub custom: u16,
    pub custom_max: u16,
}

impl Default for QuantumRanges {
    fn default() -> Self {
        Self {
            mods: 0x0100,
            mods_max: 0x1FFF,
            mod_tap: 0x6000,
            mod_tap_max: 0x7FFF,
            layer_tap: 0x4000,
            layer_tap_max: 0x4FFF,
            layer_mod: 0x5900,
            layer_mod_max: 0x59FF,
            to: 0x5010,
            to_max: 0x501F,
            momentary: 0x5100,
            momentary_max: 0x511F,
            def_layer: 0x5200,
            def_layer_max: 0x521F,
            toggle_layer: 0x5300,
            toggle_layer_max: 0x531F,
            one_shot_layer: 0x5400,
            one_shot_layer_max: 0x541F,
            one_shot_mod: 0x5500,
            one_shot_mod_max: 0x55FF,
            layer_tap_toggle: 0x5800,
            layer_tap_toggle_max: 0x581F,
            layer_mod_mask: 0x000F,
            macro_base: 0x5F12,
            macro_max: 0x5F21,
            custom: 0x5F80,
            custom_max: 0x5F8F,
        }
    }
}

const MODIFIERS: &[(&str, u16)] = &[
    ("LCTL", 0x0100),
    ("C", 0x0100),
    ("LSFT", 0x0200),
    ("S", 0x0200),
    ("LALT", 0x0400),
    ("A", 0x0400),
    ("LGUI", 0x0800),
    ("G", 0x0800),
    ("LCMD", 0x0800),
    ("LWIN", 0x0800),
    ("RCTL", 0x1100),
    ("RSFT", 0x1200),
    ("ALGR", 0x1400),
    ("RALT", 0x1400),
    ("RCMD", 0x1800),
    ("RWIN", 0x1800),
    ("RGUI", 0x1800),
    ("SCMD", 0x0A00),
    ("SWIN", 0x0A00),
    ("SGUI", 0x0A00),
    ("LSG", 0x0A00),
    ("LAG", 0x0C00),
    ("RSG", 0x1A00),
    ("RAG", 0x1C00),
    ("LCA", 0x0500),
    ("LSA", 0x0600),
    ("SAGR", 0x1600),
    ("RSA", 0x1600),
    ("RCS", 0x1300),
    ("LCAG", 0x0D00),
    ("MEH", 0x0700),
    ("HYPR", 0x0F00),
];

const MOD_MASKS: &[(&str, u16)] = &[
    ("MOD_LCTL", 0x0001),
    ("MOD_LSFT", 0x0002),
    ("MOD_LALT", 0x0004),
    ("MOD_LGUI", 0x0008),
    ("MOD_RCTL", 0x0011),
    ("MOD_RSFT", 0x0012),
    ("MOD_RALT", 0x0014),
    ("MOD_RGUI", 0x0018),
    ("MOD_HYPR", 0x000F),
    ("MOD_MEH", 0x0007),
];

fn clean_token(token: &str) -> String {
    token.trim().to_uppercase().replace(' ', "")
}

fn modifier_value(token: &str) -> Option<u16> {
    let token = clean_token(token);
    MODIFIERS
        .iter()
        .find(|(name, _)| *name == token)
        .map(|(_, value)| *value)
}

fn modifier_mask(text: &str) -> Option<u16> {
    let mut out = 0u16;
    for part in clean_token(text).split('|') {
        if part.is_empty() {
            return None;
        }
        let mut found = false;
        for (name, value) in MOD_MASKS {
            if part == *name {
                out |= *value;
                found = true;
                break;
            }
        }
        if !found {
            return None;
        }
    }
    if out == 0 {
        None
    } else {
        Some(out)
    }
}

pub fn mask_to_string(mask: u16) -> String {
    let mut parts = Vec::new();
    for (name, value) in MOD_MASKS {
        if *value == 0x000F || *value == 0x0007 {
            continue;
        }
        if (mask & value) == *value {
            parts.push(*name);
        }
    }
    if parts.is_empty() {
        mask.to_string()
    } else {
        parts.join(" | ")
    }
}

fn parse_int(text: &str) -> Option<i32> {
    text.trim().parse::<i32>().ok()
}

#[derive(Clone)]
pub struct KeycodeDatabase {
    pub groups: Vec<KeycodeGroup>,
    pub items_by_code: HashMap<String, KeycodeItem>,
    pub maps: HashMap<String, BTreeMap<String, u16>>,
    pub reverse: HashMap<String, BTreeMap<u16, String>>,
    pub ranges: HashMap<String, QuantumRanges>,
}

impl KeycodeDatabase {
    pub fn load(path: &Path) -> Result<Self, String> {
        let text = fs::read_to_string(path)
            .map_err(|error| format!("Cannot open {}: {error}", path.display()))?;
        let root: Value = serde_json::from_str(&text)
            .map_err(|error| format!("JSON error in {}: {error}", path.display()))?;
        let mut db = Self {
            groups: Vec::new(),
            items_by_code: HashMap::new(),
            maps: HashMap::new(),
            reverse: HashMap::new(),
            ranges: HashMap::new(),
        };

        if let Some(maps) = root.get("maps").and_then(|v| v.as_object()) {
            for (map_name, raw) in maps {
                let mut mapping = BTreeMap::new();
                if let Some(values) = raw.as_object() {
                    for (key, value) in values {
                        if let Some(number) = value.as_i64() {
                            mapping.insert(key.to_string(), (number & 0xFFFF) as u16);
                        }
                    }
                }
                db.maps.insert(map_name.to_string(), mapping);
            }
        }

        if let Some(groups) = root.get("groups").and_then(|v| v.as_array()) {
            for group_value in groups {
                let Some(group_obj) = group_value.as_object() else {
                    continue;
                };
                let mut group = KeycodeGroup {
                    id: group_obj
                        .get("id")
                        .and_then(|v| v.as_str())
                        .unwrap_or("")
                        .to_string(),
                    label: group_obj
                        .get("label")
                        .and_then(|v| v.as_str())
                        .unwrap_or("")
                        .to_string(),
                    items: Vec::new(),
                };
                if let Some(items) = group_obj.get("keycodes").and_then(|v| v.as_array()) {
                    for item_value in items {
                        let Some(item_obj) = item_value.as_object() else {
                            continue;
                        };
                        let item = KeycodeItem {
                            code: item_obj
                                .get("code")
                                .and_then(|v| v.as_str())
                                .unwrap_or("")
                                .to_string(),
                            name: item_obj
                                .get("name")
                                .and_then(|v| v.as_str())
                                .unwrap_or("")
                                .to_string(),
                            title: item_obj
                                .get("title")
                                .and_then(|v| v.as_str())
                                .unwrap_or("")
                                .to_string(),
                            keys: item_obj
                                .get("keys")
                                .and_then(|v| v.as_str())
                                .unwrap_or("")
                                .to_string(),
                        };
                        if item.code.is_empty() {
                            continue;
                        }
                        db.items_by_code
                            .entry(item.code.clone())
                            .or_insert_with(|| item.clone());
                        group.items.push(item);
                    }
                }
                if !group.items.is_empty() {
                    db.groups.push(group);
                }
            }
        }

        let names: Vec<String> = db.maps.keys().cloned().collect();
        for name in names {
            db.build_reverse(&name);
        }
        Ok(db)
    }

    fn build_reverse(&mut self, map_name: &str) {
        let mapping = self.maps.get(map_name).cloned().unwrap_or_default();
        let mut reverse = BTreeMap::new();
        for (code, value) in &mapping {
            if code.starts_with('_') {
                continue;
            }
            reverse.entry(*value).or_insert_with(|| code.clone());
        }
        self.reverse.insert(map_name.to_string(), reverse);

        let read = |key: &str, fallback: u16| -> u16 { *mapping.get(key).unwrap_or(&fallback) };
        let ranges = QuantumRanges {
            mods: read("_QK_MODS", 0x0100),
            mods_max: read("_QK_MODS_MAX", 0x1FFF),
            mod_tap: read("_QK_MOD_TAP", 0x6000),
            mod_tap_max: read("_QK_MOD_TAP_MAX", 0x7FFF),
            layer_tap: read("_QK_LAYER_TAP", 0x4000),
            layer_tap_max: read("_QK_LAYER_TAP_MAX", 0x4FFF),
            layer_mod: read("_QK_LAYER_MOD", 0x5900),
            layer_mod_max: read("_QK_LAYER_MOD_MAX", 0x59FF),
            to: read("_QK_TO", 0x5010),
            to_max: read("_QK_TO_MAX", 0x501F),
            momentary: read("_QK_MOMENTARY", 0x5100),
            momentary_max: read("_QK_MOMENTARY_MAX", 0x511F),
            def_layer: read("_QK_DEF_LAYER", 0x5200),
            def_layer_max: read("_QK_DEF_LAYER_MAX", 0x521F),
            toggle_layer: read("_QK_TOGGLE_LAYER", 0x5300),
            toggle_layer_max: read("_QK_TOGGLE_LAYER_MAX", 0x531F),
            one_shot_layer: read("_QK_ONE_SHOT_LAYER", 0x5400),
            one_shot_layer_max: read("_QK_ONE_SHOT_LAYER_MAX", 0x541F),
            one_shot_mod: read("_QK_ONE_SHOT_MOD", 0x5500),
            one_shot_mod_max: read("_QK_ONE_SHOT_MOD_MAX", 0x55FF),
            layer_tap_toggle: read("_QK_LAYER_TAP_TOGGLE", 0x5800),
            layer_tap_toggle_max: read("_QK_LAYER_TAP_TOGGLE_MAX", 0x581F),
            layer_mod_mask: read("_QK_LAYER_MOD_MASK", 0x0F),
            macro_base: read("_QK_MACRO", 0x5F12),
            macro_max: read("_QK_MACRO_MAX", 0x5F21),
            custom: read("_QK_KB", 0x5F80),
            custom_max: read("_QK_KB_MAX", 0x5F8F),
        };
        self.ranges.insert(map_name.to_string(), ranges);
    }

    pub fn map_name_for_protocol(&self, protocol: u8) -> &'static str {
        match protocol {
            13..=255 => "v13",
            12 => "v12",
            11 => "v11",
            10 => "v10",
            _ => "default",
        }
    }

    pub fn map_for_protocol(&self, protocol: u8) -> &BTreeMap<String, u16> {
        self.maps
            .get(self.map_name_for_protocol(protocol))
            .unwrap_or_else(|| {
                self.maps
                    .get("default")
                    .unwrap_or_else(|| self.maps.values().next().unwrap())
            })
    }

    pub fn reverse_for_protocol(&self, protocol: u8) -> &BTreeMap<u16, String> {
        self.reverse
            .get(self.map_name_for_protocol(protocol))
            .unwrap_or_else(|| {
                self.reverse
                    .get("default")
                    .unwrap_or_else(|| self.reverse.values().next().unwrap())
            })
    }

    pub fn ranges_for_protocol(&self, protocol: u8) -> QuantumRanges {
        self.ranges
            .get(self.map_name_for_protocol(protocol))
            .cloned()
            .unwrap_or_default()
    }

    pub fn value_for(&self, code: &str, protocol: u8) -> u16 {
        *self
            .map_for_protocol(protocol)
            .get(&code.trim().to_uppercase())
            .unwrap_or(&0)
    }

    pub fn code_for(&self, value: u16, protocol: u8) -> String {
        self.reverse_for_protocol(protocol)
            .get(&(value & 0xFFFF))
            .cloned()
            .unwrap_or_default()
    }

    pub fn item_for_code(&self, code: &str) -> Option<&KeycodeItem> {
        self.items_by_code.get(code)
    }

    pub fn item_for_value(&self, value: u16, protocol: u8) -> Option<&KeycodeItem> {
        let code = self.code_for(value, protocol);
        if code.is_empty() {
            None
        } else {
            self.item_for_code(&code)
        }
    }

    pub fn parse_expression(&self, expression: &str, protocol: u8) -> Option<u16> {
        let trimmed = expression.trim();
        if trimmed.is_empty() {
            return None;
        }
        let mapping = self.map_for_protocol(protocol);
        let upper = trimmed.to_uppercase();
        if let Some(value) = mapping.get(&upper) {
            return Some(*value);
        }

        let open_pos = upper.find('(')?;
        let close_pos = upper.rfind(')')?;
        if close_pos <= open_pos {
            return None;
        }
        let head = clean_token(&upper[..open_pos]);
        let inner = upper[open_pos + 1..close_pos].trim();
        let r = self.ranges_for_protocol(protocol);

        if matches!(head.as_str(), "MO" | "DF" | "TG" | "OSL" | "TT" | "TO") {
            let layer = parse_int(inner)?;
            if layer < 0 {
                return None;
            }
            let base = match head.as_str() {
                "MO" => r.momentary,
                "DF" => r.def_layer,
                "TG" => r.toggle_layer,
                "OSL" => r.one_shot_layer,
                "TT" => r.layer_tap_toggle,
                _ => r.to,
            };
            return Some((base | (layer as u16 & 0xFF)) & 0xFFFF);
        }

        if head == "OSM" {
            let mods = modifier_mask(inner)?;
            return Some((r.one_shot_mod | (mods & 0xFF)) & 0xFFFF);
        }

        if head == "LM" {
            let parts: Vec<&str> = inner.split(',').collect();
            if parts.len() != 2 {
                return None;
            }
            let layer = parse_int(parts[0])?;
            let mods = modifier_mask(parts[1])?;
            if layer < 0 {
                return None;
            }
            let mut shift = 0;
            let mask = r.layer_mod_mask;
            while (mask >> shift) > 1 {
                shift += 1;
            }
            return Some(
                (r.layer_mod | (((layer as u16) & 0xF) << shift) | (mods & mask)) & 0xFFFF,
            );
        }

        if head == "LT" || head == "MT" {
            let parts: Vec<&str> = inner.split(',').collect();
            if parts.len() != 2 {
                return None;
            }
            let keycode = self.parse_expression(parts[1], protocol)?;
            if head == "LT" {
                let layer = parse_int(parts[0])?;
                if layer < 0 {
                    return None;
                }
                return Some(
                    (r.layer_tap | (((layer as u16) & 0xF) << 8) | (keycode & 0xFF)) & 0xFFFF,
                );
            }
            let mods = modifier_mask(parts[0])?;
            return Some((r.mod_tap | ((mods & 0x1F) << 8) | (keycode & 0xFF)) & 0xFFFF);
        }

        if head == "CUSTOM" || head == "MACRO" {
            let index = parse_int(inner)?;
            if index < 0 {
                return None;
            }
            let index = index as u16;
            if head == "CUSTOM" {
                if r.custom_max < r.custom || r.custom.saturating_add(index) > r.custom_max {
                    return None;
                }
                return Some(r.custom.saturating_add(index));
            }
            if r.macro_max < r.macro_base || r.macro_base.saturating_add(index) > r.macro_max {
                return None;
            }
            return Some(r.macro_base.saturating_add(index));
        }

        let modifier = modifier_value(&head)?;
        let inner_value = self.parse_expression(inner, protocol)?;
        Some((modifier | inner_value) & 0xFFFF)
    }

    pub fn advanced_expression(&self, value: u16, protocol: u8) -> String {
        let r = self.ranges_for_protocol(protocol);
        let reverse = self.reverse_for_protocol(protocol);
        let ranges = [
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
            (r.macro_base, r.macro_max, "MACRO"),
        ];
        let mut range_name = "";
        let mut range_low = 0u16;
        for (low, high, name) in ranges {
            if high >= low && low <= value && value <= high {
                range_name = name;
                range_low = low;
            }
        }
        if range_name.is_empty() {
            return String::new();
        }
        let remainder = value - range_low;
        let keycode_name = |v: u16| {
            reverse
                .get(&v)
                .cloned()
                .unwrap_or_else(|| "KC_NO".to_string())
        };

        match range_name {
            "MODS" => {
                let contained = keycode_name(value & 0x00FF);
                let mod_value = value & 0x1F00;
                let combos = [
                    ("HYPR", 0x0F00),
                    ("MEH", 0x0700),
                    ("LCAG", 0x0D00),
                    ("LAG", 0x0C00),
                    ("LCA", 0x0500),
                    ("LSA", 0x0600),
                    ("SAGR", 0x1600),
                    ("RCS", 0x1300),
                    ("RSG", 0x1A00),
                    ("RAG", 0x1C00),
                    ("SGUI", 0x0A00),
                ];
                for (name, combo) in combos {
                    if mod_value == combo {
                        return format!("{name}({contained})");
                    }
                }
                let simple = [
                    ("LCTL", 0x0100),
                    ("LSFT", 0x0200),
                    ("LALT", 0x0400),
                    ("LGUI", 0x0800),
                    ("RCTL", 0x1100),
                    ("RSFT", 0x1200),
                    ("RALT", 0x1400),
                    ("RGUI", 0x1800),
                ];
                let names: Vec<&str> = simple
                    .iter()
                    .filter(|(_, m)| (mod_value & m) == *m)
                    .map(|(name, _)| *name)
                    .collect();
                if names.is_empty() {
                    return "KC_NO".to_string();
                }
                let mut out = names[0].to_string();
                for name in &names[1..] {
                    out.push('(');
                    out.push_str(name);
                }
                out.push('(');
                out.push_str(&contained);
                out.push(')');
                for _ in &names[1..] {
                    out.push(')');
                }
                out
            }
            "MT" => format!(
                "MT({}, {})",
                mask_to_string((remainder >> 8) & 0x1F),
                keycode_name(remainder & 0xFF)
            ),
            "LT" => format!("LT({}, {})", remainder >> 8, keycode_name(remainder & 0xFF)),
            "LM" => {
                let mut shift = 0;
                let mask = r.layer_mod_mask;
                while (mask >> shift) > 1 {
                    shift += 1;
                }
                format!(
                    "LM({}, {})",
                    remainder >> shift,
                    mask_to_string(remainder & mask)
                )
            }
            "OSM" => format!("OSM({})", mask_to_string(remainder & 0xFF)),
            _ => format!("{range_name}({remainder})"),
        }
    }

    pub fn label(
        &self,
        value: u16,
        protocol: u8,
        custom_names: Option<&[String]>,
        macro_names: Option<&[String]>,
    ) -> String {
        let r = self.ranges_for_protocol(protocol);
        if r.custom_max >= r.custom && r.custom <= value && value <= r.custom_max {
            let index = (value - r.custom) as usize;
            if let Some(name) = custom_names.and_then(|names| names.get(index)) {
                if !name.is_empty() {
                    return name.clone();
                }
            }
            return format!("USER({index})");
        }
        if r.macro_max >= r.macro_base && r.macro_base <= value && value <= r.macro_max {
            let index = (value - r.macro_base) as usize;
            if macro_names.and_then(|names| names.get(index)).is_some() {
                return format!("M{index}");
            }
            return format!("MACRO({index})");
        }
        if let Some(item) = self.item_for_value(value, protocol) {
            if !item.name.is_empty() {
                return item.name.clone();
            }
            if !item.title.is_empty() {
                return item.title.clone();
            }
            return item.code.clone();
        }
        let advanced = self.advanced_expression(value, protocol);
        if !advanced.is_empty() {
            return advanced;
        }
        format!("0x{value:04X}")
    }

    pub fn code_label(&self, code: &str) -> String {
        if let Some(item) = self.item_for_code(code) {
            if !item.name.is_empty() {
                return item.name.clone();
            }
            if !item.title.is_empty() {
                return item.title.clone();
            }
        }
        code.to_string()
    }

    pub fn code_short_label(&self, code: &str) -> String {
        if let Some(item) = self.item_for_code(code) {
            if !item.keys.is_empty() {
                return item.keys.clone();
            }
            if !item.name.is_empty() {
                return item.name.clone();
            }
        }
        code.to_string()
    }
}
