// QQVia TUI - application pages
// Copyright (C) 2026 QQVia contributors
// SPDX-License-Identifier: MIT

use std::any::Any;
use std::collections::{HashMap, HashSet};
use std::time::{Duration, Instant};

use serde_json::Value;

use crate::app::App;
use crate::definitions::Layout;
use crate::helpers::{
    byte_string, decode_label_text, evaluate_show_if, format_firmware_version, layout_choice_count,
    layout_group_count, numeric_value, pack_layout_options,
};
use crate::macros as macro_mod;
use crate::modals::{ConfirmModal, KeycodePickerModal, PromptModal};
use crate::model::{option_int, ConfirmAction, MenuControl, PickTarget, PromptAction, Selection};
use crate::textfield::TextField;
use crate::ui::{compact_label, pad_text, text_width, truncate, Frame, Key, Rect, MODS_TEXT};
use crate::via::ViaError;

pub trait Page {
    fn name(&self) -> &'static str;
    fn render(&mut self, frame: &mut Frame, rect: Rect, app: &App);
    fn handle_key(&mut self, key: &Key, app: &mut App) -> bool;
    fn handle_hotspot(&mut self, id: &str, double: bool, app: &mut App) -> bool;
    fn on_wheel(&mut self, direction: i32, mx: i32, my: i32, app: &mut App) -> bool;
    fn on_enter(&mut self, _app: &mut App) {}
    fn poll(&mut self, _app: &mut App) {}
    /// Return true when the page is actively using the keyboard itself and
    /// global shortcuts must not fire (for example a running matrix test).
    fn captures_keyboard(&self, _app: &App) -> bool {
        false
    }
    fn hints(&self) -> String {
        MODS_TEXT.to_string()
    }
    fn as_any_mut(&mut self) -> &mut dyn Any;
}

fn label_for(app: &App, value: u16) -> String {
    let custom = app.custom_names();
    let macros = app.macro_names();
    compact_label(
        &app.runtime
            .db
            .label(value, app.protocol(), Some(&custom), Some(&macros)),
    )
}

// ---------------------------------------------------------------------------
// Keyboard canvas
// ---------------------------------------------------------------------------

#[derive(Clone, Debug)]
pub struct KeyItem {
    pub kind: String,
    pub x: i32,
    pub y: i32,
    pub w: i32,
    pub h: i32,
    pub row: i32,
    pub col: i32,
    pub encoder: i32,
}

impl KeyItem {
    fn hotspot_id(&self) -> String {
        format!("key.{}.{}.{}", self.row, self.col, self.encoder)
    }
}

pub struct KeyboardCanvas;

impl KeyboardCanvas {
    #[allow(clippy::too_many_arguments)]
    pub fn render(
        frame: &mut Frame,
        rect: Rect,
        app: &App,
        layout: &Layout,
        keymap: &[u16],
        layer: usize,
        selection: Option<&Selection>,
        interactive: bool,
        pressed: Option<&HashSet<(i32, i32)>>,
    ) -> Vec<KeyItem> {
        let (rx, ry, rw, rh) = rect;
        if rw < 8 || rh < 3 {
            return Vec::new();
        }
        let width = layout.width.max(0.1);
        let height = layout.height.max(0.1);
        let avail_w = (rw - 2).max(1);
        let avail_h = (rh - 1).max(1);
        let mut cap_h = (avail_h as f64 / height) as i32;
        let mut unit_w = (avail_w as f64 / width) as i32;
        cap_h = cap_h.clamp(2, 5).min(unit_w);
        unit_w = unit_w.max(3).min(cap_h * 2);
        let scale_y = cap_h as f64;
        let scale_x = unit_w as f64;
        let used_w = width * scale_x;
        let used_h = height * scale_y;
        let off_x = rx + ((rw as f64 - used_w) * 0.5) as i32;
        let off_y = ry + ((rh as f64 - used_h) * 0.5) as i32;
        let off_x = off_x.max(rx);
        let off_y = off_y.max(ry);

        let snap = |value: f64| -> i32 { (value + 0.5).floor() as i32 };

        let visible = layout.visible_keys(&app.options);
        let custom_names = app.custom_names();
        let macro_names = app.macro_names();
        let empty_pressed = HashSet::new();
        let pressed = pressed.unwrap_or(&empty_pressed);
        let mut items = Vec::new();

        for key in visible {
            if !key.is_matrix_key() && !key.is_encoder() {
                continue;
            }
            let (min_x, min_y, max_x, max_y) = key.bounds();
            let mut x0 = snap(off_x as f64 + min_x * scale_x);
            let mut y0 = snap(off_y as f64 + min_y * scale_y);
            let mut x1 = snap(off_x as f64 + max_x * scale_x) - 1;
            let mut y1 = snap(off_y as f64 + max_y * scale_y) - 1;
            x0 = x0.clamp(rx, rx + rw - 1);
            y0 = y0.clamp(ry, ry + rh - 1);
            x1 = x1.clamp(x0 + 1, rx + rw - 1);
            y1 = y1.clamp(y0, ry + rh - 1);
            let mut w = (x1 - x0 + 1).max(2);
            let mut h = (y1 - y0 + 1).max(1);
            if x0 + w > rx + rw {
                w = rx + rw - x0;
            }
            if y0 + h > ry + rh {
                h = ry + rh - y0;
            }
            if w < 2 || h < 1 {
                continue;
            }

            let labels: Vec<String> = if key.is_encoder() {
                let mut ccw = 0u16;
                let mut cw = 0u16;
                if let Some(values) = app.encoder_values.get(layer) {
                    if let Some(pair) = values.get(key.encoder.max(0) as usize) {
                        ccw = pair.0;
                        cw = pair.1;
                    }
                }
                vec![
                    compact_label(&app.runtime.db.label(
                        ccw,
                        app.protocol(),
                        Some(&custom_names),
                        Some(&macro_names),
                    )),
                    compact_label(&app.runtime.db.label(
                        cw,
                        app.protocol(),
                        Some(&custom_names),
                        Some(&macro_names),
                    )),
                ]
            } else {
                let index = key.row * app.cols as i32 + key.col;
                let value = if index >= 0 && (index as usize) < keymap.len() {
                    keymap[index as usize]
                } else {
                    0
                };
                vec![compact_label(&app.runtime.db.label(
                    value,
                    app.protocol(),
                    Some(&custom_names),
                    Some(&macro_names),
                ))]
            };

            let is_selected = selection
                .map(|selection| {
                    (selection.kind == "encoder"
                        && key.is_encoder()
                        && selection.encoder == key.encoder)
                        || (selection.kind == "key"
                            && key.is_matrix_key()
                            && selection.row == key.row
                            && selection.col == key.col)
                })
                .unwrap_or(false);
            let is_pressed = key.is_matrix_key() && pressed.contains(&(key.row, key.col));
            let style = if is_selected {
                "key_selected"
            } else if is_pressed {
                "pressed"
            } else {
                match key.color.as_str() {
                    "mod" => "key_mod",
                    "accent" => "key_accent",
                    _ => "key_alpha",
                }
            };

            draw_key(frame, x0, y0, w, h, &labels, style);

            let item = KeyItem {
                kind: if key.is_encoder() {
                    "encoder".to_string()
                } else {
                    "key".to_string()
                },
                x: x0,
                y: y0,
                w,
                h,
                row: key.row,
                col: key.col,
                encoder: key.encoder,
            };
            if interactive {
                frame.add_hotspot(x0, y0, w, h, item.hotspot_id());
            }
            items.push(item);
        }
        items
    }
}

#[allow(clippy::too_many_arguments)]
fn draw_key(frame: &mut Frame, x: i32, y: i32, w: i32, h: i32, labels: &[String], style: &str) {
    if h < 2 || w < 3 {
        frame.fill(y, x, h, w, ' ', style);
        if let Some(label) = labels.first() {
            frame.put(y, x, &pad_text(label, w, "center"), style);
        }
        return;
    }
    if h == 2 {
        frame.fill(y, x, h, w, ' ', style);
        let label = labels.first().cloned().unwrap_or_default();
        frame.put(y, x, &pad_text(&truncate(&label, w), w, "center"), style);
        return;
    }

    frame.fill(y, x, h, w, ' ', style);
    frame.put(y, x, &format!("┌{}┐", "─".repeat((w - 2) as usize)), style);
    frame.put(
        y + h - 1,
        x,
        &format!("└{}┘", "─".repeat((w - 2) as usize)),
        style,
    );
    for row in y + 1..y + h - 1 {
        frame.put(row, x, "│", style);
        frame.put(row, x + w - 1, "│", style);
    }
    let interior_h = h - 2;
    if interior_h <= 0 {
        return;
    }
    if labels.len() > 1 && interior_h >= 2 {
        frame.put(
            y + 1,
            x + 1,
            &pad_text(&truncate(&labels[0], w - 2), w - 2, "center"),
            style,
        );
        frame.put(
            y + h - 2,
            x + 1,
            &pad_text(&truncate(&labels[1], w - 2), w - 2, "center"),
            style,
        );
    } else {
        let label = labels.first().cloned().unwrap_or_default();
        let mid = y + 1 + (interior_h - 1) / 2;
        frame.put(
            mid,
            x + 1,
            &pad_text(&truncate(&label, w - 2), w - 2, "center"),
            style,
        );
    }
}

// ---------------------------------------------------------------------------
// Keymap page
// ---------------------------------------------------------------------------

pub struct KeymapPage {
    pub selection: Option<Selection>,
    pub items: Vec<KeyItem>,
    pub layer: usize,
    pub options_focus: usize,
    pub options_offset: i32,
    pub options_active: bool,
    pub options_rect: Option<Rect>,
}

impl KeymapPage {
    pub fn new() -> Self {
        Self {
            selection: None,
            items: Vec::new(),
            layer: 0,
            options_focus: 0,
            options_offset: 0,
            options_active: false,
            options_rect: None,
        }
    }

    fn ensure_selection(&mut self) {
        if self.items.is_empty() {
            self.selection = None;
            return;
        }
        if let Some(selection) = &self.selection {
            for item in &self.items {
                if selection.kind == "encoder"
                    && item.kind == "encoder"
                    && item.encoder == selection.encoder
                {
                    return;
                }
                if selection.kind == "key"
                    && item.kind == "key"
                    && item.row == selection.row
                    && item.col == selection.col
                {
                    return;
                }
            }
        }
        let first = self
            .items
            .iter()
            .find(|item| item.kind == "key")
            .or_else(|| self.items.first())
            .cloned();
        if let Some(item) = first {
            self.select_item(&item, None);
        }
    }

    fn select_item(&mut self, item: &KeyItem, _app: Option<&mut App>) {
        if item.kind == "encoder" {
            self.selection = Some(Selection::encoder(item.encoder));
        } else {
            self.selection = Some(Selection::key(item.row, item.col));
        }
    }

    fn current_item(&self) -> Option<&KeyItem> {
        let selection = self.selection.as_ref()?;
        self.items.iter().find(|item| {
            (selection.kind == "encoder"
                && item.kind == "encoder"
                && item.encoder == selection.encoder)
                || (selection.kind == "key"
                    && item.kind == "key"
                    && item.row == selection.row
                    && item.col == selection.col)
        })
    }

    pub fn current_value(&self, app: &App) -> Option<u16> {
        if !app.connected() || !app.valid() {
            return None;
        }
        let selection = self.selection.as_ref()?;
        if selection.kind == "encoder" {
            let values = app.encoder_values.get(self.layer)?;
            let pair = values.get(selection.encoder.max(0) as usize)?;
            return Some(if selection.direction == 0 {
                pair.0
            } else {
                pair.1
            });
        }
        let values = app.keymap.get(self.layer)?;
        let index = selection.row * app.cols as i32 + selection.col;
        if index >= 0 && (index as usize) < values.len() {
            Some(values[index as usize])
        } else {
            Some(0)
        }
    }

