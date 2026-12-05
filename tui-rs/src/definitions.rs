// QQVia TUI - VIA keyboard definitions and KLE parsing
// Copyright (C) 2026 QQVia contributors
// SPDX-License-Identifier: MIT

use std::collections::{BTreeMap, HashMap, HashSet};
use std::fs;
use std::path::{Path, PathBuf};

use serde_json::Value;

pub const ALPHA: &str = "alpha";
pub const MOD: &str = "mod";
pub const ACCENT: &str = "accent";

const ALIGNMENT: [[i32; 12]; 8] = [
    [0, 6, 2, 8, 9, 11, 3, 5, 1, 4, 7, 10],
    [1, 7, -1, -1, 9, 11, 4, -1, -1, -1, -1, 10],
    [3, -1, 5, -1, 9, 11, -1, -1, 4, -1, -1, 10],
    [4, -1, -1, -1, 9, 11, -1, -1, -1, -1, -1, 10],
    [0, 6, 2, 8, 10, -1, 3, 5, 1, 4, 7, -1],
    [1, 7, -1, -1, 10, -1, 4, -1, -1, -1, -1, -1],
    [3, -1, 5, -1, 10, -1, -1, -1, 4, -1, -1, -1],
    [4, -1, -1, -1, 10, -1, -1, -1, -1, -1, -1, -1],
];

fn normalize_labels(text: &str, alignment: i32) -> [String; 12] {
    let alignment = alignment.clamp(0, 7) as usize;
    let mut out: [String; 12] = Default::default();
    for (index, value) in text.split('\n').take(12).enumerate() {
        let destination = ALIGNMENT[alignment][index];
        if destination >= 0 {
            out[destination as usize] = value.trim().to_string();
        }
    }
    out
}

fn parse_pair(text: &str) -> Option<(i32, i32)> {
    if text.trim().is_empty() {
        return None;
    }
    let normalized = text.replace('\u{ff0c}', ",");
    let parts: Vec<&str> = normalized.split(',').collect();
    if parts.len() != 2 {
        return None;
    }
    let first = parts[0].trim().parse::<i32>().ok()?;
    let second = parts[1].trim().parse::<i32>().ok()?;
    Some((first, second))
}

fn rotate_point(px: f64, py: f64, rx: f64, ry: f64, angle: f64) -> (f64, f64) {
    if angle == 0.0 {
        return (px, py);
    }
    let radians = angle.to_radians();
    let cos_a = radians.cos();
    let sin_a = radians.sin();
    let dx = px - rx;
    let dy = py - ry;
    (rx + cos_a * dx - sin_a * dy, ry + sin_a * dx + cos_a * dy)
}

#[derive(Clone, Debug)]
pub struct LayoutKey {
    pub x: f64,
    pub y: f64,
    pub w: f64,
    pub h: f64,
    pub x2: f64,
    pub y2: f64,
    pub w2: f64,
    pub h2: f64,
    pub r: f64,
    pub rx: f64,
    pub ry: f64,
    pub decal: bool,
    pub row: i32,
    pub col: i32,
    pub group: i32,
    pub option: i32,
    pub encoder: i32,
    pub led: i32,
    pub color: String,
}

impl Default for LayoutKey {
    fn default() -> Self {
        Self {
            x: 0.0,
            y: 0.0,
            w: 1.0,
            h: 1.0,
            x2: 0.0,
            y2: 0.0,
            w2: 0.0,
            h2: 0.0,
            r: 0.0,
            rx: 0.0,
            ry: 0.0,
            decal: false,
            row: -1,
            col: -1,
            group: -1,
            option: 0,
            encoder: -1,
            led: -1,
            color: ALPHA.to_string(),
        }
    }
}

impl LayoutKey {
    pub fn is_matrix_key(&self) -> bool {
        self.row >= 0 && self.col >= 0
    }

    pub fn is_encoder(&self) -> bool {
        self.encoder >= 0
    }

