// QQVia TUI - VIA macro expressions and buffer format
// Copyright (C) 2026 QQVia contributors
// SPDX-License-Identifier: MIT

use crate::keycodes::KeycodeDatabase;

pub const TAP: u8 = 1;
pub const DOWN: u8 = 2;
pub const UP: u8 = 3;
pub const DELAY: u8 = 4;
pub const PREFIX: u8 = 1;
pub const DELAY_TERMINATOR: u8 = 124;
pub const MACRO_TERMINATOR: u8 = 0;

#[derive(Clone, Debug, PartialEq)]
pub enum MacroAction {
    Tap(String),
    Down(String),
    Up(String),
    Delay(u32),
    Text(String),
}

pub type MacroSequence = Vec<MacroAction>;

fn is_digits(text: &str) -> bool {
    !text.is_empty() && text.chars().all(|c| c.is_ascii_digit())
}

pub fn validate_expression(expression: &str, db: &KeycodeDatabase) -> Option<String> {
    let chars: Vec<char> = expression.chars().collect();
    let size = chars.len();
    let mut index = 0;
    while index < size {
        let ch = chars[index];
        if ch == '\\' && index + 1 < size && chars[index + 1] == '{' {
            index += 2;
            continue;
        }
        if ch != '{' {
            index += 1;
            continue;
        }
        let mut end = index + 1;
        while end < size && chars[end] != '}' {
            end += 1;
        }
        if end >= size {
            return Some("Unclosed keycode block: missing '}'.".to_string());
        }
        let content: String = chars[index + 1..end].iter().collect();
        let content = content.trim();
        if content.is_empty() {
            return Some("Empty {} block. Use \\{} to type a literal brace.".to_string());
        }
        if is_digits(content) {
            let milliseconds = content.parse::<u32>().unwrap_or(u32::MAX);
            if milliseconds > 9999 {
                return Some("Delays must be between 0 and 9999 ms.".to_string());
            }
        } else {
            let body = if content.starts_with('+') || content.starts_with('-') {
                &content[1..]
            } else {
                content
            };
            for keycode in body.split(',') {
                let key = keycode.trim();
                if key.is_empty() {
                    continue;
                }
                if db.parse_expression(key, 13).is_none() {
                    return Some(format!("Unknown keycode: {key}"));
                }
            }
        }
        index = end + 1;
    }
    None
}

pub fn parse_expression(expression: &str, db: &KeycodeDatabase) -> Result<MacroSequence, String> {
    if let Some(error) = validate_expression(expression, db) {
        return Err(error);
    }
    let mut out = MacroSequence::new();
    let mut text = String::new();
    let chars: Vec<char> = expression.chars().collect();
    let size = chars.len();
    let mut index = 0;

    fn flush_text(out: &mut MacroSequence, text: &mut String) {
        if !text.is_empty() {
            out.push(MacroAction::Text(std::mem::take(text)));
        }
    }

    while index < size {
        let ch = chars[index];
        if ch == '\\' && index + 1 < size && chars[index + 1] == '{' {
            text.push('{');
            index += 2;
            continue;
        }
        if ch != '{' {
            text.push(ch);
            index += 1;
            continue;
        }

        flush_text(&mut out, &mut text);
        let mut end = index + 1;
        while end < size && chars[end] != '}' {
            end += 1;
        }
        let content: String = chars[index + 1..end].iter().collect();
        let content = content.trim();
        index = end + 1;

        if is_digits(content) {
            out.push(MacroAction::Delay(content.parse::<u32>().unwrap_or(0)));
            continue;
        }

        let mut body = content;
        let action = if body.starts_with('+') || body.starts_with('-') {
            let ch = body.chars().next().unwrap();
            body = &body[1..];
            Some(ch)
        } else {
            None
        };
        let keycodes: Vec<String> = body
            .split(',')
            .map(|value| value.trim().to_uppercase())
            .filter(|value| !value.is_empty())
            .collect();
        if let Some(action) = action {
            if let Some(keycode) = keycodes.first() {
                out.push(if action == '+' {
                    MacroAction::Down(keycode.clone())
                } else {
                    MacroAction::Up(keycode.clone())
                });
            }
        } else if keycodes.len() == 1 {
            out.push(MacroAction::Tap(keycodes[0].clone()));
        } else {
            for keycode in &keycodes {
                out.push(MacroAction::Down(keycode.clone()));
            }
            for keycode in keycodes.iter().rev() {
                out.push(MacroAction::Up(keycode.clone()));
            }
        }
    }
    flush_text(&mut out, &mut text);
    Ok(out)
}

pub fn to_expression(sequence: &[MacroAction]) -> String {
    let mut parts = String::new();
    for action in sequence {
        match action {
            MacroAction::Tap(code) => {
                parts.push('{');
                parts.push_str(code);
                parts.push('}');
            }
            MacroAction::Down(code) => {
                parts.push_str("{+");
                parts.push_str(code);
                parts.push('}');
            }
            MacroAction::Up(code) => {
                parts.push_str("{-");
                parts.push_str(code);
                parts.push('}');
            }
            MacroAction::Delay(delay) => {
                parts.push('{');
                parts.push_str(&delay.to_string());
                parts.push('}');
            }
            MacroAction::Text(text) => {
                parts.push_str(&text.replace('{', "\\{"));
            }
        }
    }
    parts
}