    fn target(&self) -> Option<PickTarget> {
        let selection = self.selection.clone()?;
        Some(PickTarget::Keymap {
            layer: self.layer,
            selection,
        })
    }

    fn open_picker(&mut self, app: &mut App) {
        if !app.connected() || !app.valid() {
            app.set_status("Connect a keyboard first.", "warn");
            return;
        }
        let Some(current) = self.current_value(app) else {
            return;
        };
        let Some(target) = self.target() else {
            return;
        };
        let picker = KeycodePickerModal::new(
            &app.runtime.db,
            target,
            current,
            app.protocol(),
            "Choose keycode",
        );
        app.open_modal(Box::new(picker));
    }

    fn open_advanced(&mut self, app: &mut App) {
        if !app.connected() || !app.valid() {
            return;
        }
        let Some(target) = self.target() else {
            return;
        };
        let current = self.current_value(app).unwrap_or(0);
        let advanced = app.runtime.db.advanced_expression(current, app.protocol());
        let initial = if advanced.is_empty() {
            let code = app.runtime.db.code_for(current, app.protocol());
            if code.is_empty() {
                format!("0x{current:04X}")
            } else {
                code
            }
        } else {
            advanced
        };
        app.open_modal(Box::new(PromptModal::new(
            "Advanced keycode",
            "Expression (KC_A, MO(1), MT(MOD_LCTL, KC_A), 0x1234):",
            &initial,
            PromptAction::AdvancedPick(target),
            "Parsed with the VIA expression grammar.",
        )));
    }

    fn set_layer(&mut self, layer: i32, app: &App) {
        if app.layer_count == 0 {
            return;
        }
        self.layer = layer.clamp(0, app.layer_count as i32 - 1) as usize;
    }

    fn set_direction(&mut self, direction: usize) {
        if let Some(selection) = self.selection.as_mut() {
            if selection.kind == "encoder" {
                selection.direction = direction;
            }
        }
    }

    fn layout_groups(&self, app: &App) -> usize {
        if app.valid() {
            layout_group_count(&app.definition)
        } else {
            0
        }
    }

    fn set_layout_choice(&mut self, group: usize, choice: i32, app: &mut App) {
        if !app.connected() || !app.valid() {
            return;
        }
        let choices = layout_choice_count(&app.definition, group) as i32;
        if choices <= 0 {
            return;
        }
        let choice = choice.clamp(0, choices - 1) as usize;
        app.options.insert(group, choice);
        let packed = pack_layout_options(&app.definition, &app.options);
        let client = app.client.as_mut();
        match client {
            Some(client) => match client.write_layout_options(packed) {
                Ok(()) => {
                    let labels = &app.definition.layout_labels[group];
                    let label = labels
                        .get(choice + 1)
                        .cloned()
                        .unwrap_or_else(|| choice.to_string());
                    app.set_status(&format!("{}: {label}", labels[0]), "ok");
                }
                Err(error) => app.set_status(&error.0, "bad"),
            },
            None => {}
        }
    }

    fn cycle_layout(&mut self, group: usize, delta: i32, app: &mut App) {
        let choices = layout_choice_count(&app.definition, group) as i32;
        if choices <= 0 {
            return;
        }
        let current = *app.options.get(&group).unwrap_or(&0) as i32;
        self.set_layout_choice(group, (current + delta).rem_euclid(choices), app);
    }

    fn render_layout_options(&mut self, frame: &mut Frame, rect: Rect, groups: usize, app: &App) {
        let (x, y, w, h) = rect;
        let title = if self.options_active {
            "Layout options · ←→ change · O back"
        } else {
            "Layout options · O"
        };
        frame.boxed(
            y,
            x,
            h,
            w,
            "border",
            title,
            if self.options_active {
                "accent"
            } else {
                "title"
            },
        );
        let body_y = y + 1;
        let body_h = (h - 2).max(1);
        // When the panel is very short, put the title and its choices on one
        // row per group instead of hiding the choices entirely.
        let compact = body_h < groups as i32 * 2;
        let row_h = if compact { 1 } else { 2 };
        let total = groups as i32 * row_h;
        self.options_focus = self.options_focus.min(groups.saturating_sub(1));
        self.options_offset = self.options_offset.clamp(0, (total - body_h).max(0));
        for group in 0..groups {
            let row_index = group as i32 * row_h - self.options_offset;
            if row_index + row_h <= 0 {
                continue;
            }
            let ry = body_y + row_index;
            if ry >= body_y + body_h {
                break;
            }
            let labels = &app.definition.layout_labels[group];
            let title = labels
                .first()
                .cloned()
                .unwrap_or_else(|| format!("Group {group}"));
            let title_text = if compact {
                truncate(&title, (w / 2).max(4))
            } else {
                truncate(&title, w - 4)
            };
            if ry >= body_y {
                frame.put(
                    ry,
                    x + 2,
                    &title_text,
                    if group == self.options_focus {
                        "accent"
                    } else {
                        "text"
                    },
                );
                frame.add_hotspot(x + 1, ry, w - 2, 1, format!("layout.row.{group}"));
            }
            let choice_y = if compact { ry } else { ry + 1 };
            if compact || choice_y < body_y + body_h {
                let mut px = if compact {
                    x + 2 + text_width(&title_text) as i32 + 1
                } else {
                    x + 2
                };
                let current = *app.options.get(&group).unwrap_or(&0) as i32;
                for choice in 0..labels.len().saturating_sub(1) {
                    let text = labels
                        .get(choice + 1)
                        .cloned()
                        .unwrap_or_else(|| choice.to_string());
                    let label = format!(" {text} ");
                    let bw = (text_width(&label) as i32).max(5);
                    if px + bw >= x + w - 1 {
                        break;
                    }
                    frame.put(
                        choice_y,
                        px,
                        &pad_text(&label, bw, "left"),
                        if choice as i32 == current {
                            "selected"
                        } else {
                            "field"
                        },
                    );
                    frame.add_hotspot(px, choice_y, bw, 1, format!("layout.{group}.{choice}"));
                    px += bw + 1;
                }
            }
        }
        frame.scrollbar(
            body_y,
            x + w - 2,
            body_h,
            self.options_offset,
            total,
            body_h,
            "accent",
        );
    }

    fn handle_layout_key(&mut self, key: &Key, app: &mut App) -> bool {
        let groups = self.layout_groups(app);
        if groups == 0 {
            self.options_active = false;
            return false;
        }
        match key {
            Key::Esc | Key::Char('o') | Key::Char('O') => {
                self.options_active = false;
                true
            }
            Key::Up => {
                self.options_focus = self.options_focus.saturating_sub(1);
                self.options_offset = self.options_offset.min(self.options_focus as i32 * 2);
                true
            }
            Key::Down => {
                self.options_focus = (self.options_focus + 1).min(groups - 1);
                true
            }
            Key::Left => {
                self.cycle_layout(self.options_focus, -1, app);
                true
            }
            Key::Right | Key::Enter => {
                self.cycle_layout(self.options_focus, 1, app);
                true
            }
            Key::PageUp => {
                self.options_offset = (self.options_offset - 4).max(0);
                true
            }
            Key::PageDown => {
                self.options_offset += 4;
                true
            }
            // While the options are focused, keep stray keys from editing
            // the selected key underneath.
            _ => true,
        }
    }

    fn handle_layout_hotspot(&mut self, id: &str, app: &mut App) -> bool {
        if let Some(rest) = id.strip_prefix("layout.row.") {
            if let Ok(group) = rest.parse::<usize>() {
                let groups = self.layout_groups(app);
                self.options_focus = group.min(groups.saturating_sub(1));
                self.options_active = true;
                return true;
            }
        }
        if let Some(rest) = id.strip_prefix("layout.") {
            let parts: Vec<&str> = rest.split('.').collect();
            if parts.len() == 2 {
                if let (Ok(group), Ok(choice)) =
                    (parts[0].parse::<usize>(), parts[1].parse::<i32>())
                {
                    self.options_focus = group;
                    self.options_active = true;
                    self.set_layout_choice(group, choice, app);
                    return true;
                }
            }
        }
        false
    }

    fn move_selection(&mut self, direction: &str) {
        let Some(current) = self.current_item().cloned() else {
            return;
        };
        if self.items.is_empty() {
            return;
        }
        let cx = current.x as f64 + current.w as f64 / 2.0;
        let cy = current.y as f64 + current.h as f64 / 2.0;
        let mut best: Option<KeyItem> = None;
        let mut best_score = f64::INFINITY;
        for item in &self.items {
            if item.row == current.row
                && item.col == current.col
                && item.encoder == current.encoder
                && item.kind == current.kind
            {
                continue;
            }
            let ix = item.x as f64 + item.w as f64 / 2.0;
            let iy = item.y as f64 + item.h as f64 / 2.0;
            let dx = ix - cx;
            let dy = iy - cy;
            match direction {
                "left" if dx >= -0.1 => continue,
                "right" if dx <= 0.1 => continue,
                "up" if dy >= -0.1 => continue,
                "down" if dy <= 0.1 => continue,
                _ => {}
            }
            let score = if direction == "left" || direction == "right" {
                dx.abs() + dy.abs() * 2.5
            } else {
                dy.abs() * 2.5 + dx.abs()
            };
            if score < best_score {
                best_score = score;
                best = Some(item.clone());
            }
        }
        if let Some(item) = best {
            self.select_item(&item, None);
        }
    }

    fn render_sidebar(&mut self, frame: &mut Frame, rect: Rect, app: &App) {
        let (x, y, w, h) = rect;
        frame.boxed(y, x, h, w, "border", "Selection", "title");
        let mut cy = y + 2;
        let item = self.current_item().cloned();
        let Some(item) = item else {
            frame.put(cy, x + 2, "No key selected", "dim");
            return;
        };
        if item.kind == "encoder" {
            frame.put(cy, x + 2, &format!("Encoder {}", item.encoder), "text");
            cy += 1;
            let mut pair = (0u16, 0u16);
            if let Some(values) = app.encoder_values.get(self.layer) {
                if let Some(value) = values.get(item.encoder.max(0) as usize) {
                    pair = *value;
                }
            }
            for (direction, (caption, value)) in
                [("CCW", pair.0), ("CW", pair.1)].iter().enumerate()
            {
                let label = label_for(app, *value);
                let active = self
                    .selection
                    .as_ref()
                    .map(|selection| selection.direction == direction)
                    .unwrap_or(false);
                frame.put(
                    cy,
                    x + 2,
                    &pad_text(&format!("{caption}  {label}"), w - 4, "left"),
                    if active { "selected" } else { "text" },
                );
                frame.add_hotspot(x + 2, cy, w - 4, 1, format!("km.direction.{direction}"));
                cy += 1;
            }
            cy += 1;
            frame.put(cy, x + 2, "D switches direction", "dim");
            cy += 2;
        } else {
            frame.put(
                cy,
                x + 2,
                &format!("Matrix  R{} C{}", item.row, item.col),
                "text",
            );
            cy += 1;
            let value = self.current_value(app).unwrap_or(0);
            let label = label_for(app, value);
            frame.put(cy, x + 2, &pad_text(&label, w - 4, "left"), "accent");
            cy += 1;
            let code = app.runtime.db.code_for(value, app.protocol());
            let code_text = if code.is_empty() {
                format!("0x{value:04X}")
            } else {
                code
            };
            frame.put(cy, x + 2, &pad_text(&code_text, w - 4, "left"), "dim");
            cy += 2;
        }

        let buttons = [
            ("Change key…", "km.change", "selected"),
            ("Advanced…", "km.advanced", "field"),
            ("Clear", "km.clear", "field"),
            ("Save layout…", "km.save", "field"),
            ("Load layout…", "km.load", "field"),
        ];
        for (label, id, style) in buttons {
            if cy + 1 >= y + h {
                break;
            }
            frame.button(cy, x + 2, w - 4, label, style, false);
            frame.add_hotspot(x + 2, cy, w - 4, 1, id);
            cy += 1;
        }
    }