    pub fn rects(&self) -> Vec<(f64, f64, f64, f64)> {
        let mut result = vec![(self.x, self.y, self.w, self.h)];
        if self.w2 > 0.001 || self.h2 > 0.001 {
            result.push((
                self.x + self.x2,
                self.y + self.y2,
                if self.w2 > 0.001 { self.w2 } else { self.w },
                if self.h2 > 0.001 { self.h2 } else { self.h },
            ));
        }
        result
    }

    pub fn bounds(&self) -> (f64, f64, f64, f64) {
        let mut min_x = f64::INFINITY;
        let mut min_y = f64::INFINITY;
        let mut max_x = f64::NEG_INFINITY;
        let mut max_y = f64::NEG_INFINITY;
        for (x, y, w, h) in self.rects() {
            for (px, py) in [(x, y), (x + w, y), (x, y + h), (x + w, y + h)] {
                let (rx, ry) = rotate_point(px, py, self.rx, self.ry, self.r);
                min_x = min_x.min(rx);
                min_y = min_y.min(ry);
                max_x = max_x.max(rx);
                max_y = max_y.max(ry);
            }
        }
        (min_x, min_y, max_x, max_y)
    }

    pub fn center(&self) -> (f64, f64) {
        let (min_x, min_y, max_x, max_y) = self.bounds();
        ((min_x + max_x) * 0.5, (min_y + max_y) * 0.5)
    }
}

#[derive(Clone, Debug, Default)]
pub struct Layout {
    pub keys: Vec<LayoutKey>,
    pub option_keys: BTreeMap<i32, BTreeMap<i32, Vec<LayoutKey>>>,
    pub min_x: f64,
    pub min_y: f64,
    pub width: f64,
    pub height: f64,
}

impl Layout {
    pub fn visible_keys(&self, selected: &HashMap<usize, usize>) -> Vec<&LayoutKey> {
        let mut out: Vec<&LayoutKey> = self.keys.iter().collect();
        for (group, options) in &self.option_keys {
            let mut choice = *selected.get(&(*group as usize)).unwrap_or(&0) as i32;
            if !options.contains_key(&choice) {
                choice = 0;
            }
            if let Some(keys) = options.get(&choice) {
                out.extend(keys.iter());
            }
        }
        out
    }

    pub fn max_group(&self) -> i32 {
        self.option_keys.keys().copied().max().unwrap_or(-1)
    }

    /// Matrix positions that the layout currently maps to physical keys.
    /// Unused positions can still hold stale values in firmware keymaps, so
    /// the matrix tester must not label them.
    pub fn visible_matrix_positions(
        &self,
        selected: &HashMap<usize, usize>,
    ) -> HashSet<(i32, i32)> {
        self.visible_keys(selected)
            .into_iter()
            .filter(|key| key.is_matrix_key())
            .map(|key| (key.row, key.col))
            .collect()
    }
}

#[derive(Clone, Debug, Default)]
pub struct Definition {
    pub path: String,
    pub name: String,
    pub error: String,
    pub vendor_id: u16,
    pub product_id: u16,
    pub rows: usize,
    pub cols: usize,
    pub valid: bool,
    pub keymap_kle: Vec<Value>,
    pub raw_menus: Vec<Value>,
    pub custom_keycodes: Vec<Value>,
    pub keycode_modules: Vec<String>,
    pub layout_label_text: Vec<String>,
    pub layout_labels: Vec<Vec<String>>,
    pub layout: Layout,
}

impl Definition {
    pub fn custom_keycode_name(&self, index: usize) -> String {
        if let Some(item) = self.custom_keycodes.get(index).and_then(|v| v.as_object()) {
            if let Some(short) = item.get("shortName").and_then(|v| v.as_str()) {
                if !short.is_empty() {
                    return short.to_string();
                }
            }
            if let Some(name) = item.get("name").and_then(|v| v.as_str()) {
                if !name.is_empty() {
                    return name.to_string();
                }
            }
        }
        format!("CUSTOM({index})")
    }

