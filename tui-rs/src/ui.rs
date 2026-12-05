// QQVia TUI - terminal drawing primitives
// Copyright (C) 2026 QQVia contributors
// SPDX-License-Identifier: MIT

use ratatui::buffer::Buffer;
use ratatui::style::{Color, Modifier, Style};
use unicode_width::{UnicodeWidthChar, UnicodeWidthStr};

pub type Rect = (i32, i32, i32, i32);

pub fn char_width(ch: char) -> usize {
    if ch.is_control() {
        return 0;
    }
    UnicodeWidthChar::width(ch).unwrap_or(0)
}

pub fn text_width(text: &str) -> usize {
    UnicodeWidthStr::width(text)
}

pub fn truncate_with(text: &str, width: i32, ellipsis: &str) -> String {
    if width <= 0 {
        return String::new();
    }
    let width = width as usize;
    if text_width(text) <= width {
        return text.to_string();
    }
    if width == 1 {
        return ellipsis.chars().take(1).collect();
    }
    let limit = width.saturating_sub(text_width(ellipsis));
    let mut out = String::new();
    let mut used = 0usize;
    for ch in text.chars() {
        let w = char_width(ch);
        if used + w > limit {
            break;
        }
        out.push(ch);
        used += w;
    }
    out.push_str(ellipsis);
    out
}

pub fn truncate(text: &str, width: i32) -> String {
    truncate_with(text, width, "…")
}

pub fn pad_text(text: &str, width: i32, align: &str) -> String {
    if width <= 0 {
        return String::new();
    }
    let fitted = truncate(text, width);
    let remaining = width as usize - text_width(&fitted);
    if remaining == 0 {
        return fitted;
    }
    match align {
        "right" => format!("{}{}", " ".repeat(remaining), fitted),
        "center" => {
            let left = remaining / 2;
            format!(
                "{}{}{}",
                " ".repeat(left),
                fitted,
                " ".repeat(remaining - left)
            )
        }
        _ => format!("{}{}", fitted, " ".repeat(remaining)),
    }
}

/// Join a multi-line keycode label for compact display.
///
/// Shifted symbols such as "!\n1" become "!1", while word pairs such as
/// "Num\nLock" stay readable as "Num Lock".
pub fn compact_label(text: &str) -> String {
    let parts: Vec<&str> = text
        .split('\n')
        .map(|part| part.trim())
        .filter(|part| !part.is_empty())
        .collect();
    if parts.is_empty() {
        return String::new();
    }
    if parts.iter().all(|part| text_width(part) <= 1) {
        parts.concat()
    } else {
        parts.join(" ")
    }
}

pub fn wrap_text(text: &str, width: i32) -> Vec<String> {
    if width <= 0 {
        return Vec::new();
    }
    let width_usize = width as usize;
    let mut lines = Vec::new();
    for paragraph in text.split('\n') {
        if paragraph.is_empty() {
            lines.push(String::new());
            continue;
        }
        let mut current = String::new();
        for word in paragraph.split(' ') {
            let candidate = if current.is_empty() {
                word.to_string()
            } else {
                format!("{current} {word}")
            };
            if text_width(&candidate) <= width_usize {
                current = candidate;
                continue;
            }
            if !current.is_empty() {
                lines.push(std::mem::take(&mut current));
            }
            let mut word = word.to_string();
            while text_width(&word) > width_usize {
                let chunk = truncate_with(&word, width, "");
                if chunk.is_empty() {
                    break;
                }
                let consumed = chunk.chars().count();
                lines.push(chunk);
                word = word.chars().skip(consumed).collect();
            }
            current = word;
        }
        if !current.is_empty() || lines.is_empty() {
            lines.push(current);
        }
    }
    lines
}

#[derive(Clone)]
pub struct Theme {
    pub color: bool,
}

impl Default for Theme {
    fn default() -> Self {
        Self { color: true }
    }
}

impl Theme {
    pub fn new() -> Self {
        Self { color: true }
    }