    fn render_compact(&self, frame: &mut Frame, rect: Rect, app: &App) {
        let (x, y, w, _h) = rect;
        let Some(item) = self.current_item() else {
            return;
        };
        let value = self.current_value(app).unwrap_or(0);
        let label = label_for(app, value);
        let text = if item.kind == "encoder" {
            format!("Encoder: {label}")
        } else {
            format!("R{} C{}: {label}", item.row, item.col)
        };
        frame.put(y, x, &pad_text(&text, w, "left"), "selected");
        frame.put(
            y + 1,
            x,
            "Enter change · A advanced · C clear · D direction",
            "dim",
        );
    }
}

impl Page for KeymapPage {
    fn name(&self) -> &'static str {
        "Keymap"
    }

    fn on_enter(&mut self, app: &mut App) {
        self.layer = self.layer.min(app.layer_count.saturating_sub(1));
        self.options_active = false;
        let groups = self.layout_groups(app);
        if groups == 0 {
            self.options_focus = 0;
            self.options_offset = 0;
        } else {
            self.options_focus = self.options_focus.min(groups - 1);
        }
    }

    fn render(&mut self, frame: &mut Frame, rect: Rect, app: &App) {
        let (x, y, w, h) = rect;
        frame.put(y, x, "Keymap", "title");
        if !app.connected() {
            let cy = y + h / 2 - 1;
            frame.put(
                cy,
                x,
                &pad_text("No keyboard connected", w, "center"),
                "title",
            );
            frame.put(
                cy + 1,
                x,
                &pad_text(
                    &truncate("Press Ctrl+D or use Settings to connect a device.", w - 4),
                    w,
                    "center",
                ),
                "dim",
            );
            return;
        }
        if !app.valid() {
            let cy = y + h / 2 - 1;
            let detail = if app.definition.error.is_empty() {
                "Import a definition from Settings.".to_string()
            } else {
                app.definition.error.clone()
            };
            frame.put(
                cy,
                x,
                &pad_text("No matching definition", w, "center"),
                "title",
            );
            frame.put(
                cy + 1,
                x,
                &pad_text(&truncate(&detail, w - 4), w, "center"),
                "dim",
            );
            return;
        }
        if app.keymap.is_empty() {
            let cy = y + h / 2 - 1;
            frame.put(cy, x, &pad_text("Keymap not loaded", w, "center"), "title");
            frame.put(
                cy + 1,
                x,
                &pad_text("Press Ctrl+R to reload from the keyboard.", w, "center"),
                "dim",
            );
            return;
        }

        let mut pill_x = x + 9;
        frame.put(y, pill_x, "Layer", "dim");
        pill_x += 6;
        for layer in 0..app.layer_count.max(1) {
            let label = format!(" {layer} ");
            let active = layer == self.layer;
            let bw = text_width(&label) as i32;
            frame.put(y, pill_x, &label, if active { "selected" } else { "field" });
            frame.add_hotspot(pill_x, y, bw, 1, format!("km.layer.{layer}"));
            pill_x += bw + 1;
        }
        frame.put(y, x + w - 19, "S save · L load", "dim");

        let groups = self.layout_groups(app);
        let options_h = if groups > 0 {
            (groups as i32 * 2 + 2).min((h - 6).max(3))
        } else {
            0
        };
        let options_y = y + h - options_h;
        let key_h = if options_h > 0 {
            (h - options_h - 3).max(3)
        } else {
            h - 2
        };

        let sidebar_w = if w >= 104 {
            30
        } else if w >= 86 {
            26
        } else {
            0
        };
        let key_area_w = w - sidebar_w - if sidebar_w > 0 { 2 } else { 0 };
        let key_rect = (x, y + 2, key_area_w, key_h);
        let keymap = app
            .keymap
            .get(self.layer)
            .map(|values| values.as_slice())
            .unwrap_or(&[]);
        self.items = KeyboardCanvas::render(
            frame,
            key_rect,
            app,
            &app.definition.layout,
            keymap,
            self.layer,
            self.selection.as_ref(),
            true,
            None,
        );
        self.ensure_selection();

        if sidebar_w > 0 {
            self.render_sidebar(
                frame,
                (x + key_area_w + 2, y + 1, sidebar_w, key_h + 1),
                app,
            );
        } else {
            self.render_compact(frame, (x, y + key_h, w, 2), app);
        }

        self.options_rect = if groups > 0 {
            Some((x, options_y, w, options_h))
        } else {
            None
        };
        if let Some(rect) = self.options_rect {
            self.render_layout_options(frame, rect, groups, app);
        }
    }

    fn handle_key(&mut self, key: &Key, app: &mut App) -> bool {
        if app.layer_count == 0 {
            return false;
        }
        if self.options_active {
            return self.handle_layout_key(key, app);
        }
        match key {
            Key::Char('o') | Key::Char('O') => {
                let groups = self.layout_groups(app);
                if groups > 0 {
                    self.options_focus = self.options_focus.min(groups - 1);
                    self.options_active = true;
                } else {
                    app.set_status("This keyboard has no layout options.", "info");
                }
                true
            }
            Key::Left => {
                self.move_selection("left");
                true
            }
            Key::Right => {
                self.move_selection("right");
                true
            }
            Key::Up => {
                self.move_selection("up");
                true
            }
            Key::Down => {
                self.move_selection("down");
                true
            }
            Key::Enter => {
                self.open_picker(app);
                true
            }
            Key::Char('a') | Key::Char('A') => {
                self.open_advanced(app);
                true
            }
            Key::Char('c') | Key::Char('C') => {
                if let Some(target) = self.target() {
                    app.apply_pick(&target, 0);
                }
                true
            }
            Key::Char('d') | Key::Char('D') => {
                if let Some(selection) = self.selection.as_mut() {
                    if selection.kind == "encoder" {
                        selection.direction = 1 - selection.direction;
                    }
                }
                true
            }
            Key::Char('[') | Key::PageUp => {
                let target = self.layer as i32 - 1;
                self.set_layer(target, app);
                true
            }
            Key::Char(']') | Key::PageDown => {
                let target = self.layer as i32 + 1;
                self.set_layer(target, app);
                true
            }
            Key::Char('s') | Key::Char('S') => {
                app.save_layout_prompt();
                true
            }
            Key::Char('l') | Key::Char('L') => {
                app.load_layout_prompt();
                true
            }
            _ => false,
        }
    }

    fn handle_hotspot(&mut self, id: &str, double: bool, app: &mut App) -> bool {
        if id.starts_with("layout.") {
            return self.handle_layout_hotspot(id, app);
        }
        if let Some(rest) = id.strip_prefix("key.") {
            let parts: Vec<&str> = rest.split('.').collect();
            if parts.len() == 3 {
                let row = parts[0].parse::<i32>().unwrap_or(-1);
                let col = parts[1].parse::<i32>().unwrap_or(-1);
                let encoder = parts[2].parse::<i32>().unwrap_or(-1);
                let item = self
                    .items
                    .iter()
                    .find(|item| item.row == row && item.col == col && item.encoder == encoder);
                if let Some(item) = item.cloned() {
                    self.options_active = false;
                    self.select_item(&item, None);
                    if double {
                        self.open_picker(app);
                    }
                }
                return true;
            }
        }
        if let Some(rest) = id.strip_prefix("km.layer.") {
            if let Ok(layer) = rest.parse::<i32>() {
                self.set_layer(layer, app);
                return true;
            }
        }
        if let Some(rest) = id.strip_prefix("km.direction.") {
            if let Ok(direction) = rest.parse::<usize>() {
                self.set_direction(direction);
                return true;
            }
        }
        match id {
            "km.change" => {
                self.open_picker(app);
                true
            }
            "km.advanced" => {
                self.open_advanced(app);
                true
            }
            "km.clear" => {
                if let Some(target) = self.target() {
                    app.apply_pick(&target, 0);
                }
                true
            }
            "km.save" => {
                app.save_layout_prompt();
                true
            }
            "km.load" => {
                app.load_layout_prompt();
                true
            }
            _ => false,
        }
    }

    fn on_wheel(&mut self, direction: i32, mx: i32, my: i32, app: &mut App) -> bool {
        if let Some((x, y, w, h)) = self.options_rect {
            if mx >= x && mx < x + w && my >= y && my < y + h {
                let groups = self.layout_groups(app) as i32;
                let body_h = (h - 2).max(1);
                let row_h = if body_h < groups * 2 { 1 } else { 2 };
                let total = groups * row_h;
                self.options_offset =
                    (self.options_offset + direction * 2).clamp(0, (total - body_h).max(0));
                return true;
            }
        }
        let target = self.layer as i32 + direction;
        self.set_layer(target, app);
        true
    }

    fn hints(&self) -> String {
        if self.options_active {
            "↑↓ group · ←→ change · Enter cycle · O/Esc back".to_string()
        } else {
            "↑↓←→ select · Enter keycode · A advanced · C clear · [ ] layer · D encoder · S/L file"
                .to_string()
        }
    }

    fn as_any_mut(&mut self) -> &mut dyn Any {
        self
    }
}

// ---------------------------------------------------------------------------
// Macros page
// ---------------------------------------------------------------------------

pub struct MacrosPage {
    pub slot: usize,
    pub focus: String,
    pub field: TextField,
    pub texts: Vec<String>,
    pub synced_epoch: i64,
    pub error: String,
    pub offset: usize,
}

impl MacrosPage {
    pub fn new() -> Self {
        Self {
            slot: 0,
            focus: "list".to_string(),
            field: TextField::default(),
            texts: Vec::new(),
            synced_epoch: -1,
            error: String::new(),
            offset: 0,
        }
    }

    fn sync_from_app(&mut self, app: &App) {
        let count = app.state.macro_count;
        self.texts = app
            .macros
            .iter()
            .take(count)
            .map(|sequence| macro_mod::to_expression(sequence))
            .collect();
        while self.texts.len() < count {
            self.texts.push(String::new());
        }
        self.synced_epoch = app.data_epoch as i64;
        self.slot = self.slot.min(count.saturating_sub(1));
        self.load_slot();
    }

    fn save_field(&mut self) {
        if self.slot < self.texts.len() {
            self.texts[self.slot] = self.field.text.clone();
        }
    }

    fn load_slot(&mut self) {
        let text = self.texts.get(self.slot).cloned().unwrap_or_default();
        self.field.set_text(&text);
        self.error.clear();
    }

    fn select_slot(&mut self, slot: i32, _app: &mut App) {
        self.save_field();
        let max = self.texts.len().saturating_sub(1) as i32;
        self.slot = slot.clamp(0, max.max(0)) as usize;
        self.load_slot();
    }

    fn preview(&self, text: &str, app: &App) -> String {
        match macro_mod::parse_expression(text, &app.runtime.db) {
            Ok(sequence) => macro_mod::preview(&sequence, 46),
            Err(error) => format!("invalid: {error}"),
        }
    }