    pub fn custom_keycode_names(&self) -> Vec<String> {
        (0..self.custom_keycodes.len())
            .map(|i| self.custom_keycode_name(i))
            .collect()
    }

    pub fn encoder_count(&self) -> usize {
        let mut maximum: i32 = -1;
        let mut consider = |key: &LayoutKey| {
            if key.encoder >= 0 {
                maximum = maximum.max(key.encoder);
            }
        };
        for key in &self.layout.keys {
            consider(key);
        }
        for options in self.layout.option_keys.values() {
            for keys in options.values() {
                for key in keys {
                    consider(key);
                }
            }
        }
        (maximum + 1).max(0) as usize
    }
}

pub fn parse_id_number(value: Option<&Value>) -> (u16, bool) {
    let Some(value) = value else {
        return (0, false);
    };
    match value {
        Value::Null => (0, false),
        Value::Bool(_) => (0, false),
        Value::Number(number) => ((number.as_i64().unwrap_or(0) & 0xFFFF) as u16, true),
        Value::String(text) => {
            let text = text.trim();
            if text.is_empty() {
                return (0, false);
            }
            let parsed =
                if let Some(hex) = text.strip_prefix("0x").or_else(|| text.strip_prefix("0X")) {
                    u32::from_str_radix(hex, 16).ok()
                } else if text
                    .chars()
                    .any(|c| c.is_ascii_hexdigit() && !c.is_ascii_digit())
                {
                    u32::from_str_radix(text, 16).ok()
                } else {
                    text.parse::<u32>().ok()
                };
            match parsed {
                Some(number) => ((number & 0xFFFF) as u16, true),
                None => (0, false),
            }
        }
        _ => (0, false),
    }
}

fn number_field(value: &Value, name: &str) -> Option<f64> {
    value
        .get(name)
        .and_then(|v| if v.is_boolean() { None } else { v.as_f64() })
}

#[derive(Clone)]
struct State {
    x: f64,
    y: f64,
    rotation_x: f64,
    rotation_y: f64,
    w: f64,
    h: f64,
    r: f64,
    rx: f64,
    ry: f64,
    x2: f64,
    y2: f64,
    w2: f64,
    h2: f64,
    decal: bool,
    color: String,
    text_color: String,
}

impl Default for State {
    fn default() -> Self {
        Self {
            x: 0.0,
            y: 0.0,
            rotation_x: 0.0,
            rotation_y: 0.0,
            w: 1.0,
            h: 1.0,
            r: 0.0,
            rx: 0.0,
            ry: 0.0,
            x2: 0.0,
            y2: 0.0,
            w2: 0.0,
            h2: 0.0,
            decal: false,
            color: "#cccccc".to_string(),
            text_color: "#000000".to_string(),
        }
    }
}

