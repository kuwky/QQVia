// QQVia TUI - shared helpers
// Copyright (C) 2026 QQVia contributors
// SPDX-License-Identifier: MIT

use std::collections::HashMap;

use crate::definitions::Definition;

pub fn bit_size_for_choices(count: usize) -> u32 {
    let mut bits = 1;
    while (1usize << bits) < count.max(1) {
        bits += 1;
    }
    bits as u32
}

pub fn layout_choice_count(definition: &Definition, group: usize) -> usize {
    definition
        .layout_labels
        .get(group)
        .map(|labels| labels.len().saturating_sub(1))
        .unwrap_or(0)
}

pub fn layout_group_count(definition: &Definition) -> usize {
    definition.layout_labels.len()
}

pub fn pack_layout_options(definition: &Definition, options: &HashMap<usize, usize>) -> u32 {
    let mut packed: u32 = 0;
    for group in 0..layout_group_count(definition) {
        let choices = layout_choice_count(definition, group);
        if choices == 0 {
            continue;
        }
        let bits = bit_size_for_choices(choices);
        let choice = (*options.get(&group).unwrap_or(&0)).min(choices - 1);
        packed = ((packed << bits) | choice as u32) & 0xFFFF_FFFF;
    }
    packed
}

pub fn unpack_layout_options(definition: &Definition, mut packed: u32) -> HashMap<usize, usize> {
    let mut options = HashMap::new();
    for group in (0..layout_group_count(definition)).rev() {
        let choices = layout_choice_count(definition, group);
        if choices == 0 {
            continue;
        }
        let bits = bit_size_for_choices(choices);
        let mask = (1u32 << bits) - 1;
        options.insert(group, (packed & mask) as usize);
        packed >>= bits;
    }
    options
}

#[derive(Default)]
struct ExprParser {
    chars: Vec<char>,
    pos: usize,
    values: HashMap<String, i64>,
    failed: bool,
}

impl ExprParser {
    fn new(text: &str, values: &HashMap<String, i64>) -> Self {
        Self {
            chars: text.chars().collect(),
            pos: 0,
            values: values.clone(),
            failed: false,
        }
    }

    fn evaluate(&mut self) -> (bool, bool) {
        self.pos = 0;
        self.failed = false;
        let value = self.parse_or();
        self.skip_space();
        let good = !self.failed && self.pos >= self.chars.len();
        (good && value != 0, good)
    }

    fn skip_space(&mut self) {
        while self.pos < self.chars.len() && self.chars[self.pos].is_whitespace() {
            self.pos += 1;
        }
    }

    fn consume(&mut self, token: &str) -> bool {
        self.skip_space();
        let token: Vec<char> = token.chars().collect();
        if self.pos + token.len() <= self.chars.len()
            && self.chars[self.pos..self.pos + token.len()] == token[..]
        {
            self.pos += token.len();
            true
        } else {
            false
        }
    }

    fn parse_or(&mut self) -> i64 {
        let mut value = self.parse_and();
        loop {
            self.skip_space();
            if self.consume("||") {
                let right = self.parse_and();
                value = if value != 0 || right != 0 { 1 } else { 0 };
            } else {
                break;
            }
        }
        value
    }

    fn parse_and(&mut self) -> i64 {
        let mut value = self.parse_compare();
        loop {
            self.skip_space();
            if self.consume("&&") {
                let right = self.parse_compare();
                value = if value != 0 && right != 0 { 1 } else { 0 };
            } else {
                break;
            }
        }
        value
    }

    fn parse_compare(&mut self) -> i64 {
        let left = self.parse_unary();
        self.skip_space();
        for op in ["==", "!=", ">=", "<=", ">", "<"] {
            if self.consume(op) {
                let right = self.parse_unary();
                return match op {
                    "==" => (left == right) as i64,
                    "!=" => (left != right) as i64,
                    ">=" => (left >= right) as i64,
                    "<=" => (left <= right) as i64,
                    ">" => (left > right) as i64,
                    _ => (left < right) as i64,
                };
            }
        }
        left
    }

