// QQVia TUI - small shared model types
// Copyright (C) 2026 QQVia contributors
// SPDX-License-Identifier: MIT

use serde_json::Value;

#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct Selection {
    pub kind: String,
    pub row: i32,
    pub col: i32,
    pub encoder: i32,
    pub direction: usize,
}

impl Selection {
    pub fn key(row: i32, col: i32) -> Self {
        Self {
            kind: "key".to_string(),
            row,
            col,
            encoder: -1,
            direction: 0,
        }
    }

    pub fn encoder(index: i32) -> Self {
        Self {
            kind: "encoder".to_string(),
            row: -1,
            col: -1,
            encoder: index,
            direction: 0,
        }
    }
}

#[derive(Clone, Debug)]
pub struct MenuControl {
    pub label: String,
    pub kind: String,
    pub ident: String,
    pub channel: i32,
    pub value_id: i32,
    pub options: Vec<Value>,
    pub show_if: String,
    pub depth: usize,
}

impl MenuControl {
    pub fn key(&self) -> String {
        format!(
            "{}:{}:{}:{}:{}",
            self.kind, self.channel, self.value_id, self.ident, self.label
        )
    }

    pub fn expected(&self) -> usize {
        if self.kind == "color" || self.kind == "keycode" {
            return 2;
        }
        if self.kind == "range" && self.options.len() > 1 {
            if option_int(&self.options[1]).unwrap_or(0) > 255 {
                return 2;
            }
        }
        if self.kind == "dropdown" {
            let mut values = Vec::new();
            for option in &self.options {
                if let Some(values_array) = option.as_array() {
                    if values_array.len() > 1 {
                        if let Some(value) = option_int(&values_array[1]) {
                            values.push(value);
                        }
                    }
                }
            }
            if values.iter().any(|value| *value > 255) {
                return 2;
            }
        }
        1
    }
}

pub fn option_int(value: &Value) -> Option<i64> {
    match value {
        Value::Number(number) => number
            .as_i64()
            .or_else(|| number.as_f64().map(|v| v as i64)),
        Value::String(text) => text.trim().parse::<i64>().ok(),
        _ => None,
    }
}

#[derive(Clone, Debug)]
pub enum PickTarget {
    Keymap { layer: usize, selection: Selection },
    MacroInsert { slot: usize },
    Lighting { control: MenuControl },
}

#[derive(Clone, Debug)]
pub enum PromptAction {
    SaveLayout,
    LoadLayout,
    ImportDefinition,
    AdvancedPick(PickTarget),
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum ConfirmAction {
    ResetKeymap,
    ResetEeprom,
    Bootloader,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub enum StatusLevel {
    Info,
    Ok,
    Warn,
    Bad,
}

impl StatusLevel {
    pub fn as_str(&self) -> &'static str {
        match self {
            StatusLevel::Info => "info",
            StatusLevel::Ok => "ok",
            StatusLevel::Warn => "warn",
            StatusLevel::Bad => "bad",
        }
    }
}