    pub fn style(&self, name: &str) -> Style {
        let base = Style::default();
        match name {
            "text" => base,
            "dim" | "border" | "shadow" | "tab_inactive" | "bar_empty" => {
                base.add_modifier(Modifier::DIM)
            }
            "title" | "accent" | "group" => base.add_modifier(Modifier::BOLD),
            "good" => base.fg(Color::Green),
            "warn" | "orange" => base.fg(Color::Yellow),
            "bad" => base.fg(Color::Red),
            "key_mod" => base.fg(Color::Blue),
            "key_accent" => base.fg(Color::Cyan),
            "selected" | "key_selected" | "focused" | "tab_active" => {
                base.add_modifier(Modifier::REVERSED | Modifier::BOLD)
            }
            "selected_dim" | "pressed" | "field" | "bar_fill" | "header" => {
                base.add_modifier(Modifier::REVERSED)
            }
            "tested" => base.bg(Color::Green).fg(Color::Black),
            "key_alpha" => base,
            _ => base,
        }
    }
}

#[derive(Clone, Debug)]
pub struct Hotspot {
    pub x: i32,
    pub y: i32,
    pub w: i32,
    pub h: i32,
    pub id: String,
}

impl Hotspot {
    pub fn contains(&self, mx: i32, my: i32) -> bool {
        self.x <= mx && mx < self.x + self.w && self.y <= my && my < self.y + self.h
    }
}

pub struct Frame<'a> {
    pub buf: &'a mut Buffer,
    pub theme: &'a Theme,
    pub hotspots: Vec<Hotspot>,
    pub mouse_x: i32,
    pub mouse_y: i32,
}

impl<'a> Frame<'a> {
    pub fn new(buf: &'a mut Buffer, theme: &'a Theme, mouse_x: i32, mouse_y: i32) -> Self {
        Self {
            buf,
            theme,
            hotspots: Vec::new(),
            mouse_x,
            mouse_y,
        }
    }

    pub fn width(&self) -> i32 {
        self.buf.area.width as i32
    }

    pub fn height(&self) -> i32 {
        self.buf.area.height as i32
    }

    pub fn add_hotspot(&mut self, x: i32, y: i32, w: i32, h: i32, id: impl Into<String>) {
        if w > 0 && h > 0 {
            self.hotspots.push(Hotspot {
                x,
                y,
                w,
                h,
                id: id.into(),
            });
        }
    }

    fn attr(&self, style: &str) -> Style {
        self.theme.style(style)
    }

    pub fn put(&mut self, y: i32, x: i32, text: &str, style: &str) {
        if text.is_empty() || y < 0 || y >= self.height() || x >= self.width() {
            return;
        }
        let mut text = text.replace('\r', " ").replace('\n', " ");
        let mut x = x;
        if x < 0 {
            let mut cut = -x as usize;
            while cut > 0 && !text.is_empty() {
                let ch = text.chars().next().unwrap();
                cut = cut.saturating_sub(char_width(ch).max(1));
                text = text.chars().skip(1).collect();
            }
            x = 0;
        }
        let available = self.width() - x;
        if available <= 0 {
            return;
        }
        let text = truncate_with(&text, available, "");
        if text.is_empty() {
            return;
        }
        self.buf.set_stringn(
            x as u16,
            y as u16,
            text,
            available as usize,
            self.attr(style),
        );
    }

    pub fn fill(&mut self, y: i32, x: i32, h: i32, w: i32, ch: char, style: &str) {
        if w <= 0 || h <= 0 {
            return;
        }
        let area = self.buf.area;
        let x0 = x.max(area.left() as i32);
        let y0 = y.max(area.top() as i32);
        let x1 = (x + w).min(area.right() as i32);
        let y1 = (y + h).min(area.bottom() as i32);
        if x1 <= x0 || y1 <= y0 {
            return;
        }
        if ch == ' ' {
            let rect = ratatui::layout::Rect::new(
                x0 as u16,
                y0 as u16,
                (x1 - x0) as u16,
                (y1 - y0) as u16,
            );
            self.buf.set_style(rect, self.attr(style));
        } else {
            let line: String = std::iter::repeat(ch).take((x1 - x0) as usize).collect();
            for row in y0..y1 {
                self.buf.set_stringn(
                    x0 as u16,
                    row as u16,
                    &line,
                    (x1 - x0) as usize,
                    self.attr(style),
                );
            }
        }
    }