pub fn parse_via_layout(kle: &[Value]) -> Result<Layout, String> {
    let mut raw: Vec<(LayoutKey, String)> = Vec::new();
    let mut color_counts: HashMap<String, usize> = HashMap::new();
    let mut current = State::default();
    let mut cluster = [0.0f64, 0.0f64];
    let mut align = 4i32;

    fn process_value(
        value: &Value,
        current: &mut State,
        cluster: &mut [f64; 2],
        align: &mut i32,
        raw: &mut Vec<(LayoutKey, String)>,
        color_counts: &mut HashMap<String, usize>,
    ) {
        if let Some(list) = value.as_array() {
            for nested in list {
                process_value(nested, current, cluster, align, raw, color_counts);
            }
            return;
        }
        if let Some(obj) = value.as_object() {
            let number = |name: &str| number_field(value, name);
            if let Some(origin) = number("rx") {
                cluster[0] = origin;
                current.rotation_x = origin;
                current.rx = origin;
                current.x = cluster[0];
                current.y = cluster[1];
            }
            if let Some(origin) = number("ry") {
                cluster[1] = origin;
                current.rotation_y = origin;
                current.ry = origin;
                current.x = cluster[0];
                current.y = cluster[1];
            }
            if let Some(delta) = number("x") {
                current.x += delta;
            }
            if let Some(delta) = number("y") {
                current.y += delta;
            }
            if let Some(value) = number("w") {
                current.w = value;
            }
            if let Some(value) = number("h") {
                current.h = value;
            }
            if let Some(value) = number("r") {
                current.r = value;
            }
            if let Some(value) = number("x2") {
                current.x2 = value;
            }
            if let Some(value) = number("y2") {
                current.y2 = value;
            }
            if let Some(value) = number("w2") {
                current.w2 = value;
            }
            if let Some(value) = number("h2") {
                current.h2 = value;
            }
            if let Some(decal) = obj.get("d").and_then(|v| v.as_bool()) {
                current.decal = decal;
            }
            if let Some(alignment) = number("a") {
                *align = alignment as i32;
            }
            if let Some(color) = obj.get("c").and_then(|v| v.as_str()) {
                current.color = color.to_string();
            }
            if let Some(color) = obj.get("t").and_then(|v| v.as_str()) {
                current.text_color = color.to_string();
            }
            return;
        }
        let Some(text) = value.as_str() else { return };
        let labels = normalize_labels(text, *align);
        let row_col_text = &labels[0];
        let group_text = &labels[8];
        let encoder_text = &labels[4];
        let led_text = &labels[6];

        let mut key = LayoutKey {
            x: current.x,
            y: current.y,
            w: current.w,
            h: current.h,
            r: current.r,
            rx: current.rx,
            ry: current.ry,
            x2: current.x2,
            y2: current.y2,
            w2: current.w2,
            h2: current.h2,
            decal: current.decal,
            ..Default::default()
        };

        if encoder_text.to_lowercase().starts_with('e') {
            if let Ok(index) = encoder_text[1..].parse::<i32>() {
                key.encoder = index;
            }
        }
        if led_text.to_lowercase().starts_with('l') {
            if let Ok(index) = led_text[1..].parse::<i32>() {
                key.led = index;
            }
        }
        if let Some((group, option)) = parse_pair(group_text) {
            key.group = group;
            key.option = option;
        }
        if key.decal || (key.encoder >= 0 && row_col_text.is_empty()) {
            key.row = -1;
            key.col = -1;
        } else if let Some((row, col)) = parse_pair(row_col_text) {
            key.row = row;
            key.col = col;
        } else {
            key.row = -1;
            key.col = -1;
        }

        let color_key = format!("{}:{}", current.color, current.text_color);
        *color_counts.entry(color_key.clone()).or_insert(0) += 1;
        raw.push((key, color_key));

        current.x += current.w;
        current.w = 1.0;
        current.h = 1.0;
        current.x2 = 0.0;
        current.y2 = 0.0;
        current.w2 = 0.0;
        current.h2 = 0.0;
        current.decal = false;
    }

    for row in kle {
        let Some(values) = row.as_array() else {
            continue;
        };
        for value in values {
            process_value(
                value,
                &mut current,
                &mut cluster,
                &mut align,
                &mut raw,
                &mut color_counts,
            );
        }
        current.y += 1.0;
        current.x = current.rotation_x;
    }

    if raw.is_empty() {
        return Err("The definition has an empty keymap.".to_string());
    }

    let mut sorted_colors: Vec<(String, usize)> = color_counts.into_iter().collect();
    sorted_colors.sort_by(|a, b| b.1.cmp(&a.1).then_with(|| a.0.cmp(&b.0)));
    let mut color_map: HashMap<String, String> = HashMap::new();
    if let Some((key, _)) = sorted_colors.first() {
        color_map.insert(key.clone(), ALPHA.to_string());
    }
    if let Some((key, _)) = sorted_colors.get(1) {
        color_map.insert(key.clone(), MOD.to_string());
    }
    if let Some((key, _)) = sorted_colors.get(2) {
        color_map.insert(key.clone(), ACCENT.to_string());
    }

    let mut flat: Vec<LayoutKey> = Vec::new();
    for (mut key, color_key) in raw {
        key.color = color_map
            .get(&color_key)
            .cloned()
            .unwrap_or_else(|| ALPHA.to_string());
        flat.push(key);
    }

    let mut base: Vec<LayoutKey> = Vec::new();
    let mut groups: BTreeMap<i32, BTreeMap<i32, Vec<LayoutKey>>> = BTreeMap::new();
    for key in &flat {
        if key.group >= 0 {
            groups
                .entry(key.group)
                .or_default()
                .entry(key.option)
                .or_default()
                .push(key.clone());
        } else {
            base.push(key.clone());
        }
    }

    let mut defaults: Vec<&LayoutKey> = base.iter().filter(|k| !k.decal).collect();
    for group in groups.values() {
        if let Some(keys) = group.get(&0) {
            defaults.extend(keys.iter().filter(|k| !k.decal));
        }
    }
    if defaults.is_empty() {
        defaults = flat.iter().collect();
    }
    let mut min_x = f64::INFINITY;
    let mut min_y = f64::INFINITY;
    let mut max_x = f64::NEG_INFINITY;
    let mut max_y = f64::NEG_INFINITY;
    for key in &defaults {
        let (kx, ky, kx2, ky2) = key.bounds();
        min_x = min_x.min(kx);
        min_y = min_y.min(ky);
        max_x = max_x.max(kx2);
        max_y = max_y.max(ky2);
    }

    drop(defaults);
    let mut layout = Layout {
        min_x,
        min_y,
        width: (max_x - min_x).max(0.1),
        height: (max_y - min_y).max(0.1),
        ..Default::default()
    };

    for mut key in base {
        key.x -= min_x;
        key.y -= min_y;
        key.rx -= min_x;
        key.ry -= min_y;
        layout.keys.push(key);
    }

    fn pivot_point(key: &LayoutKey) -> (f64, f64) {
        let second_rect = if key.y2 == 0.0 {
            key.x > key.x + key.x2
        } else {
            key.y2 < 0.0
        };
        if second_rect {
            (key.x + key.x2, key.y + key.y2)
        } else {
            (key.x, key.y)
        }
    }

    fn find_pivot(keys: &[LayoutKey]) -> Option<&LayoutKey> {
        if keys.is_empty() {
            return None;
        }
        let mut best = &keys[0];
        for key in keys {
            if key.y < best.y || ((key.y + 1.0 - (best.y + 1.0)).abs() < 1e-9 && key.x < best.x) {
                best = key;
            }
        }
        Some(best)
    }

    for (group_index, options) in groups {
        let zero = options.get(&0).map(|v| v.as_slice()).unwrap_or(&[]);
        let zero_pivot = find_pivot(zero);
        if zero_pivot.is_none() {
            for (option_index, keys) in options {
                let mut normalized = Vec::with_capacity(keys.len());
                for mut key in keys {
                    key.x -= min_x;
                    key.y -= min_y;
                    key.rx -= min_x;
                    key.ry -= min_y;
                    normalized.push(key);
                }
                layout
                    .option_keys
                    .entry(group_index)
                    .or_default()
                    .insert(option_index, normalized);
            }
            continue;
        }
        let zero_point = pivot_point(zero_pivot.unwrap());
        for (option_index, keys) in options {
            let pivot = find_pivot(&keys);
            let (mut delta_x, mut delta_y) = (0.0, 0.0);
            if let Some(pivot) = pivot {
                let point = pivot_point(pivot);
                delta_x = point.0 - zero_point.0;
                delta_y = point.1 - zero_point.1;
            }
            let mut normalized = Vec::with_capacity(keys.len());
            for mut key in keys {
                key.x -= delta_x + min_x;
                key.y -= delta_y + min_y;
                key.rx -= min_x;
                key.ry -= min_y;
                normalized.push(key);
            }
            layout
                .option_keys
                .entry(group_index)
                .or_default()
                .insert(option_index, normalized);
        }
    }

    Ok(layout)
}

