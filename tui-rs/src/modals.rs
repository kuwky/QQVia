// QQVia TUI - modal dialogs
// Copyright (C) 2026 QQVia contributors
// SPDX-License-Identifier: MIT

use std::time::Instant;

use crate::app::App;
use crate::keycodes::{KeycodeDatabase, KeycodeItem};
use crate::model::{ConfirmAction, PickTarget, PromptAction};
use crate::textfield::TextField;
use crate::ui::{compact_label, pad_text, text_width, truncate, wrap_text, Frame, Key, Rect};
use crate::via::{enumerate_devices, DemoTransport, HidDeviceInfo, HidTransport, ViaError};

pub trait Modal {
    fn title(&self) -> &str;
    fn render(&mut self, frame: &mut Frame, app: &App);
    fn handle_key(&mut self, key: &Key, app: &mut App) -> bool;
    fn handle_hotspot(&mut self, id: &str, double: bool, app: &mut App) -> bool;
    fn handle_wheel(&mut self, direction: i32, mx: i32, my: i32, app: &mut App) -> bool;
    fn closed(&self) -> bool;
}

fn modal_frame(frame: &mut Frame, width: i32, height: i32, title: &str) -> Rect {
    let (x, y, w, h) = frame.center_rect(width, height, 2);
    frame.shadow(y, x, h, w);
    frame.boxed(y, x, h, w, "border", title, "title");
    (x, y, w, h)
}

// ---------------------------------------------------------------------------
// Prompt
// ---------------------------------------------------------------------------

pub struct PromptModal {
    pub title: String,
    pub label: String,
    pub field: TextField,
    pub action: PromptAction,
    pub hint: String,
    pub error: String,
    pub closed: bool,
}

impl PromptModal {
    pub fn new(title: &str, label: &str, initial: &str, action: PromptAction, hint: &str) -> Self {
        Self {
            title: title.to_string(),
            label: label.to_string(),
            field: TextField::new(initial),
            action,
            hint: hint.to_string(),
            error: String::new(),
            closed: false,
        }
    }

    fn submit(&mut self, app: &mut App) {
        let text = self.field.text.clone();
        if let Some(error) = app.validate_prompt(&self.action, &text) {
            self.error = error;
            return;
        }
        self.closed = true;
        app.apply_prompt(&self.action, &text);
    }
}

impl Modal for PromptModal {
    fn title(&self) -> &str {
        &self.title
    }

    fn render(&mut self, frame: &mut Frame, _app: &App) {
        let (x, y, w, h) = modal_frame(frame, 78, 10, &self.title);
        frame.put(y + 1, x + 2, &truncate(&self.label, w - 4), "text");
        let field_x = x + 2;
        let field_y = y + 3;
        let field_w = w - 4;
        frame.draw_box(
            field_y - 1,
            field_x - 1,
            3,
            field_w + 2,
            "border",
            "",
            "title",
            false,
        );
        self.field
            .render(frame, field_y, field_x, field_w, true, "text");
        frame.add_hotspot(field_x - 1, field_y - 1, field_w + 2, 3, "prompt.field");

        if !self.error.is_empty() {
            frame.put(y + 5, x + 2, &truncate(&self.error, w - 4), "bad");
        } else if !self.hint.is_empty() {
            frame.put(y + 5, x + 2, &truncate(&self.hint, w - 4), "dim");
        }

        let button_y = y + h - 2;
        let ok_w = 12;
        let cancel_w = 12;
        let ok_x = x + w - 2 - ok_w - cancel_w - 2;
        let cancel_x = x + w - 2 - cancel_w;
        frame.button(button_y, ok_x, ok_w, "OK", "selected", false);
        frame.button(button_y, cancel_x, cancel_w, "Cancel", "field", false);
        frame.add_hotspot(ok_x, button_y, ok_w, 1, "prompt.ok");
        frame.add_hotspot(cancel_x, button_y, cancel_w, 1, "prompt.cancel");
    }

    fn handle_key(&mut self, key: &Key, app: &mut App) -> bool {
        match key {
            Key::Esc => {
                self.closed = true;
                true
            }
            Key::Enter => {
                self.submit(app);
                true
            }
            Key::Backspace => {
                self.field.backspace();
                self.error.clear();
                true
            }
            Key::Delete => {
                self.field.delete();
                true
            }
            Key::Left => {
                self.field.left();
                true
            }
            Key::Right => {
                self.field.right();
                true
            }
            Key::Home => {
                self.field.home();
                true
            }
            Key::End => {
                self.field.end();
                true
            }
            Key::Ctrl('u') => {
                self.field.kill_line();
                self.error.clear();
                true
            }
            Key::Ctrl('a') => {
                self.field.home();
                true
            }
            Key::Ctrl('e') => {
                self.field.end();
                true
            }
            Key::Char(ch) if !ch.is_control() => {
                self.field.insert(&ch.to_string());
                self.error.clear();
                true
            }
            _ => false,
        }
    }