pub fn to_bytes(sequence: &[MacroAction], protocol: u8, db: &KeycodeDatabase) -> Vec<u8> {
    let mut out = Vec::new();
    let modern = protocol >= 11;
    for action in sequence {
        match action {
            MacroAction::Tap(code) | MacroAction::Down(code) | MacroAction::Up(code) => {
                let value = db.value_for(code, protocol);
                if modern {
                    out.push(PREFIX);
                }
                let kind = match action {
                    MacroAction::Tap(_) => TAP,
                    MacroAction::Down(_) => DOWN,
                    _ => UP,
                };
                out.push(kind);
                out.push((value & 0xFF) as u8);
            }
            MacroAction::Delay(delay) => {
                if !modern {
                    continue;
                }
                out.push(PREFIX);
                out.push(DELAY);
                for ch in (*delay).min(9999).to_string().chars() {
                    out.push(ch as u8);
                }
                out.push(DELAY_TERMINATOR);
            }
            MacroAction::Text(text) => {
                for ch in text.chars() {
                    let code = ch as u32;
                    if code < 0x100 {
                        out.push(code as u8);
                    }
                }
            }
        }
    }
    out.push(MACRO_TERMINATOR);
    out
}

pub fn parse_buffer(
    buffer: &[u8],
    protocol: u8,
    macro_count: usize,
    db: &KeycodeDatabase,
) -> Vec<MacroSequence> {
    let mut macros: Vec<MacroSequence> = Vec::new();
    let mut current: MacroSequence = Vec::new();
    let modern = protocol >= 11;
    let mut index = 0;
    while index < buffer.len() && macros.len() < macro_count {
        let byte = buffer[index];
        if byte == MACRO_TERMINATOR {
            macros.push(std::mem::take(&mut current));
            index += 1;
            continue;
        }
        if modern && byte == PREFIX {
            if index + 1 >= buffer.len() {
                break;
            }
            let action = buffer[index + 1];
            if matches!(action, TAP | DOWN | UP) {
                if index + 2 >= buffer.len() {
                    break;
                }
                let value = buffer[index + 2] as u16;
                let code = db.code_for(value, protocol).chars().collect::<String>();
                let code = if code.is_empty() {
                    value.to_string()
                } else {
                    code
                };
                current.push(match action {
                    TAP => MacroAction::Tap(code),
                    DOWN => MacroAction::Down(code),
                    _ => MacroAction::Up(code),
                });
                index += 3;
                continue;
            }
            if action == DELAY {
                index += 2;
                let mut digits = String::new();
                while index < buffer.len() {
                    let value = buffer[index];
                    index += 1;
                    if value == DELAY_TERMINATOR {
                        break;
                    }
                    if value.is_ascii_digit() {
                        digits.push(value as char);
                    }
                }
                if !digits.is_empty() {
                    current.push(MacroAction::Delay(digits.parse::<u32>().unwrap_or(0)));
                }
                continue;
            }
        }
        if !modern && matches!(byte, TAP | DOWN | UP) {
            if index + 1 >= buffer.len() {
                break;
            }
            let value = buffer[index + 1] as u16;
            let code = db.code_for(value, protocol).chars().collect::<String>();
            let code = if code.is_empty() {
                value.to_string()
            } else {
                code
            };
            current.push(match byte {
                TAP => MacroAction::Tap(code),
                DOWN => MacroAction::Down(code),
                _ => MacroAction::Up(code),
            });
            index += 2;
            continue;
        }

        let ch = char::from_u32(byte as u32).unwrap_or('\u{FFFD}');
        if let Some(MacroAction::Text(text)) = current.last_mut() {
            text.push(ch);
        } else {
            current.push(MacroAction::Text(ch.to_string()));
        }
        index += 1;
    }
    while macros.len() < macro_count {
        macros.push(Vec::new());
    }
    macros
}

pub fn to_buffer(macros: &[MacroSequence], protocol: u8, db: &KeycodeDatabase) -> Vec<u8> {
    let mut out = Vec::new();
    for sequence in macros {
        out.extend(to_bytes(sequence, protocol, db));
    }
    out
}

pub fn preview(sequence: &[MacroAction], max_length: usize) -> String {
    let mut text = String::new();
    for action in sequence {
        match action {
            MacroAction::Tap(code) => {
                text.push('[');
                text.push_str(code);
                text.push(']');
            }
            MacroAction::Down(code) => {
                text.push('↓');
                text.push_str(code);
                text.push(' ');
            }
            MacroAction::Up(code) => {
                text.push('↑');
                text.push_str(code);
                text.push(' ');
            }
            MacroAction::Delay(delay) => {
                text.push('(');
                text.push_str(&delay.to_string());
                text.push_str(" ms) ");
            }
            MacroAction::Text(value) => text.push_str(value),
        }
        let len = text.chars().count();
        if len > max_length {
            let mut clipped: String = text.chars().take(max_length.saturating_sub(1)).collect();
            clipped.push('…');
            return clipped;
        }
    }
    text
}