pub fn load_builtin_menus(path: &Path) -> HashMap<String, Value> {
    match fs::read_to_string(path) {
        Ok(text) => match serde_json::from_str::<Value>(&text) {
            Ok(Value::Object(map)) => map.into_iter().collect(),
            _ => HashMap::new(),
        },
        Err(_) => HashMap::new(),
    }
}

pub fn definition_from_json(
    obj: &Value,
    source: &str,
    builtin_menus: &HashMap<String, Value>,
) -> Definition {
    let mut definition = Definition {
        path: source.to_string(),
        ..Default::default()
    };
    let Some(root) = obj.as_object() else {
        definition.error = format!("JSON error in {source}: not an object");
        return definition;
    };

    definition.name = match root.get("name") {
        Some(Value::String(name)) => name.clone(),
        Some(Value::Object(name)) => name
            .get("options")
            .and_then(|v| v.as_array())
            .and_then(|options| options.first())
            .map(|v| v.as_str().unwrap_or("Unnamed keyboard").to_string())
            .unwrap_or_else(|| "Unnamed keyboard".to_string()),
        _ => "Unnamed keyboard".to_string(),
    };

    let (vendor_id, ok_vid) = parse_id_number(root.get("vendorId"));
    let (product_id, ok_pid) = parse_id_number(root.get("productId"));
    definition.vendor_id = vendor_id;
    definition.product_id = product_id;

    if let Some(matrix) = root.get("matrix").and_then(|v| v.as_object()) {
        definition.rows = matrix.get("rows").and_then(|v| v.as_u64()).unwrap_or(0) as usize;
        definition.cols = matrix.get("cols").and_then(|v| v.as_u64()).unwrap_or(0) as usize;
    }

    if !ok_vid || !ok_pid || definition.rows == 0 || definition.cols == 0 {
        definition.error = "Missing vendorId, productId or matrix dimensions.".to_string();
        return definition;
    }

    let layouts = root
        .get("layouts")
        .and_then(|v| v.as_object())
        .cloned()
        .unwrap_or_default();
    definition.keymap_kle = layouts
        .get("keymap")
        .and_then(|v| v.as_array())
        .cloned()
        .unwrap_or_default();
    if definition.keymap_kle.is_empty() {
        definition.error = "The definition has no layouts.keymap.".to_string();
        return definition;
    }

    if let Some(label_values) = layouts.get("labels").and_then(|v| v.as_array()) {
        for label_value in label_values {
            let choices: Vec<String> = match label_value {
                Value::String(text) => vec![text.clone(), "Off".to_string(), "On".to_string()],
                Value::Array(values) => values
                    .iter()
                    .map(|value| match value {
                        Value::String(text) => text.clone(),
                        _ => value.to_string(),
                    })
                    .collect(),
                _ => Vec::new(),
            };
            if !choices.is_empty() {
                definition.layout_label_text.push(choices[0].clone());
                definition.layout_labels.push(choices);
            }
        }
    }

    if let Some(menus) = root.get("menus").and_then(|v| v.as_array()) {
        for menu_value in menus {
            match menu_value {
                Value::String(name) => {
                    if let Some(builtin) = builtin_menus.get(name) {
                        match builtin {
                            Value::Array(values) => {
                                definition
                                    .raw_menus
                                    .extend(values.iter().filter(|v| v.is_object()).cloned());
                            }
                            Value::Object(_) => definition.raw_menus.push(builtin.clone()),
                            _ => {}
                        }
                    }
                }
                Value::Object(_) => definition.raw_menus.push(menu_value.clone()),
                _ => {}
            }
        }
    }
    if definition.raw_menus.is_empty() {
        if let Some(lighting) = root.get("lighting").and_then(|v| v.as_str()) {
            if !lighting.is_empty() && lighting != "none" {
                if let Some(builtin) = builtin_menus.get(lighting) {
                    match builtin {
                        Value::Array(values) => definition
                            .raw_menus
                            .extend(values.iter().filter(|v| v.is_object()).cloned()),
                        Value::Object(_) => definition.raw_menus.push(builtin.clone()),
                        _ => {}
                    }
                }
            }
        }
    }

    if let Some(custom) = root.get("customKeycodes").and_then(|v| v.as_array()) {
        definition.custom_keycodes = custom.iter().filter(|v| v.is_object()).cloned().collect();
    }
    if let Some(modules) = root.get("keycodes").and_then(|v| v.as_array()) {
        definition.keycode_modules = modules
            .iter()
            .filter_map(|v| v.as_str().map(|s| s.to_string()))
            .collect();
    }

    match parse_via_layout(&definition.keymap_kle) {
        Ok(layout) => {
            definition.layout = layout;
            definition.valid = true;
            definition.error.clear();
        }
        Err(error) => definition.error = error,
    }
    definition
}