    fn handle_hotspot(&mut self, id: &str, _double: bool, app: &mut App) -> bool {
        match id {
            "prompt.ok" => {
                self.submit(app);
                true
            }
            "prompt.cancel" => {
                self.closed = true;
                true
            }
            "prompt.field" => true,
            _ => false,
        }
    }

    fn handle_wheel(&mut self, _direction: i32, _mx: i32, _my: i32, _app: &mut App) -> bool {
        true
    }

    fn closed(&self) -> bool {
        self.closed
    }
}

// ---------------------------------------------------------------------------
// Confirm
// ---------------------------------------------------------------------------

pub struct ConfirmModal {
    pub title: String,
    pub message: String,
    pub action: ConfirmAction,
    pub yes_label: String,
    pub danger: bool,
    pub closed: bool,
}

impl ConfirmModal {
    pub fn new(
        title: &str,
        message: &str,
        action: ConfirmAction,
        yes_label: &str,
        danger: bool,
    ) -> Self {
        Self {
            title: title.to_string(),
            message: message.to_string(),
            action,
            yes_label: yes_label.to_string(),
            danger,
            closed: false,
        }
    }

    fn yes(&mut self, app: &mut App) {
        self.closed = true;
        app.confirm_action(self.action);
    }
}

impl Modal for ConfirmModal {
    fn title(&self) -> &str {
        &self.title
    }

    fn render(&mut self, frame: &mut Frame, _app: &App) {
        let lines = wrap_text(&self.message, 68);
        let height = 8.max(lines.len() as i32 + 6);
        let (x, y, w, h) = modal_frame(frame, 74, height, &self.title);
        for (index, line) in lines.iter().take((h - 6).max(0) as usize).enumerate() {
            frame.put(y + 2 + index as i32, x + 2, &truncate(line, w - 4), "text");
        }
        let button_y = y + h - 2;
        let yes_w = 14;
        let no_w = 12;
        let yes_x = x + w - 2 - yes_w - no_w - 2;
        let no_x = x + w - 2 - no_w;
        frame.button(
            button_y,
            yes_x,
            yes_w,
            &self.yes_label,
            if self.danger { "bad" } else { "selected" },
            false,
        );
        frame.button(button_y, no_x, no_w, "Cancel", "field", false);
        frame.add_hotspot(yes_x, button_y, yes_w, 1, "confirm.yes");
        frame.add_hotspot(no_x, button_y, no_w, 1, "confirm.no");
    }

    fn handle_key(&mut self, key: &Key, app: &mut App) -> bool {
        match key {
            Key::Esc => {
                self.closed = true;
                true
            }
            Key::Char('n') | Key::Char('N') => {
                self.closed = true;
                true
            }
            Key::Enter | Key::Char('y') | Key::Char('Y') => {
                self.yes(app);
                true
            }
            _ => false,
        }
    }

    fn handle_hotspot(&mut self, id: &str, _double: bool, app: &mut App) -> bool {
        match id {
            "confirm.yes" => {
                self.yes(app);
                true
            }
            "confirm.no" => {
                self.closed = true;
                true
            }
            _ => false,
        }
    }

    fn handle_wheel(&mut self, _direction: i32, _mx: i32, _my: i32, _app: &mut App) -> bool {
        true
    }

    fn closed(&self) -> bool {
        self.closed
    }
}

// ---------------------------------------------------------------------------
// Keycode picker
// ---------------------------------------------------------------------------

fn picker_search_score(item: &KeycodeItem, query: &str) -> Option<u8> {
    let fields = [
        item.code.to_lowercase(),
        item.name.to_lowercase(),
        item.title.to_lowercase(),
    ];
    let mut best = None;
    for field in fields {
        let score = if field == query {
            0
        } else if field.starts_with(query) {
            1
        } else if field.contains(query) {
            2
        } else {
            continue;
        };
        best = Some(best.map_or(score, |current: u8| current.min(score)));
    }
    best
}

fn picker_search<'a>(db: &'a KeycodeDatabase, query: &str) -> Vec<(String, &'a KeycodeItem)> {
    let query = query.trim().to_lowercase();
    let mut out = Vec::new();
    for group in &db.groups {
        for item in &group.items {
            if let Some(score) = picker_search_score(item, &query) {
                out.push((score, group.label.clone(), item));
            }
        }
    }
    out.sort_by_key(|(score, _, _)| *score);
    out.into_iter()
        .map(|(_, label, item)| (label, item))
        .collect()
}