    fn apply(&mut self, app: &mut App) {
        if app.client.is_none() || !app.state.macros_supported {
            app.set_status("This keyboard does not support macros.", "warn");
            return;
        }
        self.save_field();
        let mut parsed = Vec::new();
        for (index, text) in self.texts.iter().enumerate() {
            match macro_mod::parse_expression(text, &app.runtime.db) {
                Ok(sequence) => parsed.push(sequence),
                Err(error) => {
                    self.error = format!("M{index}: {error}");
                    app.set_status(&self.error, "bad");
                    return;
                }
            }
        }
        let buffer = macro_mod::to_buffer(&parsed, app.protocol(), &app.runtime.db);
        if buffer.len() > app.state.macro_buffer_size {
            self.error = format!(
                "Macros need {} B, buffer is {} B.",
                buffer.len(),
                app.state.macro_buffer_size
            );
            app.set_status(&self.error, "bad");
            return;
        }
        let result = match app.client.as_mut() {
            Some(client) => client.write_macro_buffer(&buffer),
            None => Ok(()),
        };
        match result {
            Ok(()) => {
                app.macros = parsed;
                self.error.clear();
                app.set_status(
                    &format!("Wrote {} macro slots to the keyboard.", self.texts.len()),
                    "ok",
                );
            }
            Err(error) => {
                self.error = error.0.clone();
                app.set_status(&error.0, "bad");
            }
        }
    }

    fn revert(&mut self, app: &mut App) {
        self.sync_from_app(app);
        app.set_status("Macro editor reverted.", "info");
    }

    fn clear_slot(&mut self, app: &mut App) {
        self.field.clear();
        self.save_field();
        self.error.clear();
        app.set_status(&format!("M{} cleared (not sent yet).", self.slot), "info");
    }

    fn insert_keycode(&mut self, app: &mut App) {
        let target = PickTarget::MacroInsert { slot: self.slot };
        let picker = KeycodePickerModal::new(
            &app.runtime.db,
            target,
            0,
            app.protocol(),
            "Insert macro keycode",
        );
        app.open_modal(Box::new(picker));
    }

    pub fn apply_macro_insert(&mut self, app: &App, value: u16) {
        let db = &app.runtime.db;
        let mut code = db.code_for(value, app.protocol());
        if code.is_empty() {
            code = db.advanced_expression(value, app.protocol());
        }
        if code.is_empty() {
            return;
        }
        self.field.insert(&format!("{{{code}}}"));
        self.focus = "editor".to_string();
        self.save_field();
    }

    fn render_list(&mut self, frame: &mut Frame, rect: Rect, app: &App) {
        let (x, y, w, h) = rect;
        frame.boxed(y, x, h, w, "border", "Slots", "title");
        let body_y = y + 1;
        let body_h = h - 2;
        let count = self.texts.len();
        if self.slot < self.offset {
            self.offset = self.slot;
        }
        if self.slot >= self.offset + body_h.max(1) as usize {
            self.offset = self.slot - body_h.max(1) as usize + 1;
        }
        self.offset = self
            .offset
            .min(count.saturating_sub(body_h.max(1) as usize));
        for row in 0..body_h {
            let index = self.offset + row as usize;
            if index >= count {
                break;
            }
            let active = index == self.slot;
            let preview = self.preview(&self.texts[index], app);
            let text = format!("M{index}  {preview}");
            frame.put(
                body_y + row,
                x + 1,
                &pad_text(&truncate(&text, w - 2), w - 2, "left"),
                if active { "selected" } else { "text" },
            );
            frame.add_hotspot(x + 1, body_y + row, w - 2, 1, format!("macro.slot.{index}"));
        }
        frame.scrollbar(
            body_y,
            x + w - 2,
            body_h,
            self.offset as i32,
            count as i32,
            body_h,
            "accent",
        );
    }

    fn render_editor(&mut self, frame: &mut Frame, rect: Rect, app: &App) {
        let (x, y, w, h) = rect;
        frame.boxed(
            y,
            x,
            h,
            w,
            "border",
            &format!("Macro M{}", self.slot),
            "title",
        );
        let inner_x = x + 2;
        let inner_w = w - 4;
        let field_y = y + 2;
        frame.put(field_y - 1, inner_x, "Expression", "dim");
        frame.draw_box(
            field_y - 1,
            inner_x - 1,
            3,
            inner_w + 2,
            "border",
            "",
            "title",
            false,
        );
        let focused = self.focus == "editor";
        self.field
            .render(frame, field_y, inner_x, inner_w, focused, "text");
        frame.add_hotspot(inner_x - 1, field_y - 1, inner_w + 2, 2, "macro.field");

        let info_y = field_y + 2;
        match macro_mod::parse_expression(&self.field.text, &app.runtime.db) {
            Err(error) => {
                frame.put(
                    info_y,
                    inner_x,
                    &truncate(&format!("✖ {error}"), inner_w),
                    "bad",
                );
                frame.put(
                    info_y + 1,
                    inner_x,
                    "Syntax: text, {KC_A}, {+KC_LCTL}, {-KC_LCTL}, {KC_LCTL,KC_C}, {50}",
                    "dim",
                );
            }
            Ok(sequence) => {
                let preview = macro_mod::preview(&sequence, inner_w.max(20) as usize);
                frame.put(
                    info_y,
                    inner_x,
                    &truncate(&format!("Preview: {preview}"), inner_w),
                    "good",
                );
                frame.put(
                    info_y + 1,
                    inner_x,
                    "Syntax: text, {KC_A}, {+KC_LCTL}, {-KC_LCTL}, {KC_LCTL,KC_C}, {50}",
                    "dim",
                );
            }
        }

        let button_y = y + h - 2;
        let buttons = [
            ("Apply all", "macro.btn.apply", 11),
            ("Revert", "macro.btn.revert", 9),
            ("Clear", "macro.btn.clear", 8),
            ("Insert keycode", "macro.btn.insert", 16),
        ];
        let mut bx = x + 2;
        for (label, id, bw) in buttons {
            if bx + bw > x + w - 1 {
                break;
            }
            frame.button(
                button_y,
                bx,
                bw,
                label,
                if label == "Apply all" {
                    "selected"
                } else {
                    "field"
                },
                false,
            );
            frame.add_hotspot(bx, button_y, bw, 1, id);
            bx += bw + 1;
        }
        frame.put(
            y + h - 1,
            x + 2,
            "Ctrl+S apply · Tab switch focus · F4 insert · Esc list",
            "dim",
        );
    }
}

impl Page for MacrosPage {
    fn name(&self) -> &'static str {
        "Macros"
    }

    fn on_enter(&mut self, app: &mut App) {
        if self.synced_epoch != app.data_epoch as i64 {
            self.sync_from_app(app);
        }
        if app.state.macro_count == 0 {
            self.texts.clear();
            return;
        }
        self.slot = self.slot.min(app.state.macro_count - 1);
        if self.texts.is_empty() {
            self.sync_from_app(app);
        }
        self.load_slot();
    }

    fn render(&mut self, frame: &mut Frame, rect: Rect, app: &App) {
        let (x, y, w, h) = rect;
        frame.put(y, x, "Macros", "title");
        if !app.connected() {
            frame.put(y + 2, x, "Connect a keyboard to edit macros.", "dim");
            return;
        }
        if !app.state.macros_supported {
            frame.put(y + 2, x, "This keyboard reports no macro support.", "dim");
            return;
        }
        if self.texts.is_empty() {
            self.sync_from_app(app);
        }
        let count = self.texts.len();
        frame.put(
            y,
            x + 8,
            &format!("{count} slots · buffer {} B", app.state.macro_buffer_size),
            "dim",
        );
        let left_w = if w >= 96 { 32 } else { (w / 3).max(20) };
        let left = (x, y + 2, left_w, h - 2);
        let right = (x + left_w + 2, y + 2, w - left_w - 2, h - 2);
        self.render_list(frame, left, app);
        self.render_editor(frame, right, app);
    }

    fn handle_key(&mut self, key: &Key, app: &mut App) -> bool {
        if !app.connected() || !app.state.macros_supported {
            return false;
        }
        if self.focus == "editor" {
            match key {
                Key::Ctrl('s') => {
                    self.apply(app);
                    return true;
                }
                Key::Function(4) => {
                    self.insert_keycode(app);
                    return true;
                }
                Key::Esc | Key::Tab => {
                    self.focus = "list".to_string();
                    return true;
                }
                Key::Up | Key::Down => {
                    self.focus = "list".to_string();
                    return true;
                }
                Key::Backspace => {
                    self.field.backspace();
                    self.save_field();
                    return true;
                }
                Key::Delete => {
                    self.field.delete();
                    self.save_field();
                    return true;
                }
                Key::Left => {
                    self.field.left();
                    return true;
                }
                Key::Right => {
                    self.field.right();
                    return true;
                }
                Key::Home => {
                    self.field.home();
                    return true;
                }
                Key::End => {
                    self.field.end();
                    return true;
                }
                Key::Ctrl('u') => {
                    self.field.kill_line();
                    self.save_field();
                    return true;
                }
                Key::Char(ch) if !ch.is_control() => {
                    self.field.insert(&ch.to_string());
                    self.save_field();
                    return true;
                }
                _ => return false,
            }
        }

        match key {
            Key::Up => {
                let target = self.slot as i32 - 1;
                self.select_slot(target, app);
                true
            }
            Key::Down => {
                let target = self.slot as i32 + 1;
                self.select_slot(target, app);
                true
            }
            Key::Enter | Key::Tab => {
                self.focus = "editor".to_string();
                true
            }
            Key::Char('a') | Key::Char('A') => {
                self.apply(app);
                true
            }
            Key::Char('c') | Key::Char('C') => {
                self.clear_slot(app);
                true
            }
            Key::Char('i') | Key::Char('I') => {
                self.insert_keycode(app);
                true
            }
            Key::Char('r') | Key::Char('R') => {
                self.revert(app);
                true
            }
            _ => false,
        }
    }

    fn handle_hotspot(&mut self, id: &str, double: bool, app: &mut App) -> bool {
        if let Some(rest) = id.strip_prefix("macro.slot.") {
            if let Ok(index) = rest.parse::<usize>() {
                self.select_slot(index as i32, app);
                if double {
                    self.focus = "editor".to_string();
                }
                return true;
            }
        }
        match id {
            "macro.field" => {
                self.focus = "editor".to_string();
                true
            }
            "macro.btn.apply" => {
                self.apply(app);
                true
            }
            "macro.btn.revert" => {
                self.revert(app);
                true
            }
            "macro.btn.clear" => {
                self.clear_slot(app);
                true
            }
            "macro.btn.insert" => {
                self.insert_keycode(app);
                true
            }
            _ => false,
        }
    }

    fn on_wheel(&mut self, direction: i32, _mx: i32, _my: i32, app: &mut App) -> bool {
        let target = self.slot as i32 + direction;
        self.select_slot(target, app);
        true
    }

    fn hints(&self) -> String {
        if self.focus == "editor" {
            "Editing expression · Ctrl+S apply · F4 insert keycode · Esc/Tab slot list".to_string()
        } else {
            "↑↓ slot · Enter edit · A apply · I insert · C clear · R revert".to_string()
        }
    }

    fn as_any_mut(&mut self) -> &mut dyn Any {
        self
    }
}

// ---------------------------------------------------------------------------
// Lighting & custom page
// ---------------------------------------------------------------------------

#[derive(Clone, Debug)]
pub struct MenuRow {
    pub kind: String,
    pub label: String,
    pub depth: usize,
    pub control: Option<MenuControl>,
}

pub struct LightingPage {
    pub offset: i32,
    pub focus: usize,
    pub rows: Vec<MenuRow>,
    pub visible_controls: Vec<MenuControl>,
    pub epoch: i64,
    pub bar_rects: HashMap<usize, (i32, i32)>,
}

impl LightingPage {
    pub fn new() -> Self {
        Self {
            offset: 0,
            focus: 0,
            rows: Vec::new(),
            visible_controls: Vec::new(),
            epoch: -1,
            bar_rects: HashMap::new(),
        }
    }