pub fn definition_from_file(path: &Path, builtin_menus: &HashMap<String, Value>) -> Definition {
    let text = match fs::read_to_string(path) {
        Ok(text) => text,
        Err(error) => {
            return Definition {
                path: path.display().to_string(),
                error: format!("Cannot open {}: {error}", path.display()),
                ..Default::default()
            };
        }
    };
    match serde_json::from_str::<Value>(&text) {
        Ok(value) => definition_from_json(&value, &path.display().to_string(), builtin_menus),
        Err(error) => Definition {
            path: path.display().to_string(),
            error: format!("JSON error in {}: {error}", path.display()),
            ..Default::default()
        },
    }
}

#[derive(Default)]
pub struct DefinitionIndex {
    pub index_path: PathBuf,
    pub definitions_root: PathBuf,
    pub entries: Vec<Value>,
    pub by_id: HashMap<(u16, u16), String>,
    loaded: bool,
}

impl DefinitionIndex {
    pub fn new(index_path: PathBuf, definitions_root: PathBuf) -> Self {
        Self {
            index_path,
            definitions_root,
            ..Default::default()
        }
    }

    pub fn load(&mut self) -> &mut Self {
        if self.loaded {
            return self;
        }
        if let Ok(text) = fs::read_to_string(&self.index_path) {
            if let Ok(value) = serde_json::from_str::<Value>(&text) {
                if let Some(entries) = value.get("definitions").and_then(|v| v.as_array()) {
                    self.entries = entries.iter().filter(|v| v.is_object()).cloned().collect();
                }
            }
        }
        for entry in &self.entries {
            let Some(obj) = entry.as_object() else {
                continue;
            };
            let vid = obj.get("vid").and_then(|v| v.as_u64()).unwrap_or(0) as u16;
            let pid = obj.get("pid").and_then(|v| v.as_u64()).unwrap_or(0) as u16;
            let path = obj.get("path").and_then(|v| v.as_str()).unwrap_or("");
            if !path.is_empty() {
                self.by_id
                    .entry((vid, pid))
                    .or_insert_with(|| path.to_string());
            }
        }
        self.loaded = true;
        self
    }

    pub fn loaded(&self) -> bool {
        self.loaded
    }

    pub fn path_for(&mut self, vendor_id: u16, product_id: u16) -> Option<PathBuf> {
        self.load();
        self.by_id
            .get(&(vendor_id & 0xFFFF, product_id & 0xFFFF))
            .map(|relative| self.definitions_root.join(relative))
    }

    pub fn search(&mut self, text: &str, limit: usize) -> Vec<Value> {
        self.load();
        let query = text.trim().to_lowercase();
        if query.is_empty() {
            return self.entries.iter().take(limit).cloned().collect();
        }
        let mut matches = Vec::new();
        for entry in &self.entries {
            let name = entry
                .get("name")
                .and_then(|v| v.as_str())
                .unwrap_or("")
                .to_lowercase();
            if name.contains(&query) {
                matches.push(entry.clone());
                if matches.len() >= limit {
                    break;
                }
            }
        }
        matches
    }
}