pub fn picker_search_codes(db: &KeycodeDatabase, query: &str) -> Vec<String> {
    picker_search(db, query)
        .into_iter()
        .map(|(_, item)| item.code.clone())
        .collect()
}

pub struct KeycodePickerModal {
    pub title: String,
    pub target: PickTarget,
    pub current: u16,
    pub protocol: u8,
    pub group_index: usize,
    pub query: String,
    pub selected: usize,
    pub offset: usize,
    pub list_rows: i32,
    pub list_x: i32,
    pub list_y: i32,
    pub list_w: i32,
    pub closed: bool,
}

impl KeycodePickerModal {
    pub fn new(
        db: &KeycodeDatabase,
        target: PickTarget,
        current: u16,
        protocol: u8,
        title: &str,
    ) -> Self {
        let mut picker = Self {
            title: title.to_string(),
            target,
            current,
            protocol,
            group_index: 0,
            query: String::new(),
            selected: 0,
            offset: 0,
            list_rows: 1,
            list_x: 0,
            list_y: 0,
            list_w: 0,
            closed: false,
        };
        picker.select_current_group(db);
        picker
    }

    fn select_current_group(&mut self, db: &KeycodeDatabase) {
        let mut current_code = db.code_for(self.current, self.protocol);
        if current_code.is_empty() {
            current_code = db.advanced_expression(self.current, self.protocol);
        }
        if current_code.is_empty() {
            return;
        }
        let needle = current_code.to_uppercase();
        for (index, group) in db.groups.iter().enumerate() {
            for (item_index, item) in group.items.iter().enumerate() {
                if item.code.to_uppercase() == needle {
                    self.group_index = index;
                    self.selected = item_index;
                    return;
                }
            }
        }
        for (index, group) in db.groups.iter().enumerate() {
            for (item_index, item) in group.items.iter().enumerate() {
                if db.parse_expression(&item.code, self.protocol) == Some(self.current) {
                    self.group_index = index;
                    self.selected = item_index;
                    return;
                }
            }
        }
    }

    fn items<'a>(&self, db: &'a KeycodeDatabase) -> Vec<(String, &'a KeycodeItem)> {
        if !self.query.trim().is_empty() {
            return picker_search(db, &self.query);
        }
        if db.groups.is_empty() {
            return Vec::new();
        }
        let index = self.group_index.min(db.groups.len() - 1);
        let group = &db.groups[index];
        group
            .items
            .iter()
            .map(|item| (group.label.clone(), item))
            .collect()
    }

    fn clamp(&mut self, db: &KeycodeDatabase) {
        let items = self.items(db);
        if items.is_empty() {
            self.selected = 0;
            self.offset = 0;
            return;
        }
        self.selected = self.selected.min(items.len() - 1);
        if self.selected < self.offset {
            self.offset = self.selected;
        }
        if self.selected >= self.offset + self.list_rows.max(1) as usize {
            self.offset = self.selected - self.list_rows.max(1) as usize + 1;
        }
        let max_offset = items.len().saturating_sub(self.list_rows.max(1) as usize);
        self.offset = self.offset.min(max_offset);
    }

    fn assign(&mut self, value: u16, app: &mut App) {
        self.closed = true;
        app.apply_pick(&self.target, value);
    }

    fn choose_group(&mut self, index: usize) {
        self.group_index = index;
        self.query.clear();
        self.selected = 0;
        self.offset = 0;
    }

    fn pick_index(&mut self, index: usize, app: &mut App) {
        let db = &app.runtime.db;
        let value = {
            let items = self.items(db);
            items
                .get(index)
                .and_then(|(_, item)| db.parse_expression(&item.code, self.protocol))
        };
        if let Some(value) = value {
            self.selected = index;
            self.assign(value, app);
        }
    }

    fn advanced(&mut self, app: &mut App) {
        let db = app.runtime.db.clone();
        let advanced = db.advanced_expression(self.current, self.protocol);
        let initial = if advanced.is_empty() {
            let code = db.code_for(self.current, self.protocol);
            if code.is_empty() {
                format!("0x{:04X}", self.current)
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
            PromptAction::AdvancedPick(self.target.clone()),
            "",
        )));
    }
}

impl Modal for KeycodePickerModal {
    fn title(&self) -> &str {
        &self.title
    }