    fn control_from(&self, obj: &serde_json::Map<String, Value>, depth: usize) -> MenuControl {
        let content = obj.get("content").and_then(|v| v.as_array());
        let mut ident = String::new();
        let mut channel = -1i32;
        let mut value_id = -1i32;
        if let Some(content) = content {
            if content.len() >= 3 {
                ident = content[0].as_str().unwrap_or("").to_string();
                if ident.is_empty() {
                    ident = content[0].to_string();
                }
                channel = option_int(&content[1]).unwrap_or(-1) as i32;
                value_id = option_int(&content[2]).unwrap_or(-1) as i32;
            } else if content.len() == 1 {
                ident = content[0].as_str().unwrap_or("").to_string();
                if ident.is_empty() {
                    ident = content[0].to_string();
                }
            }
        }
        let options = obj
            .get("options")
            .and_then(|v| v.as_array())
            .cloned()
            .unwrap_or_default();
        MenuControl {
            label: obj
                .get("label")
                .and_then(|v| v.as_str())
                .unwrap_or("")
                .to_string(),
            kind: obj
                .get("type")
                .and_then(|v| v.as_str())
                .unwrap_or("")
                .to_string(),
            ident,
            channel,
            value_id,
            options,
            show_if: obj
                .get("showIf")
                .and_then(|v| v.as_str())
                .unwrap_or("")
                .to_string(),
            depth,
        }
    }

    fn walk_controls(&self, obj: &serde_json::Map<String, Value>, out: &mut Vec<MenuControl>) {
        let Some(content) = obj.get("content").and_then(|v| v.as_array()) else {
            return;
        };
        for child in content {
            let Some(child) = child.as_object() else {
                continue;
            };
            if child.contains_key("type") {
                out.push(self.control_from(child, 0));
            } else if child.contains_key("content") {
                self.walk_controls(child, out);
            }
        }
    }

    fn all_controls(&self, app: &App) -> Vec<MenuControl> {
        let mut controls = Vec::new();
        for menu in &app.definition.raw_menus {
            if let Some(obj) = menu.as_object() {
                self.walk_controls(obj, &mut controls);
            }
        }
        controls
    }

    fn ensure_values(&mut self, app: &mut App) {
        if app.client.is_none() || !app.valid() {
            return;
        }
        let controls = self.all_controls(app);
        for control in controls {
            if control.channel < 0 || control.value_id < 0 {
                continue;
            }
            let key = (control.channel as u8, control.value_id as u8);
            if app.custom_values.contains_key(&key) {
                continue;
            }
            let mut value = match app.client.as_mut() {
                Some(client) => client
                    .get_custom_value(key.0, key.1, control.expected(), 0.45)
                    .unwrap_or_else(|_| vec![0u8; control.expected()]),
                None => vec![0u8; control.expected()],
            };
            value.resize(control.expected(), 0);
            app.custom_values.insert(key, value);
        }
    }

    fn value_bytes(&self, app: &App, control: &MenuControl) -> Vec<u8> {
        if control.ident == "id_firmware_version" && (control.channel < 0 || control.value_id < 0) {
            return app.state.firmware_version.to_be_bytes().to_vec();
        }
        if control.channel < 0 || control.value_id < 0 {
            return vec![0u8; control.expected()];
        }
        let key = (control.channel as u8, control.value_id as u8);
        let mut value = app.custom_values.get(&key).cloned().unwrap_or_default();
        if value.len() < control.expected() {
            value.resize(control.expected(), 0);
        }
        value
    }

    fn value(&self, app: &App, control: &MenuControl) -> u32 {
        numeric_value(&self.value_bytes(app, control))
    }

    fn show_values(&self, app: &App) -> HashMap<String, i64> {
        let mut values = HashMap::new();
        values.insert(
            "id_firmware_version".to_string(),
            app.state.firmware_version as i64,
        );
        for ((channel, value_id), value) in &app.custom_values {
            values.insert(
                format!("id_unknown_{channel}_{value_id}"),
                numeric_value(value) as i64,
            );
        }
        for control in self.all_controls(app) {
            if !control.ident.is_empty() {
                values.insert(control.ident.clone(), self.value(app, &control) as i64);
            }
        }
        values
    }

    fn flatten(&self, app: &App) -> Vec<MenuRow> {
        let mut rows = Vec::new();
        let values = self.show_values(app);

        let allowed = |obj: &serde_json::Map<String, Value>| -> bool {
            let expression = obj.get("showIf").and_then(|v| v.as_str()).unwrap_or("");
            if expression.trim().is_empty() {
                return true;
            }
            let (visible, ok) = evaluate_show_if(expression, &values);
            if ok {
                visible
            } else {
                true
            }
        };

        fn visit(
            page: &LightingPage,
            rows: &mut Vec<MenuRow>,
            obj: &serde_json::Map<String, Value>,
            depth: usize,
            allowed: &dyn Fn(&serde_json::Map<String, Value>) -> bool,
        ) {
            let Some(content) = obj.get("content").and_then(|v| v.as_array()) else {
                return;
            };
            for child in content {
                let Some(child) = child.as_object() else {
                    continue;
                };
                if child.contains_key("type") {
                    if !allowed(child) {
                        continue;
                    }
                    let control = page.control_from(child, depth);
                    rows.push(MenuRow {
                        kind: "control".to_string(),
                        label: control.label.clone(),
                        depth,
                        control: Some(control),
                    });
                } else if child.contains_key("content") {
                    if !allowed(child) {
                        continue;
                    }
                    let label = child
                        .get("label")
                        .and_then(|v| v.as_str())
                        .unwrap_or("")
                        .to_string();
                    if !label.is_empty() {
                        rows.push(MenuRow {
                            kind: "group".to_string(),
                            label,
                            depth,
                            control: None,
                        });
                    }
                    visit(page, rows, child, depth + 1, allowed);
                }
            }
        }

        for menu in &app.definition.raw_menus {
            let Some(obj) = menu.as_object() else {
                continue;
            };
            if !allowed(obj) {
                continue;
            }
            let label = obj
                .get("label")
                .and_then(|v| v.as_str())
                .unwrap_or("")
                .to_string();
            if !label.is_empty() {
                rows.push(MenuRow {
                    kind: "group".to_string(),
                    label,
                    depth: 0,
                    control: None,
                });
            }
            visit(self, &mut rows, obj, 1, &allowed);
        }
        rows
    }

    fn set_value(&mut self, app: &mut App, control: &MenuControl, value: u32) {
        if app.client.is_none() {
            return;
        }
        let width = control.expected();
        let payload = byte_string(value, width);
        let result = match app.client.as_mut() {
            Some(client) => {
                client.set_custom_value(control.channel as u8, control.value_id as u8, &payload)
            }
            None => Ok(()),
        };
        match result {
            Ok(()) => {
                app.custom_values
                    .insert((control.channel as u8, control.value_id as u8), payload);
                if !control.ident.is_empty() {
                    app.schedule_custom_save();
                }
            }
            Err(error) => app.set_status(&error.0, "bad"),
        }
    }

    fn dropdown_options(control: &MenuControl) -> Vec<(String, i64)> {
        let mut out = Vec::new();
        for (index, option) in control.options.iter().enumerate() {
            if let Some(values) = option.as_array() {
                let text = values
                    .first()
                    .map(|v| {
                        v.as_str()
                            .map(|s| s.to_string())
                            .unwrap_or_else(|| v.to_string())
                    })
                    .unwrap_or_else(|| index.to_string());
                let value = values.get(1).and_then(option_int).unwrap_or(index as i64);
                out.push((text, value));
            } else {
                let text = option
                    .as_str()
                    .map(|value| value.to_string())
                    .unwrap_or_else(|| option.to_string());
                out.push((text, index as i64));
            }
        }
        out
    }

    fn adjust(&mut self, app: &mut App, control: &MenuControl, delta: i32) {
        match control.kind.as_str() {
            "range" => {
                let minimum = control.options.first().and_then(option_int).unwrap_or(0);
                let maximum = control.options.get(1).and_then(option_int).unwrap_or(255);
                let value =
                    (self.value(app, control) as i64 + delta as i64).clamp(minimum, maximum) as u32;
                self.set_value(app, control, value);
            }
            "dropdown" => {
                let options = Self::dropdown_options(control);
                if options.is_empty() {
                    return;
                }
                let current = self.value(app, control) as i64;
                let index = options
                    .iter()
                    .position(|(_text, value)| *value == current)
                    .unwrap_or(0);
                let next = (index as i32 + delta).rem_euclid(options.len() as i32) as usize;
                self.set_value(app, control, options[next].1 as u32);
            }
            "toggle" => {
                let off = control.options.first().and_then(option_int).unwrap_or(0);
                let on = control.options.get(1).and_then(option_int).unwrap_or(1);
                let current = self.value(app, control) as i64;
                let value = if current != on { on } else { off };
                self.set_value(app, control, value as u32);
            }
            "color" => {
                let value = self.value_bytes(app, control);
                let hue = value.first().copied().unwrap_or(0) as i32;
                let sat = value.get(1).copied().unwrap_or(0) as u32;
                let hue = (hue + delta * 5).clamp(0, 255) as u32;
                self.set_value(app, control, (hue << 8) | sat);
            }
            "button" => {
                let value = control.options.first().and_then(option_int).unwrap_or(1);
                self.set_value(app, control, value as u32);
            }
            _ => {}
        }
    }

    fn adjust_color_sat(&mut self, app: &mut App, control: &MenuControl, delta: i32) {
        let value = self.value_bytes(app, control);
        let hue = value.first().copied().unwrap_or(0) as u32;
        let sat = value.get(1).copied().unwrap_or(0) as i32;
        let sat = (sat + delta * 5).clamp(0, 255) as u32;
        self.set_value(app, control, (hue << 8) | sat);
    }

    fn activate(&mut self, app: &mut App, control: &MenuControl) {
        match control.kind.as_str() {
            "toggle" | "button" | "dropdown" | "range" => self.adjust(app, control, 1),
            "keycode" => {
                let current = self.value(app, control) as u16;
                let picker = KeycodePickerModal::new(
                    &app.runtime.db,
                    PickTarget::Lighting {
                        control: control.clone(),
                    },
                    current,
                    app.protocol(),
                    "Choose keycode",
                );
                app.open_modal(Box::new(picker));
            }
            _ => {}
        }
    }

