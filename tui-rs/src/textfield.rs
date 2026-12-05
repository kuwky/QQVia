// QQVia TUI - single line text editor
// Copyright (C) 2026 QQVia contributors
// SPDX-License-Identifier: MIT

use crate::ui::{char_width, text_width, truncate, Frame};

#[derive(Clone, Debug, Default)]
pub struct TextField {
    pub text: String,
    pub cursor: usize,
    pub scroll: usize,
    pub placeholder: String,
}

impl TextField {
    pub fn new(text: &str) -> Self {
        let mut field = Self::default();
        field.set_text(text);
        field
    }

    pub fn set_text(&mut self, text: &str) {
        self.text = text.to_string();
        self.cursor = self.text.chars().count();
        self.scroll = 0;
    }

    fn byte_index(&self, char_index: usize) -> usize {
        self.text
            .char_indices()
            .nth(char_index)
            .map(|(index, _)| index)
            .unwrap_or(self.text.len())
    }

    pub fn insert(&mut self, value: &str) {
        let value: String = value
            .chars()
            .map(|ch| if ch == '\n' || ch == '\r' { ' ' } else { ch })
            .collect();
        let index = self.byte_index(self.cursor);
        self.text.insert_str(index, &value);
        self.cursor += value.chars().count();
    }

    pub fn backspace(&mut self) {
        if self.cursor > 0 {
            let start = self.byte_index(self.cursor - 1);
            let end = self.byte_index(self.cursor);
            self.text.replace_range(start..end, "");
            self.cursor -= 1;
        }
    }

    pub fn delete(&mut self) {
        let chars = self.text.chars().count();
        if self.cursor < chars {
            let start = self.byte_index(self.cursor);
            let end = self.byte_index(self.cursor + 1);
            self.text.replace_range(start..end, "");
        }
    }

    pub fn left(&mut self) {
        self.cursor = self.cursor.saturating_sub(1);
    }

    pub fn right(&mut self) {
        self.cursor = (self.cursor + 1).min(self.text.chars().count());
    }

    pub fn home(&mut self) {
        self.cursor = 0;
    }

    pub fn end(&mut self) {
        self.cursor = self.text.chars().count();
    }

    pub fn clear(&mut self) {
        self.text.clear();
        self.cursor = 0;
    }

    pub fn kill_line(&mut self) {
        self.clear();
    }

    fn window(&mut self, width: i32) -> String {
        if width <= 0 {
            return String::new();
        }
        let width = width as usize;
        let before: String = self.text.chars().take(self.cursor).collect();
        let before_width = text_width(&before);
        if before_width < self.scroll {
            self.scroll = before_width;
        }
        if before_width - self.scroll >= width {
            self.scroll = before_width - width + 1;
        }
        let mut out = String::new();
        let mut used = 0usize;
        let mut skipped = 0usize;
        for ch in self.text.chars() {
            let w = char_width(ch);
            if skipped + w <= self.scroll {
                skipped += w;
                continue;
            }
            if used + w > width {
                break;
            }
            out.push(ch);
            used += w;
        }
        out
    }

    pub fn render(
        &mut self,
        frame: &mut Frame,
        y: i32,
        x: i32,
        width: i32,
        focused: bool,
        style: &str,
    ) {
        if width <= 0 {
            return;
        }
        frame.fill(y, x, 1, width, ' ', style);
        let visible = self.window(width);
        if !self.text.is_empty() {
            frame.put(y, x, &truncate(&visible, width), style);
        } else if !self.placeholder.is_empty() {
            frame.put(y, x, &truncate(&self.placeholder, width), "dim");
        }
        if focused {
            let before: String = self.text.chars().take(self.cursor).collect();
            let mut cursor_pos = text_width(&before) as i32 - self.scroll as i32;
            if cursor_pos < 0 {
                cursor_pos = 0;
            }
            if cursor_pos < width {
                let ch = self.text.chars().nth(self.cursor).unwrap_or(' ');
                frame.put(y, x + cursor_pos, &ch.to_string(), "focused");
            }
        }
    }
}