    fn render(&mut self, frame: &mut Frame, app: &App) {
        let (x, y, w, h) = modal_frame(frame, 98, 30, &self.title);
        frame.put(y, x + 2, &format!(" {} ", self.title), "title");
        let db = &app.runtime.db;
        let custom = app.custom_names();
        let macros = app.macro_names();
        let current_label =
            compact_label(&db.label(self.current, self.protocol, Some(&custom), Some(&macros)));
        frame.put(
            y,
            x + w - 2 - text_width(&current_label) as i32 - 1,
            &truncate(&current_label, w / 2),
            "dim",
        );

        let search_y = y + 1;
        frame.put(search_y, x + 2, "Search", "dim");
        let field_x = x + 10;
        let field_w = w - 14;
        frame.fill(search_y, field_x, 1, field_w, ' ', "field");
        let shown = if self.query.is_empty() {
            "type to filter…".to_string()
        } else {
            self.query.clone()
        };
        frame.put(
            search_y,
            field_x,
            &truncate(&shown, field_w),
            if self.query.is_empty() { "dim" } else { "text" },
        );
        frame.add_hotspot(field_x, search_y, field_w, 1, "picker.search");

        let body_y = y + 3;
        let body_h = h - 6;
        self.list_rows = body_h.max(1);
        let group_w = 20;
        frame.vline(body_y, x + 1 + group_w, body_h, '│', "border");

        for (index, group) in db.groups.iter().enumerate() {
            let row_y = body_y + index as i32;
            if row_y >= body_y + body_h {
                break;
            }
            let active = index == self.group_index && self.query.is_empty();
            let label = truncate(&group.label, group_w - 2);
            frame.put(
                row_y,
                x + 2,
                &pad_text(&label, group_w - 2, "left"),
                if active { "selected" } else { "text" },
            );
            if active {
                frame.put(row_y, x + 1, "▌", "accent");
            }
            frame.add_hotspot(x + 1, row_y, group_w, 1, format!("picker.group.{index}"));
        }

        self.list_x = x + 2 + group_w + 2;
        self.list_y = body_y;
        self.list_w = w - (self.list_x - x) - 3;
        self.clamp(db);
        let items = self.items(db);
        if items.is_empty() {
            frame.put(body_y, self.list_x, "No keycodes match.", "dim");
        }
        for row in 0..body_h {
            let index = self.offset + row as usize;
            if index >= items.len() {
                break;
            }
            let (group_label, item) = &items[index];
            let row_y = body_y + row;
            let selected = index == self.selected;
            let style = if selected { "selected" } else { "text" };
            let name = compact_label(if !item.name.is_empty() {
                &item.name
            } else if !item.title.is_empty() {
                &item.title
            } else {
                &item.code
            });
            let prefix = if self.query.is_empty() {
                String::new()
            } else {
                let short: String = group_label.chars().take(3).collect();
                format!("[{short}] ")
            };
            let available = self.list_w;
            let code_width = 18.min(8.max(available / 3));
            let code_part = pad_text(&item.code, code_width, "right");
            let name_width = (available - text_width(&code_part) as i32 - 1).max(1);
            let name_part = pad_text(
                &truncate(&format!("{prefix}{name}"), name_width),
                name_width,
                "left",
            );
            let line = format!("{name_part} {code_part}");
            frame.put(
                row_y,
                self.list_x,
                &pad_text(&line, available, "left"),
                style,
            );
            if item.code == db.code_for(self.current, self.protocol) {
                frame.put(row_y, x + w - 2, "●", "accent");
            }
            frame.add_hotspot(
                self.list_x,
                row_y,
                available,
                1,
                format!("picker.item.{index}"),
            );
        }

        frame.scrollbar(
            body_y,
            x + w - 2,
            body_h,
            self.offset as i32,
            items.len() as i32,
            body_h,
            "accent",
        );

        let footer_y = y + h - 2;
        let hint = "↑↓ move · Enter assign · Tab group · Ctrl+E advanced · Esc cancel";
        frame.put(footer_y, x + 2, &truncate(hint, w - 24), "dim");
        let advanced_w = 12;
        let adv_x = x + w - 2 - advanced_w;
        frame.button(footer_y, adv_x, advanced_w, "Advanced", "field", false);
        frame.add_hotspot(adv_x, footer_y, advanced_w, 1, "picker.advanced");
    }