    pub fn hline(&mut self, y: i32, x: i32, w: i32, ch: char, style: &str) {
        if w > 0 {
            let text: String = std::iter::repeat(ch).take(w as usize).collect();
            self.put(y, x, &text, style);
        }
    }

    pub fn vline(&mut self, y: i32, x: i32, h: i32, ch: char, style: &str) {
        for row in y..y + h {
            self.put(row, x, &ch.to_string(), style);
        }
    }

    pub fn shadow(&mut self, y: i32, x: i32, h: i32, w: i32) {
        self.fill(y + 1, x + 2, h, 1, ' ', "shadow");
        self.fill(y + h, x + 2, 1, (w - 1).max(0), ' ', "shadow");
    }

    pub fn center_rect(&self, width: i32, height: i32, margin: i32) -> Rect {
        let w = width.max(20).min(self.width() - margin * 2);
        let h = height.max(5).min(self.height() - margin * 2);
        let w = w.max(1);
        let h = h.max(1);
        ((self.width() - w) / 2, (self.height() - h) / 2, w, h)
    }

    #[allow(clippy::too_many_arguments)]
    pub fn draw_box(
        &mut self,
        y: i32,
        x: i32,
        h: i32,
        w: i32,
        style: &str,
        title: &str,
        title_style: &str,
        fill: bool,
    ) {
        if h < 2 || w < 2 {
            return;
        }
        if fill {
            self.fill(y + 1, x + 1, h - 2, w - 2, ' ', "text");
        }
        let top = format!("┌{}┐", "─".repeat((w - 2) as usize));
        let bottom = format!("└{}┘", "─".repeat((w - 2) as usize));
        self.put(y, x, &top, style);
        self.put(y + h - 1, x, &bottom, style);
        for row in y + 1..y + h - 1 {
            self.put(row, x, "│", style);
            self.put(row, x + w - 1, "│", style);
        }
        if !title.is_empty() && w > 8 {
            let label = format!(" {} ", truncate(title, w - 6));
            self.put(y, x + 2, &label, title_style);
        }
    }

    pub fn boxed(
        &mut self,
        y: i32,
        x: i32,
        h: i32,
        w: i32,
        style: &str,
        title: &str,
        title_style: &str,
    ) {
        self.draw_box(y, x, h, w, style, title, title_style, true);
    }

    pub fn button(&mut self, y: i32, x: i32, w: i32, label: &str, style: &str, focused: bool) {
        if w < 2 {
            return;
        }
        let chosen = if focused { "focused" } else { style };
        let text = pad_text(&format!(" {label} "), w, "center");
        self.put(y, x, &text, chosen);
    }

    pub fn scrollbar(
        &mut self,
        y: i32,
        x: i32,
        h: i32,
        offset: i32,
        total: i32,
        visible: i32,
        style: &str,
    ) {
        if h <= 0 || total <= visible {
            return;
        }
        let thumb = ((h as f64 * visible as f64) / total.max(1) as f64) as i32;
        let thumb = thumb.max(1);
        let max_offset = (total - visible).max(1);
        let start = ((h - thumb) as f64 * offset as f64 / max_offset as f64) as i32;
        for row in 0..h {
            let active = start <= row && row < start + thumb;
            self.put(
                y + row,
                x,
                if active { "█" } else { "│" },
                if active { style } else { "border" },
            );
        }
    }
}

pub const MODS_TEXT: &str = "Ctrl+Q quit · F1 help · F2 log · Ctrl+D device · Tab pages";

#[derive(Clone, Debug, PartialEq, Eq)]
pub enum Key {
    Char(char),
    Ctrl(char),
    Enter,
    Esc,
    Tab,
    BackTab,
    Backspace,
    Delete,
    Insert,
    Up,
    Down,
    Left,
    Right,
    Home,
    End,
    PageUp,
    PageDown,
    Function(u8),
    Resize,
    Other,
}

impl Key {
    pub fn is_char(&self, value: char) -> bool {
        matches!(self, Key::Char(ch) if *ch == value)
    }
}