    fn render_control(
        &mut self,
        frame: &mut Frame,
        x: i32,
        y: i32,
        w: i32,
        app: &App,
        control: &MenuControl,
        focused: bool,
        index: usize,
    ) {
        let base_style = if focused { "selected" } else { "text" };
        if focused {
            frame.fill(y, x + 1, 1, w - 2, ' ', "selected");
        }
        let label_w = (w / 4).clamp(16, 28);
        frame.put(
            y,
            x + 2,
            &pad_text(&truncate(&control.label, label_w), label_w, "left"),
            base_style,
        );
        let vx = x + 2 + label_w + 2;
        let vw = x + w - 2 - vx;
        if vw < 6 {
            return;
        }

        match control.kind.as_str() {
            "range" => {
                let minimum = control.options.first().and_then(option_int).unwrap_or(0);
                let maximum = control.options.get(1).and_then(option_int).unwrap_or(255);
                let value = (self.value(app, control) as i64).clamp(minimum, maximum);
                frame.put(y, vx, "‹", if focused { "accent" } else { "dim" });
                frame.put(
                    y,
                    vx + 2,
                    &pad_text(&value.to_string(), 5, "right"),
                    base_style,
                );
                let bar_x = vx + 8;
                let bar_w = (vw - 12).max(4);
                self.bar_rects.insert(index, (bar_x, bar_w));
                let ratio = (value - minimum) as f64 / (maximum - minimum).max(1) as f64;
                let filled = (bar_w as f64 * ratio).round() as i32;
                let bar = format!(
                    "{}{}",
                    "█".repeat(filled.max(0) as usize),
                    "░".repeat((bar_w - filled).max(0) as usize)
                );
                frame.put(
                    y,
                    bar_x,
                    &bar,
                    if focused { "bar_fill" } else { "bar_empty" },
                );
                frame.put(y, x + w - 5, "›", if focused { "accent" } else { "dim" });
                frame.add_hotspot(vx, y, 2, 1, format!("light.range.{index}.minus"));
                frame.add_hotspot(x + w - 5, y, 2, 1, format!("light.range.{index}.plus"));
                frame.add_hotspot(bar_x, y, bar_w, 1, format!("light.range.{index}.bar"));
            }
            "dropdown" => {
                let options = Self::dropdown_options(control);
                let current = self.value(app, control) as i64;
                let position = options
                    .iter()
                    .position(|(_text, value)| *value == current)
                    .unwrap_or(0);
                let text = options
                    .get(position)
                    .map(|(text, _)| text.clone())
                    .unwrap_or_else(|| current.to_string());
                frame.put(y, vx, "‹", if focused { "accent" } else { "dim" });
                frame.put(
                    y,
                    vx + 2,
                    &pad_text(&truncate(&text, vw - 6), vw - 6, "center"),
                    base_style,
                );
                frame.put(y, x + w - 4, "›", if focused { "accent" } else { "dim" });
                frame.add_hotspot(vx, y, 2, 1, format!("light.drop.{index}.prev"));
                frame.add_hotspot(x + w - 4, y, 2, 1, format!("light.drop.{index}.next"));
            }
            "toggle" => {
                let value = self.value(app, control);
                let on = control.options.get(1).and_then(option_int).unwrap_or(1) as u32;
                let checked = value == on;
                frame.put(
                    y,
                    vx,
                    &format!(
                        "[{}] {}",
                        if checked { "x" } else { " " },
                        if checked { "Enabled" } else { "Disabled" }
                    ),
                    base_style,
                );
                frame.add_hotspot(vx, y, vw.min(20), 1, format!("light.toggle.{index}"));
            }
            "color" => {
                let value = self.value_bytes(app, control);
                let hue = value.first().copied().unwrap_or(0);
                let sat = value.get(1).copied().unwrap_or(0);
                frame.put(y, vx, "H", base_style);
                frame.put(y, vx + 2, "‹", if focused { "accent" } else { "dim" });
                frame.put(y, vx + 3, &format!("{hue:3}"), base_style);
                frame.put(y, vx + 6, "›", if focused { "accent" } else { "dim" });
                frame.put(y, vx + 9, "S", base_style);
                frame.put(y, vx + 11, "‹", if focused { "accent" } else { "dim" });
                frame.put(y, vx + 12, &format!("{sat:3}"), base_style);
                frame.put(y, vx + 15, "›", if focused { "accent" } else { "dim" });
                frame.add_hotspot(vx + 2, y, 1, 1, format!("light.color.{index}.hminus"));
                frame.add_hotspot(vx + 6, y, 1, 1, format!("light.color.{index}.hplus"));
                frame.add_hotspot(vx + 11, y, 1, 1, format!("light.color.{index}.sminus"));
                frame.add_hotspot(vx + 15, y, 1, 1, format!("light.color.{index}.splus"));
            }
            "button" => {
                frame.put(y, vx, "[ Press ]", if focused { "accent" } else { "text" });
                frame.add_hotspot(vx, y, 9, 1, format!("light.button.{index}"));
            }
            "keycode" => {
                let value = self.value(app, control) as u16;
                let label = label_for(app, value);
                let width = vw.min(label.chars().count() as i32 + 4);
                frame.put(
                    y,
                    vx,
                    &pad_text(&format!("[ {label} ]"), width, "left"),
                    if focused { "accent" } else { "text" },
                );
                frame.add_hotspot(vx, y, width, 1, format!("light.keycode.{index}"));
            }
            "label" => {
                let text = if !control.ident.is_empty() && control.channel >= 0 {
                    decode_label_text(&self.value_bytes(app, control))
                } else if !control.ident.is_empty() {
                    control.ident.clone()
                } else {
                    String::new()
                };
                frame.put(y, vx, &truncate(&text, vw), base_style);
            }
            _ => {
                frame.put(y, vx, &format!("[{}]", control.kind), "dim");
            }
        }
    }

    fn render_rows(&mut self, frame: &mut Frame, rect: Rect, app: &App) {
        let (x, y, w, h) = rect;
        frame.boxed(y, x, h, w, "border", "Controls", "title");
        let body_y = y + 1;
        let body_h = h - 2;
        let total = self.rows.len() as i32;
        self.offset = self.offset.clamp(0, (total - body_h).max(0));
        let focused_control = self.visible_controls.get(self.focus).cloned();
        let mut control_index = 0usize;
        for (row_index, row) in self.rows.clone().iter().enumerate() {
            let row_y = body_y + row_index as i32 - self.offset;
            if row_y < body_y || row_y >= body_y + body_h {
                if row.kind == "control" {
                    control_index += 1;
                }
                continue;
            }
            if row.kind == "group" {
                let indent = 2 + row.depth as i32 * 2;
                frame.put(
                    row_y,
                    x + indent,
                    &truncate(&row.label, w - indent - 2),
                    "group",
                );
                continue;
            }
            let Some(control) = row.control.as_ref() else {
                continue;
            };
            let focused = focused_control
                .as_ref()
                .map(|focused_control| focused_control.key() == control.key())
                .unwrap_or(false);
            frame.add_hotspot(x + 1, row_y, w - 2, 1, format!("light.row.{control_index}"));
            self.render_control(frame, x, row_y, w, app, control, focused, control_index);
            control_index += 1;
        }
        frame.scrollbar(
            body_y,
            x + w - 2,
            body_h,
            self.offset,
            total,
            body_h,
            "accent",
        );
        frame.put(
            y + h - 1,
            x + 2,
            "↑↓ control · ←→ adjust · Enter activate · S/H saturation · wheel scroll",
            "dim",
        );
    }

    fn selected_control(&self) -> Option<&MenuControl> {
        self.visible_controls.get(self.focus)
    }

    fn focus_control(&mut self, index: usize) {
        self.focus = index.min(self.visible_controls.len().saturating_sub(1));
    }

    fn ensure_focus_visible(&mut self) {
        let target = self.visible_controls.get(self.focus).map(|c| c.key());
        let Some(target) = target else {
            return;
        };
        let mut control_index = 0usize;
        for (index, row) in self.rows.iter().enumerate() {
            if row.kind != "control" {
                continue;
            }
            let Some(control) = row.control.as_ref() else {
                continue;
            };
            if control.key() == target {
                if index < self.offset as usize {
                    self.offset = index as i32;
                } else if index >= self.offset as usize + 14 {
                    self.offset = index as i32 - 13;
                }
                return;
            }
            control_index += 1;
        }
        let _ = control_index;
    }
}

impl Page for LightingPage {
    fn name(&self) -> &'static str {
        "Lighting"
    }

    fn on_enter(&mut self, app: &mut App) {
        if self.epoch != app.data_epoch as i64 {
            self.ensure_values(app);
            self.epoch = app.data_epoch as i64;
        }
    }

    fn render(&mut self, frame: &mut Frame, rect: Rect, app: &App) {
        let (x, y, w, h) = rect;
        frame.put(y, x, "Lighting & Custom", "title");
        if !app.connected() {
            frame.put(
                y + 2,
                x,
                "Connect a keyboard to see its lighting and custom controls.",
                "dim",
            );
            return;
        }
        if !app.valid() {
            let error = if app.definition.error.is_empty() {
                "No definition.".to_string()
            } else {
                app.definition.error.clone()
            };
            frame.put(y + 2, x, &truncate(&error, w), "bad");
            return;
        }
        self.rows = self.flatten(app);
        self.visible_controls = self
            .rows
            .iter()
            .filter(|row| row.kind == "control")
            .filter_map(|row| row.control.clone())
            .collect();
        if self.visible_controls.is_empty() {
            frame.put(
                y + 2,
                x,
                "This keyboard has no custom menus in its definition.",
                "dim",
            );
            return;
        }
        frame.put(
            y,
            x + 22,
            &format!(
                "{} controls · changes save automatically",
                self.visible_controls.len()
            ),
            "dim",
        );
        let panel = (x, y + 2, w, h - 2);
        self.render_rows(frame, panel, app);
        self.focus = self.focus.min(self.visible_controls.len() - 1);
    }

    fn handle_key(&mut self, key: &Key, app: &mut App) -> bool {
        if !app.connected() || !app.valid() {
            return false;
        }
        match key {
            Key::Up => {
                self.focus = self.focus.saturating_sub(1);
                self.ensure_focus_visible();
                return true;
            }
            Key::Down => {
                self.focus = (self.focus + 1).min(self.visible_controls.len().saturating_sub(1));
                self.ensure_focus_visible();
                return true;
            }
            _ => {}
        }
        let control = self.selected_control().cloned();
        let Some(control) = control else {
            return false;
        };
        match key {
            Key::Left => {
                self.adjust(app, &control, -1);
                true
            }
            Key::Right => {
                self.adjust(app, &control, 1);
                true
            }
            Key::Home => {
                if control.kind == "range" {
                    if let Some(minimum) = control.options.first().and_then(option_int) {
                        self.set_value(app, &control, minimum.max(0) as u32);
                    }
                }
                true
            }
            Key::End => {
                if control.kind == "range" {
                    if let Some(maximum) = control.options.get(1).and_then(option_int) {
                        self.set_value(app, &control, maximum.max(0) as u32);
                    }
                }
                true
            }
            Key::Enter => {
                self.activate(app, &control);
                true
            }
            Key::Char('h') | Key::Char('H') if control.kind == "color" => {
                self.adjust(app, &control, -1);
                true
            }
            Key::Char('s') | Key::Char('S') if control.kind == "color" => {
                self.adjust_color_sat(app, &control, -1);
                true
            }
            Key::PageUp => {
                self.offset = (self.offset - 5).max(0);
                true
            }
            Key::PageDown => {
                self.offset += 5;
                true
            }
            _ => false,
        }
    }

    fn handle_hotspot(&mut self, id: &str, _double: bool, app: &mut App) -> bool {
        if let Some(rest) = id.strip_prefix("light.row.") {
            if let Ok(index) = rest.parse::<usize>() {
                self.focus_control(index);
                return true;
            }
        }
        let parse = |rest: &str| -> Option<(usize, String)> {
            let mut parts = rest.splitn(2, '.');
            let index = parts.next()?.parse::<usize>().ok()?;
            Some((index, parts.next().unwrap_or("").to_string()))
        };
        if let Some(rest) = id.strip_prefix("light.range.") {
            if let Some((index, action)) = parse(rest) {
                let Some(control) = self.visible_controls.get(index).cloned() else {
                    return true;
                };
                match action.as_str() {
                    "minus" => self.adjust(app, &control, -1),
                    "plus" => self.adjust(app, &control, 1),
                    "bar" => {
                        let minimum = control.options.first().and_then(option_int).unwrap_or(0);
                        let maximum = control.options.get(1).and_then(option_int).unwrap_or(255);
                        let span = (self.last_bar_width(index).max(1) - 1) as f64;
                        let ratio =
                            ((app.mouse_x - self.last_bar_x(index)) as f64 / span).clamp(0.0, 1.0);
                        let value =
                            (minimum as f64 + ratio * (maximum - minimum) as f64).round() as u32;
                        self.set_value(app, &control, value);
                    }
                    _ => {}
                }
                return true;
            }
        }
        if let Some(rest) = id.strip_prefix("light.drop.") {
            if let Some((index, action)) = parse(rest) {
                if let Some(control) = self.visible_controls.get(index).cloned() {
                    self.adjust(app, &control, if action == "prev" { -1 } else { 1 });
                }
                return true;
            }
        }
        if let Some(rest) = id.strip_prefix("light.toggle.") {
            if let Ok(index) = rest.parse::<usize>() {
                if let Some(control) = self.visible_controls.get(index).cloned() {
                    self.adjust(app, &control, 1);
                }
                return true;
            }
        }
        if let Some(rest) = id.strip_prefix("light.color.") {
            if let Some((index, action)) = parse(rest) {
                if let Some(control) = self.visible_controls.get(index).cloned() {
                    match action.as_str() {
                        "hminus" => self.adjust(app, &control, -1),
                        "hplus" => self.adjust(app, &control, 1),
                        "sminus" => self.adjust_color_sat(app, &control, -1),
                        "splus" => self.adjust_color_sat(app, &control, 1),
                        _ => {}
                    }
                }
                return true;
            }
        }
        if let Some(rest) = id.strip_prefix("light.button.") {
            if let Ok(index) = rest.parse::<usize>() {
                if let Some(control) = self.visible_controls.get(index).cloned() {
                    self.adjust(app, &control, 1);
                }
                return true;
            }
        }
        if let Some(rest) = id.strip_prefix("light.keycode.") {
            if let Ok(index) = rest.parse::<usize>() {
                if let Some(control) = self.visible_controls.get(index).cloned() {
                    self.activate(app, &control);
                }
                return true;
            }
        }
        false
    }

    fn on_wheel(&mut self, direction: i32, _mx: i32, _my: i32, app: &mut App) -> bool {
        let control = self.selected_control().cloned();
        if let Some(control) = control {
            if matches!(control.kind.as_str(), "range" | "dropdown" | "color") {
                self.adjust(
                    app,
                    &control,
                    direction * if control.kind == "range" { 5 } else { 1 },
                );
                return true;
            }
        }
        self.offset = (self.offset + direction).max(0);
        true
    }

    fn hints(&self) -> String {
        "↑↓ control · ←→ adjust · Enter activate · wheel adjust/scroll".to_string()
    }

    fn as_any_mut(&mut self) -> &mut dyn Any {
        self
    }
}