    fn handle_key(&mut self, key: &Key, app: &mut App) -> bool {
        let list_rows = self.list_rows.max(1) as usize;
        match key {
            Key::Esc => {
                self.closed = true;
                true
            }
            Key::Enter => {
                let db = &app.runtime.db;
                let value = {
                    let items = self.items(db);
                    items
                        .get(self.selected)
                        .and_then(|(_, item)| db.parse_expression(&item.code, self.protocol))
                };
                if let Some(value) = value {
                    self.assign(value, app);
                }
                true
            }
            Key::Tab => {
                let count = app.runtime.db.groups.len();
                if count > 0 {
                    self.group_index = (self.group_index + 1) % count;
                    self.query.clear();
                    self.selected = 0;
                    self.offset = 0;
                }
                true
            }
            Key::Up => {
                self.selected = self.selected.saturating_sub(1);
                let db = &app.runtime.db;
                self.clamp(db);
                true
            }
            Key::Down => {
                self.selected += 1;
                let db = &app.runtime.db;
                self.clamp(db);
                true
            }
            Key::PageUp => {
                self.selected = self.selected.saturating_sub(list_rows);
                let db = &app.runtime.db;
                self.clamp(db);
                true
            }
            Key::PageDown => {
                self.selected += list_rows;
                let db = &app.runtime.db;
                self.clamp(db);
                true
            }
            Key::Home => {
                self.selected = 0;
                let db = &app.runtime.db;
                self.clamp(db);
                true
            }
            Key::End => {
                let db = &app.runtime.db;
                self.selected = self.items(db).len().saturating_sub(1);
                self.clamp(db);
                true
            }
            Key::Backspace => {
                self.query.pop();
                self.selected = 0;
                self.offset = 0;
                true
            }
            Key::Ctrl('e') => {
                self.advanced(app);
                true
            }
            Key::Ctrl('u') => {
                self.query.clear();
                self.selected = 0;
                self.offset = 0;
                true
            }
            Key::Char(ch) if !ch.is_control() => {
                self.query.push(*ch);
                self.selected = 0;
                self.offset = 0;
                true
            }
            _ => false,
        }
    }

    fn handle_hotspot(&mut self, id: &str, _double: bool, app: &mut App) -> bool {
        if id == "picker.advanced" {
            self.advanced(app);
            return true;
        }
        if id == "picker.search" {
            return true;
        }
        if let Some(rest) = id.strip_prefix("picker.group.") {
            if let Ok(index) = rest.parse::<usize>() {
                self.choose_group(index);
                return true;
            }
        }
        if let Some(rest) = id.strip_prefix("picker.item.") {
            if let Ok(index) = rest.parse::<usize>() {
                self.pick_index(index, app);
                return true;
            }
        }
        false
    }

    fn handle_wheel(&mut self, direction: i32, _mx: i32, _my: i32, app: &mut App) -> bool {
        self.selected = (self.selected as i32 + direction * 3).max(0) as usize;
        let db = &app.runtime.db;
        self.clamp(db);
        true
    }

    fn closed(&self) -> bool {
        self.closed
    }
}

// ---------------------------------------------------------------------------
// Device picker
// ---------------------------------------------------------------------------

#[derive(Clone, Debug)]
pub enum DeviceEntryKind {
    Demo,
    Hid(HidDeviceInfo),
}

#[derive(Clone, Debug)]
pub struct DeviceEntry {
    pub name: String,
    pub detail: String,
    pub manufacturer: String,
    pub kind: DeviceEntryKind,
}

pub struct DevicePickerModal {
    pub title: String,
    pub entries: Vec<DeviceEntry>,
    pub selected: usize,
    pub offset: usize,
    pub error: String,
    pub closed: bool,
}

impl DevicePickerModal {
    pub fn new() -> Self {
        let mut modal = Self {
            title: "Connect a keyboard".to_string(),
            entries: Vec::new(),
            selected: 0,
            offset: 0,
            error: String::new(),
            closed: false,
        };
        modal.rescan();
        modal
    }

    pub fn rescan(&mut self) {
        self.entries.clear();
        self.entries.push(DeviceEntry {
            name: "QQVia Demo 65".to_string(),
            detail: "1209:0001  demo://keyboard".to_string(),
            manufacturer: "In-process demo keyboard".to_string(),
            kind: DeviceEntryKind::Demo,
        });
        for info in enumerate_devices() {
            let tag = if info.raw_hid { "raw HID" } else { "HID" };
            let name = if info.name.is_empty() {
                "HID keyboard".to_string()
            } else {
                info.name.clone()
            };
            let manufacturer = if !info.manufacturer.is_empty() {
                info.manufacturer.clone()
            } else {
                info.serial.clone()
            };
            let detail = format!(
                "{:04X}:{:04X}  {}  {}",
                info.vendor_id, info.product_id, info.path, tag
            );
            self.entries.push(DeviceEntry {
                name,
                detail,
                manufacturer,
                kind: DeviceEntryKind::Hid(info),
            });
        }
        self.entries.sort_by(|a, b| {
            let a_demo = a.name.starts_with("QQVia Demo");
            let b_demo = b.name.starts_with("QQVia Demo");
            (!a_demo, a.name.to_lowercase()).cmp(&(!b_demo, b.name.to_lowercase()))
        });
    }