    fn parse_unary(&mut self) -> i64 {
        self.skip_space();
        if self.consume("!") {
            return (self.parse_unary() == 0) as i64;
        }
        if self.consume("-") {
            return -self.parse_unary();
        }
        self.parse_primary()
    }

    fn parse_primary(&mut self) -> i64 {
        self.skip_space();
        if self.pos >= self.chars.len() {
            self.failed = true;
            return 0;
        }
        if self.consume("(") {
            let value = self.parse_or();
            if !self.consume(")") {
                self.failed = true;
            }
            return value;
        }
        if self.chars[self.pos] == '{' {
            self.pos += 1;
            let start = self.pos;
            while self.pos < self.chars.len() && self.chars[self.pos] != '}' {
                self.pos += 1;
            }
            if self.pos >= self.chars.len() {
                self.failed = true;
                return 0;
            }
            let ident: String = self.chars[start..self.pos].iter().collect();
            self.pos += 1;
            return *self.values.get(ident.trim()).unwrap_or(&0);
        }
        if self.chars[self.pos].is_ascii_digit() {
            let number = self.read_number();
            if let Ok(value) = parse_rust_int(&number) {
                return value;
            }
            self.failed = true;
            return 0;
        }
        let start = self.pos;
        while self.pos < self.chars.len()
            && (self.chars[self.pos].is_alphanumeric() || self.chars[self.pos] == '_')
        {
            self.pos += 1;
        }
        if start == self.pos {
            self.failed = true;
            return 0;
        }
        let ident: String = self.chars[start..self.pos].iter().collect();
        *self.values.get(&ident).unwrap_or(&0)
    }

    fn read_number(&mut self) -> String {
        let start = self.pos;
        if self.pos + 1 < self.chars.len()
            && self.chars[self.pos] == '0'
            && (self.chars[self.pos + 1] == 'x' || self.chars[self.pos + 1] == 'X')
        {
            self.pos += 2;
            while self.pos < self.chars.len() && self.chars[self.pos].is_ascii_hexdigit() {
                self.pos += 1;
            }
        } else {
            while self.pos < self.chars.len() && self.chars[self.pos].is_ascii_digit() {
                self.pos += 1;
            }
        }
        self.chars[start..self.pos].iter().collect()
    }
}

fn parse_rust_int(text: &str) -> Result<i64, ()> {
    if text.len() > 2 && (text.starts_with("0x") || text.starts_with("0X")) {
        i64::from_str_radix(&text[2..], 16).map_err(|_| ())
    } else {
        text.parse::<i64>().map_err(|_| ())
    }
}

pub fn evaluate_show_if(expression: &str, values: &HashMap<String, i64>) -> (bool, bool) {
    if expression.trim().is_empty() {
        return (true, true);
    }
    ExprParser::new(expression, values).evaluate()
}

pub fn format_firmware_version(version: u32) -> String {
    let major = (version >> 16) & 0xFF;
    let minor = (version >> 8) & 0xFF;
    let patch = version & 0xFF;
    format!("{major}.{minor}.{patch} (0x{version:08X})")
}

pub fn format_uptime(seconds: u32) -> String {
    let days = seconds / 86400;
    let remainder = seconds % 86400;
    let hours = remainder / 3600;
    let remainder = remainder % 3600;
    let minutes = remainder / 60;
    let secs = remainder % 60;
    if days > 0 {
        format!("{days}d {hours}h {minutes}m")
    } else {
        format!("{hours:02}:{minutes:02}:{secs:02}")
    }
}

pub fn numeric_value(value: &[u8]) -> u32 {
    let mut out = 0u32;
    for byte in value.iter().take(4) {
        out = (out << 8) | *byte as u32;
    }
    out
}

pub fn byte_string(value: u32, width: usize) -> Vec<u8> {
    let width = width.clamp(1, 4);
    let mut out = Vec::with_capacity(width);
    for index in (0..width).rev() {
        out.push(((value >> (index * 8)) & 0xFF) as u8);
    }
    out
}

pub fn decode_label_text(value: &[u8]) -> String {
    let end = value.iter().position(|b| *b == 0).unwrap_or(value.len());
    String::from_utf8_lossy(&value[..end]).into_owned()
}