impl LightingPage {
    fn last_bar_x(&self, index: usize) -> i32 {
        self.bar_rects.get(&index).map(|rect| rect.0).unwrap_or(0)
    }

    fn last_bar_width(&self, index: usize) -> i32 {
        self.bar_rects.get(&index).map(|rect| rect.1).unwrap_or(1)
    }
}

// ---------------------------------------------------------------------------
// Tester page
// ---------------------------------------------------------------------------

pub struct TesterPage {
    pub pressed: HashSet<(i32, i32)>,
    /// Keys that were pressed at least once and stay lit after release.
    pub tested: HashSet<(i32, i32)>,
    pub paused: bool,
    pub last_poll: Option<Instant>,
    pub error: String,
}

impl TesterPage {
    pub fn new() -> Self {
        Self {
            pressed: HashSet::new(),
            tested: HashSet::new(),
            paused: true,
            last_poll: None,
            error: String::new(),
        }
    }

    fn toggle_pause(&mut self, app: &mut App) {
        if self.paused {
            if !app.connected() || !app.valid() {
                app.set_status("Connect a keyboard with a definition first.", "warn");
                return;
            }
            self.paused = false;
            self.error.clear();
            self.last_poll = None;
            app.set_status(
                "Matrix test running. Keyboard shortcuts are ignored.",
                "info",
            );
        } else {
            self.paused = true;
            app.set_status("Matrix test paused.", "info");
        }
    }

    fn clear_pressed(&mut self) {
        self.pressed.clear();
        self.tested.clear();
    }
}

impl Page for TesterPage {
    fn name(&self) -> &'static str {
        "Tester"
    }

    fn on_enter(&mut self, app: &mut App) {
        self.paused = true;
        self.pressed.clear();
        self.tested.clear();
        self.error.clear();
        self.last_poll = None;
        app.set_status(
            "Matrix test paused. Press P or click Resume to start.",
            "info",
        );
    }

    fn poll(&mut self, app: &mut App) {
        let now = Instant::now();
        if self.paused {
            return;
        }
        if let Some(last) = self.last_poll {
            if now.duration_since(last) < Duration::from_millis(120) {
                return;
            }
        }
        self.last_poll = Some(now);
        if app.client.is_none() || !app.valid() || !app.connected() {
            self.paused = true;
            return;
        }
        let rows = app.rows;
        let cols = app.cols;
        if rows == 0 || cols == 0 {
            return;
        }
        let bytes_per_row = (cols + 7) / 8;
        let total_bytes = rows * bytes_per_row;
        let mut data = Vec::new();
        let protocol = app.protocol();
        let client = app.client.as_mut().unwrap();
        let result: Result<(), ViaError> = (|| {
            if protocol >= 12 {
                let rows_per_query = (28 / bytes_per_row.max(1)).max(1);
                let mut row = 0;
                while row < rows {
                    let chunk = client.read_matrix_state(row as u8, 0.25)?;
                    if chunk.is_empty() {
                        break;
                    }
                    let wanted = 28.min(total_bytes.saturating_sub(data.len()));
                    data.extend_from_slice(&chunk[..chunk.len().min(wanted)]);
                    row += rows_per_query;
                }
            } else {
                data.extend(client.read_matrix_state(0, 0.25)?);
            }
            Ok(())
        })();
        if let Err(error) = result {
            self.error = error.0.clone();
            self.paused = true;
            app.set_status(&error.0, "bad");
            return;
        }
        let mut pressed = HashSet::new();
        for row in 0..rows {
            for col in 0..cols {
                let byte_index = row * bytes_per_row + (bytes_per_row - 1 - col / 8);
                let bit = col % 8;
                if byte_index >= data.len() {
                    continue;
                }
                if (data[byte_index] >> bit) & 1 == 1 {
                    pressed.insert((row as i32, col as i32));
                }
            }
        }
        for key in &pressed {
            if !self.pressed.contains(key) {
                self.tested.insert(*key);
            }
        }
        if pressed != self.pressed {
            self.pressed = pressed;
        }
    }

    fn render(&mut self, frame: &mut Frame, rect: Rect, app: &App) {
        let (x, y, w, h) = rect;
        frame.put(y, x, "Matrix tester", "title");
        if !app.connected() || !app.valid() {
            frame.put(
                y + 2,
                x,
                "Connect a keyboard with a definition to test its matrix.",
                "dim",
            );
            return;
        }
        let (status, style) = if self.paused {
            ("PAUSED", "warn")
        } else {
            ("LIVE", "good")
        };
        frame.put(y, x + 15, status, style);
        frame.put(
            y,
            x + 22,
            &format!(
                "{} pressed · {} tested · {}×{}",
                self.pressed.len(),
                self.tested.len(),
                app.rows,
                app.cols
            ),
            "dim",
        );
        if !self.error.is_empty() {
            frame.put(y, x + w - 40, &truncate(&self.error, 38), "bad");
        }

        let grid_y = y + 2;
        let available_w = w - 7;
        let cell_w = (available_w / app.cols.max(1) as i32 - 1).clamp(3, 8);
        let cell_h = 2;
        let grid_w = app.cols as i32 * (cell_w + 1);
        let grid_x = x + 5 + ((available_w - grid_w) / 2).max(0);
        // Only label matrix positions that the current layout actually uses.
        // Firmware keymaps can keep stale values in unused positions, which
        // would otherwise show phantom keys (for example a leftover Left Win).
        let used = app.definition.layout.visible_matrix_positions(&app.options);
        for row in 0..app.rows {
            let ry = grid_y + row as i32 * cell_h;
            frame.put(ry, x, &format!("R{row}"), "dim");
            for col in 0..app.cols {
                let cx = grid_x + col as i32 * (cell_w + 1);
                let key = (row as i32, col as i32);
                let is_pressed = self.pressed.contains(&key);
                let style = if is_pressed {
                    "pressed"
                } else if self.tested.contains(&key) {
                    "tested"
                } else if (row + col) % 2 == 1 {
                    "key_mod"
                } else {
                    "key_alpha"
                };
                let label = self.matrix_key_label(app, row, col, &used);
                let text = pad_text(&truncate(&label, cell_w), cell_w, "center");
                frame.put(ry, cx, &text, style);
                frame.add_hotspot(cx, ry, cell_w, 1, format!("tester.{row}.{col}"));
            }
        }
        let grid_h = app.rows as i32 * cell_h;
        if grid_y + grid_h < y + h {
            let help = if self.paused {
                "Keys stay lit after release · P resume · R clear"
            } else {
                "Keyboard input ignored · click Pause to stop"
            };
            frame.put(y + h - 2, x + 2, help, "dim");
        }
        let button_y = y + h - 2;
        let pause_w = 13;
        let clear_w = 8;
        let pause_x = x + w - 1 - pause_w - clear_w - 2;
        let clear_x = x + w - 1 - clear_w;
        frame.button(
            button_y,
            pause_x,
            pause_w,
            if self.paused { "Resume" } else { "Pause" },
            "field",
            false,
        );
        frame.button(button_y, clear_x, clear_w, "Clear", "field", false);
        frame.add_hotspot(pause_x, button_y, pause_w, 1, "tester.pause");
        frame.add_hotspot(clear_x, button_y, clear_w, 1, "tester.clear");
    }

    fn handle_key(&mut self, key: &Key, app: &mut App) -> bool {
        if !self.paused {
            // While the matrix is live, every keystroke belongs to the test.
            // Pause with the on-screen button so no key is swallowed here.
            return true;
        }
        match key {
            Key::Char('p') | Key::Char('P') => {
                self.toggle_pause(app);
                true
            }
            Key::Char('r') | Key::Char('R') => {
                self.clear_pressed();
                true
            }
            _ => false,
        }
    }

    fn handle_hotspot(&mut self, id: &str, _double: bool, app: &mut App) -> bool {
        match id {
            "tester.pause" => {
                self.toggle_pause(app);
                true
            }
            "tester.clear" => {
                self.clear_pressed();
                true
            }
            _ => id.starts_with("tester."),
        }
    }

    fn on_wheel(&mut self, _direction: i32, _mx: i32, _my: i32, _app: &mut App) -> bool {
        false
    }

    fn hints(&self) -> String {
        if self.paused {
            "P resume · R clear · lit keys stay marked · 8 Hz".to_string()
        } else {
            "Keyboard input ignored · click Pause to stop".to_string()
        }
    }

    fn captures_keyboard(&self, app: &App) -> bool {
        !self.paused && app.connected() && app.valid()
    }

    fn as_any_mut(&mut self) -> &mut dyn Any {
        self
    }
}

impl TesterPage {
    fn matrix_key_label(
        &self,
        app: &App,
        row: usize,
        col: usize,
        used: &HashSet<(i32, i32)>,
    ) -> String {
        if app.keymap.is_empty() || !app.valid() {
            return String::new();
        }
        if !used.contains(&(row as i32, col as i32)) {
            return String::new();
        }
        let layer = app
            .keymap_page_layer
            .min(app.keymap.len().saturating_sub(1));
        let index = row * app.cols + col;
        if let Some(values) = app.keymap.get(layer) {
            if let Some(value) = values.get(index) {
                if *value == 0 {
                    return String::new();
                }
                return label_for(app, *value);
            }
        }
        String::new()
    }
}