    fn choose(&mut self, index: usize, app: &mut App) {
        if index >= self.entries.len() {
            return;
        }
        self.selected = index;
        let entry = self.entries[index].clone();
        let result: Result<(), ViaError> = match entry.kind {
            DeviceEntryKind::Demo => {
                let db = app.runtime.db.clone();
                app.connect_transport(Box::new(DemoTransport::new(&db)))
            }
            DeviceEntryKind::Hid(info) => app.connect_transport(Box::new(HidTransport::new(info))),
        };
        match result {
            Ok(()) => self.closed = true,
            Err(error) => self.error = error.0,
        }
    }

    fn demo(&mut self, app: &mut App) {
        self.choose(0, app);
    }
}

impl Modal for DevicePickerModal {
    fn title(&self) -> &str {
        &self.title
    }

    fn render(&mut self, frame: &mut Frame, _app: &App) {
        let (x, y, w, h) = modal_frame(frame, 92, 24, &self.title);
        frame.put(y, x + 2, " Connect a keyboard ", "title");
        frame.put(
            y + 1,
            x + 2,
            "Select a raw HID device or use the built-in demo.",
            "dim",
        );
        let list_y = y + 3;
        let list_h = h - 7;
        let max_offset = (self.entries.len() as i32 - list_h).max(0);
        self.offset = self.offset.min(max_offset as usize);
        if self.selected < self.offset {
            self.offset = self.selected;
        }
        if self.selected >= self.offset + list_h.max(1) as usize {
            self.offset = self.selected - list_h.max(1) as usize + 1;
        }
        for row in 0..list_h {
            let index = self.offset + row as usize;
            if index >= self.entries.len() {
                break;
            }
            let entry = &self.entries[index];
            let row_y = list_y + row;
            let style = if index == self.selected {
                "selected"
            } else {
                "text"
            };
            frame.put(
                row_y,
                x + 2,
                &pad_text(
                    &format!(" {} ", truncate(&entry.name, w - 4)),
                    w - 4,
                    "left",
                ),
                style,
            );
            if index == self.selected {
                frame.put(row_y, x + 1, "▌", "accent");
            }
            if !entry.manufacturer.is_empty() {
                let len = entry.manufacturer.chars().count().min(24) as i32;
                frame.put(
                    row_y,
                    x + w - 2 - len,
                    &truncate(&entry.manufacturer, 24),
                    if index != self.selected {
                        "dim"
                    } else {
                        "selected_dim"
                    },
                );
            }
            frame.add_hotspot(x + 1, row_y, w - 2, 1, format!("device.{index}"));
        }
        if self.entries.is_empty() {
            frame.put(
                list_y,
                x + 2,
                "No devices found. Connect a keyboard and rescan.",
                "dim",
            );
        }

        if !self.error.is_empty() {
            frame.put(y + h - 4, x + 2, &truncate(&self.error, w - 4), "bad");
        } else {
            let detail = self
                .entries
                .get(self.selected)
                .map(|entry| entry.detail.clone())
                .unwrap_or_default();
            frame.put(
                y + h - 4,
                x + 2,
                &truncate(&format!(" {}", detail), w - 4),
                "dim",
            );
        }

        let footer_y = y + h - 2;
        frame.put(
            footer_y,
            x + 2,
            "↑↓ select · Enter connect · R rescan · Esc close",
            "dim",
        );
        let rescan_w = 9;
        let demo_w = 11;
        let rescan_x = x + w - 2 - rescan_w - demo_w - 1;
        let demo_x = x + w - 2 - demo_w;
        frame.button(footer_y, rescan_x, rescan_w, "Rescan", "field", false);
        frame.button(footer_y, demo_x, demo_w, "Demo", "field", false);
        frame.add_hotspot(rescan_x, footer_y, rescan_w, 1, "device.rescan");
        frame.add_hotspot(demo_x, footer_y, demo_w, 1, "device.demo");
    }

    fn handle_key(&mut self, key: &Key, app: &mut App) -> bool {
        let count = self.entries.len();
        match key {
            Key::Esc => {
                self.closed = true;
                true
            }
            Key::Up => {
                self.selected = self.selected.saturating_sub(1);
                true
            }
            Key::Down => {
                if count > 0 {
                    self.selected = (self.selected + 1).min(count - 1);
                }
                true
            }
            Key::PageUp => {
                self.selected = self.selected.saturating_sub(8);
                true
            }
            Key::PageDown => {
                if count > 0 {
                    self.selected = (self.selected + 8).min(count - 1);
                }
                true
            }
            Key::Enter => {
                self.choose(self.selected, app);
                true
            }
            Key::Char('r') | Key::Char('R') => {
                self.rescan();
                self.error.clear();
                self.selected = 0;
                self.offset = 0;
                true
            }
            Key::Char('d') | Key::Char('D') => {
                self.demo(app);
                true
            }
            _ => false,
        }
    }

    fn handle_hotspot(&mut self, id: &str, _double: bool, app: &mut App) -> bool {
        match id {
            "device.rescan" => {
                self.rescan();
                self.error.clear();
                self.selected = 0;
                self.offset = 0;
                true
            }
            "device.demo" => {
                self.demo(app);
                true
            }
            _ => {
                if let Some(rest) = id.strip_prefix("device.") {
                    if let Ok(index) = rest.parse::<usize>() {
                        self.choose(index, app);
                        return true;
                    }
                }
                false
            }
        }
    }

    fn handle_wheel(&mut self, direction: i32, _mx: i32, _my: i32, _app: &mut App) -> bool {
        if self.entries.is_empty() {
            return true;
        }
        let target = self.selected as i32 + direction * 3;
        self.selected = target.clamp(0, self.entries.len() as i32 - 1) as usize;
        true
    }

    fn closed(&self) -> bool {
        self.closed
    }
}

// ---------------------------------------------------------------------------
// Protocol log
// ---------------------------------------------------------------------------

pub struct LogModal {
    pub title: String,
    pub offset: usize,
    pub follow: bool,
    pub closed: bool,
}

impl LogModal {
    pub fn new() -> Self {
        Self {
            title: "Protocol log".to_string(),
            offset: 0,
            follow: true,
            closed: false,
        }
    }
}

impl Modal for LogModal {
    fn title(&self) -> &str {
        &self.title
    }

    fn render(&mut self, frame: &mut Frame, app: &App) {
        let (x, y, w, h) = modal_frame(frame, 104, 32, &self.title);
        let lines = app.log_snapshot();
        let body_h = h - 4;
        let total = lines.len() as i32;
        if self.follow {
            self.offset = (total - body_h).max(0) as usize;
        }
        self.offset = self.offset.min((total - body_h).max(0) as usize);
        if lines.is_empty() {
            frame.put(y + 2, x + 2, "No protocol frames yet.", "dim");
        }
        for row in 0..body_h {
            let index = self.offset + row as usize;
            if index >= lines.len() {
                break;
            }
            let line = &lines[index];
            let style = if line.contains('✖') || line.contains("unsupported") {
                "bad"
            } else if line.contains('→') {
                "dim"
            } else if line.contains('←') {
                "good"
            } else {
                "text"
            };
            frame.put(y + 2 + row, x + 2, &truncate(line, w - 4), style);
        }
        frame.scrollbar(
            y + 2,
            x + w - 2,
            body_h,
            self.offset as i32,
            total,
            body_h,
            "accent",
        );
        let footer_y = y + h - 2;
        frame.put(
            footer_y,
            x + 2,
            "↑↓ scroll · F follow tail · C clear · Esc close",
            "dim",
        );
        let clear_w = 7;
        let clear_x = x + w - 2 - clear_w;
        frame.button(footer_y, clear_x, clear_w, "Clear", "field", false);
        frame.add_hotspot(clear_x, footer_y, clear_w, 1, "log.clear");
    }

    fn handle_key(&mut self, key: &Key, app: &mut App) -> bool {
        match key {
            Key::Esc => {
                self.closed = true;
                true
            }
            Key::Up => {
                self.follow = false;
                self.offset = self.offset.saturating_sub(1);
                true
            }
            Key::Down => {
                self.offset += 1;
                true
            }
            Key::PageUp => {
                self.follow = false;
                self.offset = self.offset.saturating_sub(12);
                true
            }
            Key::PageDown => {
                self.offset += 12;
                true
            }
            Key::Char('f') | Key::Char('F') => {
                self.follow = true;
                true
            }
            Key::Char('c') | Key::Char('C') => {
                app.clear_log();
                self.offset = 0;
                true
            }
            _ => false,
        }
    }

    fn handle_hotspot(&mut self, id: &str, _double: bool, app: &mut App) -> bool {
        if id == "log.clear" {
            app.clear_log();
            self.offset = 0;
            return true;
        }
        false
    }

    fn handle_wheel(&mut self, direction: i32, _mx: i32, _my: i32, _app: &mut App) -> bool {
        self.follow = false;
        self.offset = (self.offset as i32 + direction * 3).max(0) as usize;
        true
    }

    fn closed(&self) -> bool {
        self.closed
    }
}

// ---------------------------------------------------------------------------
// Help
// ---------------------------------------------------------------------------

pub const HELP_TEXT: &str = r#"QQVia TUI

A lightweight, mouse-friendly VIA keyboard configurator.  Everything runs
locally: no browser, no network access, no tray icon.