// ---------------------------------------------------------------------------
// Settings page
// ---------------------------------------------------------------------------

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum SettingsAction {
    Connect,
    Demo,
    ReloadState,
    ReloadDefinition,
    ImportDefinition,
    SaveLayout,
    LoadLayout,
    ResetKeymap,
    ResetEeprom,
    Bootloader,
    ProtocolLog,
    Help,
}

pub struct SettingsPage {
    pub focus: usize,
    pub offset: usize,
    pub action_offset: usize,
    pub action_cols: usize,
}

impl SettingsPage {
    pub fn new() -> Self {
        Self {
            focus: 0,
            offset: 0,
            action_offset: 0,
            action_cols: 1,
        }
    }

    fn actions(&self, app: &App) -> Vec<(&'static str, SettingsAction, bool)> {
        let connected = app.connected();
        let valid = app.valid();
        vec![
            ("Connect / rescan", SettingsAction::Connect, true),
            ("Demo keyboard", SettingsAction::Demo, true),
            ("Reload state", SettingsAction::ReloadState, connected),
            (
                "Reload definition",
                SettingsAction::ReloadDefinition,
                connected,
            ),
            ("Import definition…", SettingsAction::ImportDefinition, true),
            (
                "Save layout…",
                SettingsAction::SaveLayout,
                connected && valid,
            ),
            (
                "Load layout…",
                SettingsAction::LoadLayout,
                connected && valid,
            ),
            (
                "Reset keymap…",
                SettingsAction::ResetKeymap,
                connected && valid,
            ),
            (
                "Reset EEPROM…",
                SettingsAction::ResetEeprom,
                connected && valid,
            ),
            ("Bootloader…", SettingsAction::Bootloader, connected),
            ("Protocol log", SettingsAction::ProtocolLog, true),
            ("Help", SettingsAction::Help, true),
        ]
    }

    fn run_action(&mut self, index: usize, app: &mut App) {
        let actions = self.actions(app);
        let Some((_label, action, enabled)) = actions.get(index).copied() else {
            return;
        };
        if !enabled {
            return;
        }
        match action {
            SettingsAction::Connect => app.open_device_picker(),
            SettingsAction::Demo => app.connect_demo(),
            SettingsAction::ReloadState => app.reload_from_device(),
            SettingsAction::ReloadDefinition => app.reload_definition(),
            SettingsAction::ImportDefinition => app.load_definition_prompt(),
            SettingsAction::SaveLayout => app.save_layout_prompt(),
            SettingsAction::LoadLayout => app.load_layout_prompt(),
            SettingsAction::ResetKeymap => app.open_modal(Box::new(ConfirmModal::new(
                "Reset keymap",
                "Write the keyboard's default keymap to all layers? This cannot be undone unless you saved a layout file.",
                ConfirmAction::ResetKeymap,
                "Reset keymap",
                true,
            ))),
            SettingsAction::ResetEeprom => app.open_modal(Box::new(ConfirmModal::new(
                "Reset EEPROM",
                "Reset all keyboard settings, including the keymap, macros and layout options? This is a full EEPROM reset.",
                ConfirmAction::ResetEeprom,
                "Reset EEPROM",
                true,
            ))),
            SettingsAction::Bootloader => app.open_modal(Box::new(ConfirmModal::new(
                "Jump to bootloader",
                "The keyboard will disconnect and enter its bootloader. You will need to reconnect it after flashing.",
                ConfirmAction::Bootloader,
                "Jump",
                true,
            ))),
            SettingsAction::ProtocolLog => app.show_log(),
            SettingsAction::Help => app.show_help(),
        }
    }
}

impl Page for SettingsPage {
    fn name(&self) -> &'static str {
        "Settings"
    }

    fn render(&mut self, frame: &mut Frame, rect: Rect, app: &App) {
        let (x, y, w, h) = rect;
        frame.put(y, x, "Settings", "title");
        frame.put(
            y,
            x + 11,
            "device, definition, maintenance and permissions",
            "dim",
        );
        let actions = self.actions(app);

        let mut cursor = y + 2;
        let definition = &app.definition;
        let descriptor = app.descriptor();

        let card_h = 7;
        frame.boxed(cursor, x, card_h, w, "border", "Device", "title");
        let name = if app.valid() {
            definition.name.clone()
        } else if app.client.is_some() {
            descriptor.name.clone()
        } else {
            "No keyboard".to_string()
        };
        frame.put(cursor + 1, x + 2, "Keyboard", "dim");
        frame.put(cursor + 1, x + 14, &truncate(&name, w - 16), "text");
        frame.put(cursor + 2, x + 2, "Transport", "dim");
        let transport = if app.client.is_some() {
            descriptor.path.clone()
        } else {
            "—".to_string()
        };
        let tag = if app.client.is_some() {
            if descriptor.demo {
                "demo"
            } else {
                "raw HID"
            }
        } else {
            ""
        };
        frame.put(
            cursor + 2,
            x + 14,
            &truncate(&format!("{transport}  {tag}"), w - 16),
            "text",
        );
        frame.put(cursor + 3, x + 2, "Protocol", "dim");
        let protocol = app
            .client
            .as_ref()
            .map(|client| crate::via::Client::protocol_name(client.state.protocol))
            .unwrap_or_else(|| "—".to_string());
        frame.put(cursor + 3, x + 14, &truncate(&protocol, w - 16), "text");
        frame.put(cursor + 4, x + 2, "Firmware", "dim");
        frame.put(
            cursor + 4,
            x + 14,
            &format_firmware_version(app.state.firmware_version),
            "text",
        );
        frame.put(cursor + 5, x + 2, "Layout", "dim");
        frame.put(
            cursor + 5,
            x + 14,
            &truncate(
                &format!(
                    "{} layers · {}×{} matrix · {} encoder(s) · {} macros",
                    app.layer_count, app.rows, app.cols, app.encoder_count, app.state.macro_count
                ),
                w - 16,
            ),
            "text",
        );
        cursor += card_h;

        let actions_h = 8;
        if cursor + actions_h > y + h {
            frame.put(
                cursor + 1,
                x + 2,
                "Resize the terminal to see all settings.",
                "warn",
            );
            return;
        }
        frame.boxed(cursor, x, actions_h, w, "border", "Actions", "title");
        let cols = ((w - 2) / 20).clamp(1, 4) as usize;
        self.action_cols = cols;
        let rows_visible = (((actions_h - 2) / 2).max(1)) as usize;
        let total_rows = ((actions.len() + cols - 1) / cols).max(1);
        let focus_row = self.focus / cols;
        if focus_row < self.action_offset {
            self.action_offset = focus_row;
        } else if focus_row >= self.action_offset + rows_visible {
            self.action_offset = focus_row - rows_visible + 1;
        }
        self.action_offset = self
            .action_offset
            .min(total_rows.saturating_sub(rows_visible));
        let bw = ((w - 2) / cols as i32 - 1).max(14);
        for (index, (label, _action, enabled)) in actions.iter().enumerate() {
            let row = index / cols;
            let col = index % cols;
            if row < self.action_offset || row >= self.action_offset + rows_visible {
                continue;
            }
            let bx = x + 1 + col as i32 * (bw + 1);
            let by = cursor + 1 + (row - self.action_offset) as i32 * 2;
            if by + 1 >= cursor + actions_h {
                break;
            }
            let style = if index == self.focus && *enabled {
                "selected"
            } else if !*enabled {
                "dim"
            } else {
                "field"
            };
            frame.put(by, bx, &pad_text(label, bw, "center"), style);
            if *enabled {
                frame.add_hotspot(bx, by, bw, 1, format!("settings.action.{index}"));
            }
            if index == self.focus {
                frame.put(
                    by + 1,
                    bx,
                    &"▔".repeat((bw as usize).min(text_width(label) + 2)),
                    "accent",
                );
            }
        }
        if total_rows > rows_visible {
            let first = self.action_offset * cols + 1;
            let last = actions
                .len()
                .min((self.action_offset + rows_visible) * cols);
            frame.put(
                cursor,
                x + w - 14,
                &format!(" {first}-{last}/{} ", actions.len()),
                "dim",
            );
            frame.scrollbar(
                cursor + 1,
                x + w - 2,
                actions_h - 2,
                self.action_offset as i32,
                total_rows as i32,
                rows_visible as i32,
                "accent",
            );
        }
        cursor += actions_h;

        if cursor + 6 <= y + h {
            frame.boxed(cursor, x, 5, w, "border", "Definition", "title");
            frame.put(cursor + 1, x + 2, "Name", "dim");
            frame.put(
                cursor + 1,
                x + 12,
                &truncate(&definition.name, w - 14),
                "text",
            );
            frame.put(cursor + 2, x + 2, "Path", "dim");
            let path = if definition.path.is_empty() {
                "—".to_string()
            } else {
                definition.path.clone()
            };
            frame.put(cursor + 2, x + 12, &truncate(&path, w - 14), "dim");
            frame.put(cursor + 3, x + 2, "VID:PID", "dim");
            let ids = if app.valid() {
                format!("{:04X}:{:04X}", definition.vendor_id, definition.product_id)
            } else {
                "—".to_string()
            };
            frame.put(cursor + 3, x + 12, &ids, "text");
            cursor += 5;
        }

        if cursor + 4 <= y + h {
            frame.put(
                cursor + 1,
                x + 1,
                "Permissions: /dev/hidraw* needs read/write access. See docs/udev.md.",
                "dim",
            );
            frame.put(
                cursor + 2,
                x + 1,
                "Shortcuts: Ctrl+Q quit · F1 help · F2 protocol log · Ctrl+D device · Ctrl+R reload.",
                "dim",
            );
            frame.put(
                cursor + 3,
                x + 1,
                "No network access, no tray icon, no WebEngine — just this terminal.",
                "dim",
            );
        }
    }

    fn handle_key(&mut self, key: &Key, app: &mut App) -> bool {
        let count = self.actions(app).len();
        let cols = self.action_cols.max(1);
        match key {
            Key::Up => {
                self.focus = self.focus.saturating_sub(cols);
                true
            }
            Key::Down => {
                self.focus = (self.focus + cols).min(count.saturating_sub(1));
                true
            }
            Key::Left => {
                self.focus = self.focus.saturating_sub(1);
                true
            }
            Key::Right => {
                self.focus = (self.focus + 1).min(count.saturating_sub(1));
                true
            }
            Key::Enter => {
                self.run_action(self.focus, app);
                true
            }
            _ => false,
        }
    }

    fn handle_hotspot(&mut self, id: &str, _double: bool, app: &mut App) -> bool {
        if let Some(rest) = id.strip_prefix("settings.action.") {
            if let Ok(index) = rest.parse::<usize>() {
                self.focus = index;
                self.run_action(index, app);
                return true;
            }
        }
        false
    }

    fn on_wheel(&mut self, direction: i32, _mx: i32, _my: i32, app: &mut App) -> bool {
        let count = self.actions(app).len();
        let cols = self.action_cols.max(1) as i32;
        self.focus = (self.focus as i32 + direction * cols).clamp(0, count.saturating_sub(1) as i32)
            as usize;
        true
    }

    fn hints(&self) -> String {
        "↑↓←→ action · Enter run · Ctrl+D connect · Ctrl+R reload".to_string()
    }

    fn as_any_mut(&mut self) -> &mut dyn Any {
        self
    }
}

// ---------------------------------------------------------------------------
// Page collection
// ---------------------------------------------------------------------------

pub fn create_pages() -> Vec<Box<dyn Page>> {
    vec![
        Box::new(KeymapPage::new()),
        Box::new(MacrosPage::new()),
        Box::new(LightingPage::new()),
        Box::new(TesterPage::new()),
        Box::new(SettingsPage::new()),
    ]
}