GLOBAL
  Ctrl+Q          Quit
  F1 / ?          This help
  F2              Protocol frame log
  Ctrl+D          Connect a device
  Ctrl+R          Reload keyboard state
  1 … 5           Switch page
  Tab / Shift+Tab Next / previous page
  Mouse           Click tabs, keys, buttons and lists
  Wheel           Scroll lists, change layers, adjust controls

KEYMAP
  Arrows          Move between keycaps
  Enter           Open the keycode picker
  A               Advanced keycode expression
  C               Clear the selected key
  D               Switch encoder direction
  [ / ]           Previous / next layer
  PageUp/PageDown Previous / next layer
  S / L           Save / load a layout file
  O               Focus the layout options
  Click a key     Select it; double-click opens the picker

KEYCODE PICKER
  Type            Filter by name or code
  Enter           Assign the highlighted keycode
  Tab             Next keycode group
  Ctrl+E          Advanced expression
  Esc             Cancel

LAYOUT OPTIONS
  O               Focus / leave the layout options panel
  Arrows          Choose a group and cycle its choices
  Enter           Cycle the focused choice
  Click Off/On    Switch a choice; changes are written immediately

MACROS
  Tab             Switch between the slot list and the editor
  Ctrl+S          Validate and write all macro slots
  I               Insert a keycode at the cursor
  C               Clear the current slot

LIGHTING & CUSTOM
  Arrows          Move between controls / adjust values
  Enter           Toggle, press or cycle a control
  PageUp/PageDown Scroll
  Wheel           Adjust the focused value or scroll

TESTER
  The tester starts paused when you open the page.
  P               Resume polling (when paused)
  R               Clear the tested marks (when paused)
  Pause button    Stop a running test; keyboard shortcuts are ignored
                  while the test is live, so every key can be tested.

SETTINGS
  Arrows / Enter  Choose an action
  Includes reload, reset keymap/EEPROM, bootloader jump and definition import.

Device permissions: if /dev/hidraw* is not readable, install the udev rule
described in docs/udev.md (or run the TUI as a user in the right group).
"#;

pub struct HelpModal {
    pub title: String,
    pub offset: usize,
    pub lines: Vec<String>,
    pub closed: bool,
}

impl HelpModal {
    pub fn new() -> Self {
        let mut lines = Vec::new();
        for line in HELP_TEXT.lines() {
            lines.extend(wrap_text(line, 78));
        }
        Self {
            title: "Help".to_string(),
            offset: 0,
            lines,
            closed: false,
        }
    }
}

impl Modal for HelpModal {
    fn title(&self) -> &str {
        &self.title
    }

    fn render(&mut self, frame: &mut Frame, _app: &App) {
        let (x, y, w, h) = modal_frame(frame, 84, 34, &self.title);
        let body_h = h - 4;
        self.offset = self
            .offset
            .min((self.lines.len() as i32 - body_h).max(0) as usize);
        for row in 0..body_h {
            let index = self.offset + row as usize;
            if index >= self.lines.len() {
                break;
            }
            let line = &self.lines[index];
            let upper = line.to_uppercase();
            let mut style = if index == 0 {
                "title"
            } else if !line.is_empty() && !line.starts_with(' ') && *line == upper {
                "accent"
            } else {
                "text"
            };
            if line.starts_with("  ") && style == "text" {
                style = "dim";
            }
            frame.put(y + 2 + row, x + 2, &truncate(line, w - 4), style);
        }
        frame.scrollbar(
            y + 2,
            x + w - 2,
            body_h,
            self.offset as i32,
            self.lines.len() as i32,
            body_h,
            "accent",
        );
        frame.put(y + h - 2, x + 2, "↑↓ scroll · Esc close", "dim");
    }

    fn handle_key(&mut self, key: &Key, _app: &mut App) -> bool {
        match key {
            Key::Esc | Key::Char('q') | Key::Char('Q') => {
                self.closed = true;
                true
            }
            Key::Up => {
                self.offset = self.offset.saturating_sub(1);
                true
            }
            Key::Down => {
                self.offset += 1;
                true
            }
            Key::PageUp => {
                self.offset = self.offset.saturating_sub(12);
                true
            }
            Key::PageDown => {
                self.offset += 12;
                true
            }
            Key::Home => {
                self.offset = 0;
                true
            }
            Key::End => {
                self.offset = self.lines.len();
                true
            }
            _ => false,
        }
    }

    fn handle_hotspot(&mut self, _id: &str, _double: bool, _app: &mut App) -> bool {
        false
    }

    fn handle_wheel(&mut self, direction: i32, _mx: i32, _my: i32, _app: &mut App) -> bool {
        self.offset = (self.offset as i32 + direction * 3).max(0) as usize;
        true
    }

    fn closed(&self) -> bool {
        self.closed
    }
}

#[allow(dead_code)]
fn _unused_instant() -> Instant {
    Instant::now()
}
