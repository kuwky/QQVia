// QQVia TUI - HID and VIA protocol client
// Copyright (C) 2026 QQVia contributors
// SPDX-License-Identifier: MIT

use std::collections::HashMap;
use std::ffi::CString;
use std::fs;
use std::path::PathBuf;
use std::sync::{Arc, Mutex, OnceLock};
use std::time::Duration;

use crate::keycodes::KeycodeDatabase;
use crate::macros;

pub const REPORT_SIZE: usize = 32;
pub const MAX_CHUNK: usize = 28;

pub const GET_PROTOCOL_VERSION: u8 = 0x01;
pub const GET_KEYBOARD_VALUE: u8 = 0x02;
pub const SET_KEYBOARD_VALUE: u8 = 0x03;
pub const GET_KEYCODE: u8 = 0x04;
pub const SET_KEYCODE: u8 = 0x05;
pub const RESET_KEYMAP: u8 = 0x06;
pub const CUSTOM_SET_VALUE: u8 = 0x07;
pub const CUSTOM_GET_VALUE: u8 = 0x08;
pub const CUSTOM_SAVE: u8 = 0x09;
pub const EEPROM_RESET: u8 = 0x0A;
pub const BOOTLOADER_JUMP: u8 = 0x0B;
pub const MACRO_GET_COUNT: u8 = 0x0C;
pub const MACRO_GET_BUFFER_SIZE: u8 = 0x0D;
pub const MACRO_GET_BUFFER: u8 = 0x0E;
pub const MACRO_SET_BUFFER: u8 = 0x0F;
pub const MACRO_RESET: u8 = 0x10;
pub const GET_LAYER_COUNT: u8 = 0x11;
pub const GET_BUFFER: u8 = 0x12;
pub const SET_BUFFER: u8 = 0x13;
pub const GET_ENCODER: u8 = 0x14;
pub const SET_ENCODER: u8 = 0x15;
pub const UNHANDLED: u8 = 0xFF;

pub const VALUE_UPTIME: u8 = 0x01;
pub const VALUE_LAYOUT_OPTIONS: u8 = 0x02;
pub const VALUE_SWITCH_MATRIX_STATE: u8 = 0x03;
pub const VALUE_FIRMWARE_VERSION: u8 = 0x04;
pub const VALUE_DEVICE_INDICATION: u8 = 0x05;
pub const VALUE_KEYCODES_VERSION: u8 = 0x06;

pub const DEMO_ROWS: usize = 5;
pub const DEMO_COLS: usize = 15;
pub const DEMO_LAYERS: usize = 4;
pub const DEMO_ENCODERS: usize = 1;

#[derive(Debug, Clone)]
pub struct ViaError(pub String);

impl std::fmt::Display for ViaError {
    fn fmt(&self, formatter: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        write!(formatter, "{}", self.0)
    }
}

impl std::error::Error for ViaError {}

impl From<std::io::Error> for ViaError {
    fn from(error: std::io::Error) -> Self {
        ViaError(error.to_string())
    }
}

#[derive(Clone, Debug, Default)]
pub struct DeviceDescriptor {
    pub name: String,
    pub manufacturer: String,
    pub serial: String,
    pub path: String,
    pub vendor_id: u16,
    pub product_id: u16,
    pub demo: bool,
}

impl DeviceDescriptor {
    pub fn id_string(&self) -> String {
        format!("{:04X}:{:04X}", self.vendor_id, self.product_id)
    }
}

#[derive(Clone, Debug, Default)]
pub struct DeviceState {
    pub protocol: u8,
    pub firmware_version: u32,
    pub keycodes_version: u32,
    pub layer_count: usize,
    pub macro_count: usize,
    pub macro_buffer_size: usize,
    pub macros_supported: bool,
    pub encoders_supported: bool,
}

pub trait Transport {
    fn descriptor(&self) -> DeviceDescriptor;
    fn open(&mut self) -> Result<(), ViaError>;
    fn close(&mut self);
    fn is_open(&self) -> bool;
    fn send_report(&mut self, report: &[u8]) -> Result<(), ViaError>;
    fn read_report(&mut self, timeout: f64) -> Result<Vec<u8>, ViaError>;
    fn supports_reset(&self) -> bool {
        true
    }
    fn supports_bootloader(&self) -> bool {
        true
    }
}

// ---------------------------------------------------------------------------
// Demo keyboard
// ---------------------------------------------------------------------------

#[derive(Clone, Debug)]
pub struct DemoState {
    pub keymap: Vec<u16>,
    pub encoders: Vec<u16>,
    pub macros: Vec<u8>,
    pub layout_options: u32,
    pub custom: HashMap<u16, Vec<u8>>,
    pub uptime: u32,
}

impl Default for DemoState {
    fn default() -> Self {
        Self {
            keymap: Vec::new(),
            encoders: Vec::new(),
            macros: Vec::new(),
            layout_options: 0,
            custom: HashMap::new(),
            uptime: 1234,
        }
    }
}

fn kc(code: &str, db: &KeycodeDatabase) -> u16 {
    db.parse_expression(code, 13).unwrap_or(0)
}

fn set_key(
    keymap: &mut [u16],
    layer: usize,
    row: usize,
    col: usize,
    code: &str,
    db: &KeycodeDatabase,
) {
    let index = layer * DEMO_ROWS * DEMO_COLS + row * DEMO_COLS + col;
    if index < keymap.len() {
        keymap[index] = kc(code, db);
    }
}

pub fn build_demo_defaults(db: &KeycodeDatabase) -> DemoState {
    let mut state = DemoState::default();
    state.keymap = vec![0; DEMO_LAYERS * DEMO_ROWS * DEMO_COLS];
    state.encoders = vec![0; DEMO_LAYERS * 2];

    let row0 = [
        "KC_ESC", "KC_1", "KC_2", "KC_3", "KC_4", "KC_5", "KC_6", "KC_7", "KC_8", "KC_9", "KC_0",
        "KC_MINS", "KC_EQL", "KC_BSPC",
    ];
    for (col, code) in row0.iter().enumerate() {
        set_key(&mut state.keymap, 0, 0, col, code, db);
    }
    set_key(&mut state.keymap, 0, 0, 14, "KC_NO", db);

    let row1 = [
        "KC_TAB", "KC_Q", "KC_W", "KC_E", "KC_R", "KC_T", "KC_Y", "KC_U", "KC_I", "KC_O", "KC_P",
        "KC_LBRC", "KC_RBRC", "KC_BSLS",
    ];
    for (col, code) in row1.iter().enumerate() {
        set_key(&mut state.keymap, 0, 1, col, code, db);
    }

    let row2 = [
        "KC_CAPS", "KC_A", "KC_S", "KC_D", "KC_F", "KC_G", "KC_H", "KC_J", "KC_K", "KC_L",
        "KC_SCLN", "KC_QUOT", "KC_ENT",
    ];
    for (col, code) in row2.iter().enumerate() {
        set_key(&mut state.keymap, 0, 2, col, code, db);
    }

    let row3 = [
        "KC_LSFT", "KC_Z", "KC_X", "KC_C", "KC_V", "KC_B", "KC_N", "KC_M", "KC_COMM", "KC_DOT",
        "KC_SLSH", "KC_RSFT",
    ];
    for (col, code) in row3.iter().enumerate() {
        set_key(&mut state.keymap, 0, 3, col, code, db);
    }

    let row4 = [
        "KC_LCTL", "KC_LGUI", "KC_LALT", "KC_SPC", "KC_RALT", "MO(1)", "MO(2)",
    ];
    for (col, code) in row4.iter().enumerate() {
        set_key(&mut state.keymap, 0, 4, col, code, db);
    }

    let fkeys = [
        "KC_F1", "KC_F2", "KC_F3", "KC_F4", "KC_F5", "KC_F6", "KC_F7", "KC_F8", "KC_F9", "KC_F10",
        "KC_F11", "KC_F12",
    ];
    for (col, code) in fkeys.iter().enumerate() {
        set_key(&mut state.keymap, 1, 0, col, code, db);
    }
    set_key(&mut state.keymap, 1, 0, 12, "KC_PSCR", db);
    set_key(&mut state.keymap, 1, 0, 13, "KC_DEL", db);
    set_key(&mut state.keymap, 1, 0, 14, "KC_NO", db);
    set_key(&mut state.keymap, 1, 2, 9, "KC_LEFT", db);
    set_key(&mut state.keymap, 1, 2, 10, "KC_DOWN", db);
    set_key(&mut state.keymap, 1, 2, 11, "KC_UP", db);
    set_key(&mut state.keymap, 1, 2, 12, "KC_RGHT", db);
    set_key(&mut state.keymap, 1, 1, 11, "KC_HOME", db);
    set_key(&mut state.keymap, 1, 1, 12, "KC_PGUP", db);
    set_key(&mut state.keymap, 1, 3, 10, "KC_END", db);
    set_key(&mut state.keymap, 1, 3, 11, "KC_PGDN", db);

    let media = [
        "KC_TRNS", "KC_MPLY", "KC_MPRV", "KC_MNXT", "KC_VOLD", "KC_VOLU", "KC_MUTE",
    ];
    for (col, code) in media.iter().enumerate() {
        set_key(&mut state.keymap, 2, 0, col, code, db);
    }

    let light = [
        "KC_TRNS", "UG_TOGG", "UG_NEXT", "UG_PREV", "UG_HUEU", "UG_HUED", "UG_SATU", "UG_SATD",
        "UG_VALU", "UG_VALD", "UG_SPDU", "UG_SPDD",
    ];
    for (col, code) in light.iter().enumerate() {
        set_key(&mut state.keymap, 3, 0, col, code, db);
    }

    state.encoders[0] = kc("KC_VOLD", db);
    state.encoders[1] = kc("KC_VOLU", db);
    state.encoders[2] = kc("KC_PGDN", db);
    state.encoders[3] = kc("KC_PGUP", db);

    let mut macro_list: Vec<macros::MacroSequence> = Vec::new();
    for expression in ["Hello from QQVia!", "{KC_LCTL,KC_C}", "QQVia {50} macro"] {
        macro_list.push(macros::parse_expression(expression, db).unwrap_or_default());
    }
    while macro_list.len() < 8 {
        macro_list.push(Vec::new());
    }
    let mut buffer = macros::to_buffer(&macro_list, 13, db);
    buffer.resize(512, 0);
    buffer.truncate(512);
    state.macros = buffer;

    state.custom.insert(0x0001, vec![200]);
    state.custom.insert(0x0002, vec![3]);
    state.custom.insert(0x0003, vec![128]);
    state.custom.insert(0x0004, vec![170, 210]);
    state.custom.insert(0x0005, vec![5]);
    state.custom.insert(0x0006, vec![0]);
    state
}

fn demo_state_cell(db: &KeycodeDatabase) -> &'static Mutex<DemoState> {
    static DEMO_STATE: OnceLock<Mutex<DemoState>> = OnceLock::new();
    DEMO_STATE.get_or_init(|| Mutex::new(build_demo_defaults(db)))
}

pub struct DemoTransport {
    open: bool,
    pending: Vec<u8>,
    state: DemoState,
    db: KeycodeDatabase,
}

impl DemoTransport {
    pub fn new(db: &KeycodeDatabase) -> Self {
        let state = demo_state_cell(db)
            .lock()
            .map(|state| state.clone())
            .unwrap_or_else(|_| build_demo_defaults(db));
        Self {
            open: false,
            pending: Vec::new(),
            state,
            db: db.clone(),
        }
    }

    fn handle(&mut self, command: &[u8]) -> Vec<u8> {
        let mut reply = vec![0u8; REPORT_SIZE];
        if let Some(first) = command.first() {
            reply[0] = *first;
        }
        if command.is_empty() {
            return reply;
        }
        let arg = |index: usize| -> u8 { command.get(index).copied().unwrap_or(0) };
        let command_id = command[0];

        match command_id {
            GET_PROTOCOL_VERSION => {
                reply[1] = 0x00;
                reply[2] = 0x0D;
            }
            GET_KEYBOARD_VALUE => {
                let value_id = arg(1);
                reply[1] = value_id;
                match value_id {
                    VALUE_LAYOUT_OPTIONS => {
                        let value = self.state.layout_options;
                        reply[2] = (value >> 24) as u8;
                        reply[3] = (value >> 16) as u8;
                        reply[4] = (value >> 8) as u8;
                        reply[5] = value as u8;
                    }
                    VALUE_UPTIME => {
                        let value = self.state.uptime;
                        reply[2] = (value >> 24) as u8;
                        reply[3] = (value >> 16) as u8;
                        reply[4] = (value >> 8) as u8;
                        reply[5] = value as u8;
                    }
                    VALUE_FIRMWARE_VERSION => reply[2..6].copy_from_slice(&[0, 1, 0, 0]),
                    VALUE_KEYCODES_VERSION => reply[2..6].copy_from_slice(&[0, 0, 0, 9]),
                    VALUE_SWITCH_MATRIX_STATE => {
                        let offset = arg(2) as usize;
                        let bytes_per_row = (DEMO_COLS + 7) / 8;
                        let mut out = 3;
                        let mut row = 0;
                        while row < DEMO_ROWS && row + offset < DEMO_ROWS {
                            for _ in 0..bytes_per_row {
                                if out < REPORT_SIZE {
                                    reply[out] = 0;
                                    out += 1;
                                }
                            }
                            row += 1;
                        }
                    }
                    _ => reply[0] = UNHANDLED,
                }
            }
            SET_KEYBOARD_VALUE => {
                let value_id = arg(1);
                if value_id == VALUE_LAYOUT_OPTIONS {
                    self.state.layout_options = ((arg(2) as u32) << 24)
                        | ((arg(3) as u32) << 16)
                        | ((arg(4) as u32) << 8)
                        | arg(5) as u32;
                } else if value_id != VALUE_DEVICE_INDICATION {
                    reply[0] = UNHANDLED;
                }
            }
            GET_KEYCODE => {
                let layer = arg(1) as usize;
                let row = arg(2) as usize;
                let col = arg(3) as usize;
                let index = layer * DEMO_ROWS * DEMO_COLS + row * DEMO_COLS + col;
                let value = self.state.keymap.get(index).copied().unwrap_or(0);
                reply[4] = (value >> 8) as u8;
                reply[5] = value as u8;
            }
            SET_KEYCODE => {
                let layer = arg(1) as usize;
                let row = arg(2) as usize;
                let col = arg(3) as usize;
                let index = layer * DEMO_ROWS * DEMO_COLS + row * DEMO_COLS + col;
                if index < self.state.keymap.len() {
                    self.state.keymap[index] = (((arg(4) as u16) << 8) | arg(5) as u16) & 0xFFFF;
                }
            }
            RESET_KEYMAP => {
                let defaults = build_demo_defaults(&self.db);
                self.state.keymap = defaults.keymap;
                self.state.encoders = defaults.encoders;
            }
            GET_LAYER_COUNT => reply[1] = DEMO_LAYERS as u8,
            GET_BUFFER => {
                let offset = ((arg(1) as usize) << 8) | arg(2) as usize;
                let size = (arg(3) as usize).min(MAX_CHUNK);
                for index in 0..size {
                    let byte_index = offset + index;
                    let key_index = byte_index / 2;
                    let high = byte_index % 2 == 0;
                    let value = self.state.keymap.get(key_index).copied().unwrap_or(0);
                    reply[4 + index] = if high {
                        (value >> 8) as u8
                    } else {
                        value as u8
                    };
                }
            }
            SET_BUFFER => {
                let offset = ((arg(1) as usize) << 8) | arg(2) as usize;
                let size = (arg(3) as usize).min(MAX_CHUNK);
                for index in 0..size {
                    let byte_index = offset + index;
                    let key_index = byte_index / 2;
                    if key_index >= self.state.keymap.len() {
                        continue;
                    }
                    let value = arg(4 + index);
                    if byte_index % 2 == 0 {
                        self.state.keymap[key_index] =
                            (self.state.keymap[key_index] & 0x00FF) | ((value as u16) << 8);
                    } else {
                        self.state.keymap[key_index] =
                            (self.state.keymap[key_index] & 0xFF00) | value as u16;
                    }
                }
            }
            GET_ENCODER => {
                let layer = arg(1) as usize;
                let index = arg(2) as usize;
                let direction = if arg(3) != 0 { 1 } else { 0 };
                let slot = layer * 2 + direction;
                let value = if index == 0 && slot < self.state.encoders.len() {
                    self.state.encoders[slot]
                } else {
                    0
                };
                reply[4] = (value >> 8) as u8;
                reply[5] = value as u8;
            }
            SET_ENCODER => {
                let layer = arg(1) as usize;
                let index = arg(2) as usize;
                let direction = if arg(3) != 0 { 1 } else { 0 };
                let slot = layer * 2 + direction;
                if index == 0 && slot < self.state.encoders.len() {
                    self.state.encoders[slot] = (((arg(4) as u16) << 8) | arg(5) as u16) & 0xFFFF;
                }
            }
            MACRO_GET_COUNT => reply[1] = 8,
            MACRO_GET_BUFFER_SIZE => {
                reply[1] = (self.state.macros.len() >> 8) as u8;
                reply[2] = self.state.macros.len() as u8;
            }
            MACRO_GET_BUFFER => {
                let offset = ((arg(1) as usize) << 8) | arg(2) as usize;
                let size = (arg(3) as usize).min(MAX_CHUNK);
                for index in 0..size {
                    if offset + index < self.state.macros.len() {
                        reply[4 + index] = self.state.macros[offset + index];
                    }
                }
            }
            MACRO_SET_BUFFER => {
                let offset = ((arg(1) as usize) << 8) | arg(2) as usize;
                let size = (arg(3) as usize).min(MAX_CHUNK);
                if offset + size > self.state.macros.len() {
                    self.state.macros.resize(offset + size, 0);
                }
                for index in 0..size {
                    self.state.macros[offset + index] = arg(4 + index);
                }
            }
            MACRO_RESET => {
                for byte in &mut self.state.macros {
                    *byte = 0;
                }
            }
            CUSTOM_GET_VALUE => {
                let channel = arg(1);
                let value_id = arg(2);
                reply[1] = channel;
                reply[2] = value_id;
                let key = ((channel as u16) << 8) | value_id as u16;
                if let Some(value) = self.state.custom.get(&key) {
                    for (index, byte) in value.iter().enumerate() {
                        if 3 + index < REPORT_SIZE {
                            reply[3 + index] = *byte;
                        }
                    }
                }
            }
            CUSTOM_SET_VALUE => {
                let channel = arg(1);
                let value_id = arg(2);
                let mut value = command[3..].to_vec();
                while value.len() > 1 && value.last() == Some(&0) {
                    value.pop();
                }
                let key = ((channel as u16) << 8) | value_id as u16;
                self.state.custom.insert(key, value);
            }
            CUSTOM_SAVE => {}
            EEPROM_RESET => {
                self.state = build_demo_defaults(&self.db);
            }
            BOOTLOADER_JUMP => reply[0] = UNHANDLED,
            _ => reply[0] = UNHANDLED,
        }
        if let Ok(mut state) = demo_state_cell(&self.db).lock() {
            *state = self.state.clone();
        }
        reply
    }
}

impl Transport for DemoTransport {
    fn descriptor(&self) -> DeviceDescriptor {
        DeviceDescriptor {
            name: "QQVia Demo 65".to_string(),
            manufacturer: "QQVia".to_string(),
            serial: "DEMO-0001".to_string(),
            path: "demo://keyboard".to_string(),
            vendor_id: 0x1209,
            product_id: 0x0001,
            demo: true,
        }
    }

    fn open(&mut self) -> Result<(), ViaError> {
        self.open = true;
        Ok(())
    }

    fn close(&mut self) {
        self.open = false;
    }

    fn is_open(&self) -> bool {
        self.open
    }

    fn send_report(&mut self, report: &[u8]) -> Result<(), ViaError> {
        if !self.open {
            return Err(ViaError("The demo keyboard is not open.".to_string()));
        }
        self.pending = self.handle(report);
        Ok(())
    }

    fn read_report(&mut self, _timeout: f64) -> Result<Vec<u8>, ViaError> {
        if !self.open {
            return Err(ViaError("The demo keyboard is not open.".to_string()));
        }
        Ok(std::mem::take(&mut self.pending))
    }

    fn supports_bootloader(&self) -> bool {
        false
    }
}

// ---------------------------------------------------------------------------
// Raw HID transport
// ---------------------------------------------------------------------------

#[derive(Clone, Debug, Default)]
pub struct HidDeviceInfo {
    pub path: String,
    pub name: String,
    pub manufacturer: String,
    pub serial: String,
    pub vendor_id: u16,
    pub product_id: u16,
    pub bus: u16,
    pub raw_hid: bool,
}

fn read_text(path: &std::path::Path) -> String {
    fs::read_to_string(path)
        .unwrap_or_default()
        .trim()
        .to_string()
}

fn read_binary(path: &std::path::Path) -> Vec<u8> {
    fs::read(path).unwrap_or_default()
}

fn read_item_value(descriptor: &[u8], start: usize, size: usize) -> u32 {
    let mut value = 0u32;
    for index in 0..size {
        if start + index < descriptor.len() {
            value |= (descriptor[start + index] as u32) << (8 * index);
        }
    }
    value
}

pub fn is_raw_hid_descriptor(descriptor: &[u8]) -> bool {
    if descriptor.is_empty() {
        return false;
    }
    let mut usage_page = 0u32;
    let mut local_usages: Vec<u32> = Vec::new();
    let mut index = 0;
    while index < descriptor.len() {
        let prefix = descriptor[index];
        index += 1;
        if prefix == 0xFE {
            if index + 1 >= descriptor.len() {
                break;
            }
            let data_size = descriptor[index] as usize;
            index += 2 + data_size;
            continue;
        }
        let mut size = (prefix & 0x03) as usize;
        if size == 3 {
            size = 4;
        }
        if index + size > descriptor.len() {
            break;
        }
        let value = read_item_value(descriptor, index, size);
        index += size;
        let item_type = (prefix >> 2) & 0x03;
        let tag = (prefix >> 4) & 0x0F;
        if item_type == 1 {
            if tag == 0 {
                usage_page = value;
            }
        } else if item_type == 2 {
            if tag == 0 {
                local_usages.push(value);
            }
        } else if item_type == 0 {
            let collection = tag == 10;
            let end_collection = tag == 12;
            if collection {
                for usage in &local_usages {
                    let mut page = usage_page;
                    let item_id = *usage & 0xFFFF;
                    if size == 4 {
                        page = (*usage >> 16) & 0xFFFF;
                    }
                    if page == 0xFF60 && item_id == 0x61 {
                        return true;
                    }
                }
            }
            if collection || end_collection || matches!(tag, 8 | 9 | 11) {
                local_usages.clear();
            }
        }
    }
    false
}

pub fn describe_error(code: i32) -> String {
    match code {
        libc::EACCES => "Permission denied. Install the udev rule from docs/udev.md or grant read/write access to /dev/hidraw*.".to_string(),
        libc::ENOENT => "The device disappeared. Reconnect it and refresh.".to_string(),
        libc::EBUSY => "The device is busy. Close other configurators using it.".to_string(),
        _ => std::io::Error::from_raw_os_error(code).to_string(),
    }
}

pub fn enumerate_devices() -> Vec<HidDeviceInfo> {
    let mut devices = Vec::new();
    let base_dir = std::path::Path::new("/sys/class/hidraw");
    let Ok(entries) = fs::read_dir(base_dir) else {
        return devices;
    };
    let mut names: Vec<String> = entries
        .filter_map(|entry| entry.ok())
        .map(|entry| entry.file_name().to_string_lossy().to_string())
        .filter(|name| name.starts_with("hidraw"))
        .collect();
    names.sort();
    for entry in names {
        let base = base_dir.join(&entry);
        let uevent = read_text(&base.join("device/uevent"));
        if uevent.is_empty() {
            continue;
        }
        let mut info = HidDeviceInfo {
            path: format!("/dev/{entry}"),
            ..Default::default()
        };
        for line in uevent.lines() {
            let Some((key, value)) = line.split_once('=') else {
                continue;
            };
            match key {
                "HID_ID" => {
                    let parts: Vec<&str> = value.split(':').collect();
                    if parts.len() == 3 {
                        info.bus = u16::from_str_radix(parts[0], 16).unwrap_or(0);
                        info.vendor_id = u16::from_str_radix(parts[1], 16).unwrap_or(0);
                        info.product_id = u16::from_str_radix(parts[2], 16).unwrap_or(0);
                    }
                }
                "HID_NAME" => info.name = value.to_string(),
                "HID_UNIQ" => info.serial = value.to_string(),
                _ => {}
            }
        }
        if info.vendor_id == 0 && info.product_id == 0 {
            continue;
        }
        info.raw_hid = is_raw_hid_descriptor(&read_binary(&base.join("device/report_descriptor")));
        for candidate in [
            base.join("device/../../manufacturer"),
            base.join("device/../../../manufacturer"),
            base.join("device/manufacturer"),
        ] {
            let text = read_text(&candidate);
            if !text.is_empty() {
                info.manufacturer = text;
                break;
            }
        }
        devices.push(info);
    }
    devices.sort_by(|a, b| {
        (!a.raw_hid, a.name.as_str(), a.path.as_str()).cmp(&(
            !b.raw_hid,
            b.name.as_str(),
            b.path.as_str(),
        ))
    });
    devices
}

pub struct HidTransport {
    pub info: HidDeviceInfo,
    fd: i32,
    use_report_id: bool,
}

impl HidTransport {
    pub fn new(info: HidDeviceInfo) -> Self {
        Self {
            info,
            fd: -1,
            use_report_id: true,
        }
    }
}

impl Transport for HidTransport {
    fn descriptor(&self) -> DeviceDescriptor {
        DeviceDescriptor {
            name: if self.info.name.is_empty() {
                "HID keyboard".to_string()
            } else {
                self.info.name.clone()
            },
            manufacturer: self.info.manufacturer.clone(),
            serial: self.info.serial.clone(),
            path: self.info.path.clone(),
            vendor_id: self.info.vendor_id,
            product_id: self.info.product_id,
            demo: false,
        }
    }

    fn open(&mut self) -> Result<(), ViaError> {
        self.close();
        let c_path = CString::new(self.info.path.clone())
            .map_err(|_| ViaError("Invalid device path.".to_string()))?;
        let fd = unsafe {
            libc::open(
                c_path.as_ptr(),
                libc::O_RDWR | libc::O_NONBLOCK | libc::O_CLOEXEC,
            )
        };
        if fd < 0 {
            let error = std::io::Error::last_os_error();
            return Err(ViaError(format!(
                "Cannot open {}: {}",
                self.info.path,
                describe_error(error.raw_os_error().unwrap_or(libc::EIO))
            )));
        }
        self.fd = fd;
        Ok(())
    }

    fn close(&mut self) {
        if self.fd >= 0 {
            unsafe {
                libc::close(self.fd);
            }
            self.fd = -1;
        }
    }

    fn is_open(&self) -> bool {
        self.fd >= 0
    }

    fn send_report(&mut self, report: &[u8]) -> Result<(), ViaError> {
        if self.fd < 0 {
            return Err(ViaError("Device is not open.".to_string()));
        }
        let mut payload = report.to_vec();
        payload.resize(REPORT_SIZE, 0);
        payload.truncate(REPORT_SIZE);

        for _attempt in 0..2 {
            let mut buffer = Vec::with_capacity(payload.len() + 1);
            if self.use_report_id {
                buffer.push(0);
            }
            buffer.extend_from_slice(&payload);
            let mut written = 0;
            let mut failed = false;
            while written < buffer.len() {
                let count = unsafe {
                    libc::write(
                        self.fd,
                        buffer[written..].as_ptr() as *const libc::c_void,
                        buffer.len() - written,
                    )
                };
                if count < 0 {
                    let error = std::io::Error::last_os_error();
                    let code = error.raw_os_error().unwrap_or(libc::EIO);
                    if code == libc::EAGAIN || code == libc::EWOULDBLOCK {
                        let mut pollfd = libc::pollfd {
                            fd: self.fd,
                            events: libc::POLLOUT,
                            revents: 0,
                        };
                        if unsafe { libc::poll(&mut pollfd, 1, 500) } <= 0 {
                            failed = true;
                            break;
                        }
                        continue;
                    }
                    if code == libc::EINVAL || code == libc::EOPNOTSUPP {
                        self.use_report_id = !self.use_report_id;
                        failed = true;
                        break;
                    }
                    return Err(ViaError(format!(
                        "USB write failed: {}",
                        describe_error(code)
                    )));
                }
                if count <= 0 {
                    failed = true;
                    break;
                }
                written += count as usize;
            }
            if !failed {
                return Ok(());
            }
        }
        Err(ViaError(
            "USB write failed after retrying both report layouts.".to_string(),
        ))
    }

    fn read_report(&mut self, timeout: f64) -> Result<Vec<u8>, ViaError> {
        if self.fd < 0 {
            return Err(ViaError("Device is not open.".to_string()));
        }
        let mut pollfd = libc::pollfd {
            fd: self.fd,
            events: libc::POLLIN,
            revents: 0,
        };
        let millis = (timeout.max(0.0) * 1000.0).round() as i32;
        let ready = unsafe { libc::poll(&mut pollfd, 1, millis) };
        if ready < 0 {
            let error = std::io::Error::last_os_error();
            return Err(ViaError(format!(
                "USB poll failed: {}",
                describe_error(error.raw_os_error().unwrap_or(libc::EIO))
            )));
        }
        if ready == 0 {
            return Ok(Vec::new());
        }
        let mut data = vec![0u8; 64];
        let count =
            unsafe { libc::read(self.fd, data.as_mut_ptr() as *mut libc::c_void, data.len()) };
        if count < 0 {
            let error = std::io::Error::last_os_error();
            let code = error.raw_os_error().unwrap_or(libc::EIO);
            if code == libc::EAGAIN || code == libc::EWOULDBLOCK {
                return Ok(Vec::new());
            }
            return Err(ViaError(format!(
                "USB read failed: {}",
                describe_error(code)
            )));
        }
        data.truncate(count as usize);
        if data.len() > REPORT_SIZE && data.first() == Some(&0) {
            data.remove(0);
        }
        data.truncate(REPORT_SIZE);
        Ok(data)
    }
}

// ---------------------------------------------------------------------------
// VIA client
// ---------------------------------------------------------------------------

pub fn hex_dump(data: &[u8], max_bytes: usize) -> String {
    let count = max_bytes.min(data.len());
    let mut parts: Vec<String> = data[..count]
        .iter()
        .map(|byte| format!("{byte:02X}"))
        .collect();
    if data.len() > count {
        parts.push("…".to_string());
    }
    parts.join(" ")
}

pub struct Client {
    pub transport: Box<dyn Transport>,
    pub state: DeviceState,
    pub connected: bool,
    pub log: Arc<Mutex<Vec<String>>>,
}

impl Client {
    pub fn new(transport: Box<dyn Transport>, log: Arc<Mutex<Vec<String>>>) -> Self {
        Self {
            transport,
            state: DeviceState::default(),
            connected: false,
            log,
        }
    }

    fn log_line(&self, line: impl Into<String>) {
        if let Ok(mut lines) = self.log.lock() {
            lines.push(line.into());
            if lines.len() > 500 {
                let split = lines.len() - 500;
                lines.drain(0..split);
            }
        }
    }

    pub fn descriptor(&self) -> DeviceDescriptor {
        self.transport.descriptor()
    }

    pub fn disconnect(&mut self) {
        if self.transport.is_open() {
            self.transport.close();
        }
        self.connected = false;
    }

    pub fn request(&mut self, command: &[u8], timeout: f64) -> Result<Vec<u8>, ViaError> {
        if !self.transport.is_open() {
            return Err(ViaError("Device is not open.".to_string()));
        }
        let mut out = command.to_vec();
        out.resize(REPORT_SIZE, 0);
        out.truncate(REPORT_SIZE);

        for _attempt in 0..2 {
            self.log_line(format!("→ {}", hex_dump(&out, 32)));
            if let Err(error) = self.transport.send_report(&out) {
                self.log_line(format!("✖ {error}"));
                return Err(error);
            }
            let data = match self.transport.read_report(timeout) {
                Ok(data) => data,
                Err(error) => {
                    self.log_line(format!("✖ {error}"));
                    return Err(error);
                }
            };
            if data.is_empty() {
                self.log_line("… timeout, retrying".to_string());
                continue;
            }
            self.log_line(format!("← {}", hex_dump(&data, 32)));
            let command_id = out[0];
            if data[0] == UNHANDLED {
                return Err(ViaError(format!(
                    "The keyboard does not support command 0x{command_id:02x}."
                )));
            }
            if data[0] != command_id {
                continue;
            }
            let mut data = data;
            data.resize(REPORT_SIZE, 0);
            data.truncate(REPORT_SIZE);
            return Ok(data);
        }
        Err(ViaError(
            "The keyboard did not answer. Check that it is connected and unlocked.".to_string(),
        ))
    }

    fn u32_at(data: &[u8], offset: usize) -> u32 {
        if data.len() < offset + 4 {
            return 0;
        }
        ((data[offset] as u32) << 24)
            | ((data[offset + 1] as u32) << 16)
            | ((data[offset + 2] as u32) << 8)
            | data[offset + 3] as u32
    }

    pub fn read_protocol_version(&mut self) -> Result<u8, ViaError> {
        let reply = self.request(&[GET_PROTOCOL_VERSION], 0.9)?;
        Ok(((((reply[1] as u16) << 8) | reply[2] as u16) & 0xFF) as u8)
    }

    pub fn read_layer_count(&mut self) -> Result<usize, ViaError> {
        let reply = self.request(&[GET_LAYER_COUNT], 0.9)?;
        Ok(reply[1] as usize)
    }

    pub fn read_layout_options(&mut self) -> Result<u32, ViaError> {
        let reply = self.request(&[GET_KEYBOARD_VALUE, VALUE_LAYOUT_OPTIONS], 0.9)?;
        Ok(Self::u32_at(&reply, 2))
    }

    pub fn write_layout_options(&mut self, options: u32) -> Result<(), ViaError> {
        self.request(
            &[
                SET_KEYBOARD_VALUE,
                VALUE_LAYOUT_OPTIONS,
                (options >> 24) as u8,
                (options >> 16) as u8,
                (options >> 8) as u8,
                options as u8,
            ],
            0.9,
        )?;
        Ok(())
    }

    pub fn read_uptime(&mut self) -> Result<u32, ViaError> {
        let reply = self.request(&[GET_KEYBOARD_VALUE, VALUE_UPTIME], 0.9)?;
        Ok(Self::u32_at(&reply, 2))
    }

    pub fn read_firmware_version(&mut self) -> Result<u32, ViaError> {
        let reply = self.request(&[GET_KEYBOARD_VALUE, VALUE_FIRMWARE_VERSION], 0.9)?;
        Ok(Self::u32_at(&reply, 2))
    }

    pub fn read_keycodes_version(&mut self) -> Result<u32, ViaError> {
        let reply = self.request(&[GET_KEYBOARD_VALUE, VALUE_KEYCODES_VERSION], 0.9)?;
        Ok(Self::u32_at(&reply, 2))
    }

    pub fn device_indication(&mut self, value: u8) -> Result<(), ViaError> {
        self.request(&[SET_KEYBOARD_VALUE, VALUE_DEVICE_INDICATION, value], 0.9)?;
        Ok(())
    }

    pub fn read_keycode(&mut self, layer: u8, row: u8, col: u8) -> Result<u16, ViaError> {
        let reply = self.request(&[GET_KEYCODE, layer, row, col], 0.9)?;
        Ok(((reply[4] as u16) << 8) | reply[5] as u16)
    }

    pub fn write_keycode(
        &mut self,
        layer: usize,
        row: usize,
        col: usize,
        keycode: u16,
    ) -> Result<(), ViaError> {
        self.request(
            &[
                SET_KEYCODE,
                layer as u8,
                row as u8,
                col as u8,
                (keycode >> 8) as u8,
                keycode as u8,
            ],
            0.9,
        )?;
        Ok(())
    }

    pub fn read_keymap(
        &mut self,
        rows: usize,
        cols: usize,
        layers: usize,
    ) -> Result<Vec<Vec<u16>>, ViaError> {
        let length = rows * cols;
        if length == 0 || layers == 0 {
            return Err(ViaError("Invalid matrix dimensions.".to_string()));
        }
        let mut out = Vec::with_capacity(layers);
        if self.state.protocol >= 8 {
            let byte_count = length * 2;
            for layer in 0..layers {
                let mut keys = Vec::with_capacity(length);
                let mut offset = 0;
                while offset < byte_count {
                    let chunk = MAX_CHUNK.min(byte_count - offset);
                    let absolute = layer * byte_count + offset;
                    let reply = self.request(
                        &[
                            GET_BUFFER,
                            (absolute >> 8) as u8,
                            absolute as u8,
                            chunk as u8,
                        ],
                        0.9,
                    )?;
                    let mut index = 0;
                    while index + 1 < chunk {
                        let reply_index = 4 + index;
                        if reply_index + 1 >= reply.len() {
                            break;
                        }
                        keys.push(
                            ((reply[reply_index] as u16) << 8) | reply[reply_index + 1] as u16,
                        );
                        index += 2;
                    }
                    offset += chunk;
                }
                keys.resize(length, 0);
                out.push(keys);
            }
        } else {
            for layer in 0..layers {
                let mut keys = Vec::with_capacity(length);
                for index in 0..length {
                    keys.push(self.read_keycode(
                        layer as u8,
                        (index / cols) as u8,
                        (index % cols) as u8,
                    )?);
                }
                out.push(keys);
            }
        }
        Ok(out)
    }

    pub fn write_keymap(&mut self, keymap: &[Vec<u16>], cols: usize) -> Result<(), ViaError> {
        if self.state.protocol >= 8 {
            let mut data = Vec::new();
            for layer in keymap {
                for value in layer {
                    data.push((value >> 8) as u8);
                    data.push(*value as u8);
                }
            }
            let mut offset = 0;
            while offset < data.len() {
                let chunk = MAX_CHUNK.min(data.len() - offset);
                let mut command = vec![SET_BUFFER, (offset >> 8) as u8, offset as u8, chunk as u8];
                command.extend_from_slice(&data[offset..offset + chunk]);
                self.request(&command, 0.9)?;
                offset += chunk;
            }
            return Ok(());
        }
        if cols == 0 {
            return Err(ViaError("Invalid matrix dimensions.".to_string()));
        }
        for (layer, keys) in keymap.iter().enumerate() {
            for (index, value) in keys.iter().enumerate() {
                self.write_keycode(layer, index / cols, index % cols, *value)?;
            }
        }
        Ok(())
    }

    pub fn reset_keymap(&mut self) -> Result<(), ViaError> {
        self.request(&[RESET_KEYMAP], 0.9)?;
        Ok(())
    }

    pub fn read_encoder(
        &mut self,
        layer: usize,
        index: usize,
        clockwise: bool,
    ) -> Result<u16, ViaError> {
        let reply = self.request(
            &[
                GET_ENCODER,
                layer as u8,
                index as u8,
                if clockwise { 1 } else { 0 },
            ],
            0.9,
        )?;
        Ok(((reply[4] as u16) << 8) | reply[5] as u16)
    }

    pub fn write_encoder(
        &mut self,
        layer: usize,
        index: usize,
        clockwise: bool,
        keycode: u16,
    ) -> Result<(), ViaError> {
        self.request(
            &[
                SET_ENCODER,
                layer as u8,
                index as u8,
                if clockwise { 1 } else { 0 },
                (keycode >> 8) as u8,
                keycode as u8,
            ],
            0.9,
        )?;
        Ok(())
    }

    pub fn read_macro_info(&mut self) -> Result<(), ViaError> {
        let reply = self.request(&[MACRO_GET_COUNT], 0.9)?;
        self.state.macro_count = reply[1] as usize;
        let reply = self.request(&[MACRO_GET_BUFFER_SIZE], 0.9)?;
        self.state.macro_buffer_size = ((reply[1] as usize) << 8) | reply[2] as usize;
        self.state.macros_supported =
            self.state.macro_count > 0 && self.state.macro_buffer_size > 0;
        Ok(())
    }

    pub fn read_macro_buffer(&mut self) -> Result<Vec<u8>, ViaError> {
        if !self.state.macros_supported || self.state.macro_buffer_size == 0 {
            return Ok(Vec::new());
        }
        let mut out = Vec::new();
        let mut offset = 0;
        while offset < self.state.macro_buffer_size {
            let chunk = MAX_CHUNK.min(self.state.macro_buffer_size - offset);
            let reply = self.request(
                &[
                    MACRO_GET_BUFFER,
                    (offset >> 8) as u8,
                    offset as u8,
                    chunk as u8,
                ],
                0.9,
            )?;
            out.extend_from_slice(&reply[4..4 + chunk]);
            offset += chunk;
        }
        Ok(out)
    }

    pub fn write_macro_buffer(&mut self, buffer: &[u8]) -> Result<(), ViaError> {
        if !self.state.macros_supported {
            return Err(ViaError(
                "Macros are not supported by this keyboard.".to_string(),
            ));
        }
        if buffer.len() > self.state.macro_buffer_size {
            return Err(ViaError(format!(
                "The macro buffer is too small ({} bytes).",
                self.state.macro_buffer_size
            )));
        }
        self.reset_macros()?;
        let last_offset = self.state.macro_buffer_size.saturating_sub(1);
        let mut command = vec![
            MACRO_SET_BUFFER,
            (last_offset >> 8) as u8,
            last_offset as u8,
            1,
        ];
        command.push(0xFF);
        self.request(&command, 0.9)?;

        let mut offset = 0;
        while offset < buffer.len() {
            let end = (offset + MAX_CHUNK).min(buffer.len());
            let mut command = vec![
                MACRO_SET_BUFFER,
                (offset >> 8) as u8,
                offset as u8,
                (end - offset) as u8,
            ];
            command.extend_from_slice(&buffer[offset..end]);
            self.request(&command, 0.9)?;
            offset = end;
        }

        let command = vec![
            MACRO_SET_BUFFER,
            (last_offset >> 8) as u8,
            last_offset as u8,
            1,
            0,
        ];
        self.request(&command, 0.9)?;
        Ok(())
    }

    pub fn reset_macros(&mut self) -> Result<(), ViaError> {
        self.request(&[MACRO_RESET], 0.9)?;
        Ok(())
    }

    pub fn get_custom_value(
        &mut self,
        channel: u8,
        value_id: u8,
        expected: usize,
        timeout: f64,
    ) -> Result<Vec<u8>, ViaError> {
        let reply = self.request(&[CUSTOM_GET_VALUE, channel, value_id], timeout)?;
        let mut value = reply[3..(3 + expected).min(reply.len())].to_vec();
        value.resize(expected, 0);
        Ok(value)
    }

    pub fn set_custom_value(
        &mut self,
        channel: u8,
        value_id: u8,
        value: &[u8],
    ) -> Result<(), ViaError> {
        let mut command = vec![CUSTOM_SET_VALUE, channel, value_id];
        command.extend_from_slice(value);
        self.request(&command, 0.9)?;
        Ok(())
    }

    pub fn save_custom_values(&mut self) -> Result<(), ViaError> {
        self.request(&[CUSTOM_SAVE], 0.9)?;
        Ok(())
    }

    pub fn read_matrix_state(&mut self, offset: u8, timeout: f64) -> Result<Vec<u8>, ViaError> {
        let reply = self.request(
            &[GET_KEYBOARD_VALUE, VALUE_SWITCH_MATRIX_STATE, offset],
            timeout,
        )?;
        Ok(reply[3..].to_vec())
    }

    pub fn eeprom_reset(&mut self) -> Result<(), ViaError> {
        self.request(&[EEPROM_RESET], 1.5)?;
        Ok(())
    }

    pub fn jump_to_bootloader(&mut self) -> Result<(), ViaError> {
        self.request(&[BOOTLOADER_JUMP], 0.9)?;
        Ok(())
    }

    pub fn connect(&mut self) -> Result<(), ViaError> {
        self.disconnect();
        self.transport.open()?;
        self.state = DeviceState::default();
        let result = (|| -> Result<(), ViaError> {
            self.state.protocol = self.read_protocol_version()?;
            if self.state.protocol < 9 || self.state.protocol > 0x0F {
                return Err(ViaError(format!(
                    "Unsupported VIA protocol version {} (expected 9 through 15).",
                    self.state.protocol
                )));
            }
            self.state.layer_count = self.read_layer_count().unwrap_or(0);
            if self.state.layer_count == 0 {
                self.state.layer_count = 4;
            }
            self.state.firmware_version = self.read_firmware_version().unwrap_or(0);
            self.state.keycodes_version = self.read_keycodes_version().unwrap_or(0);
            let _ = self.read_macro_info();
            Ok(())
        })();
        if let Err(error) = result {
            self.disconnect();
            return Err(error);
        }
        self.connected = true;
        Ok(())
    }

    pub fn protocol_name(protocol: u8) -> String {
        match protocol {
            9 => "9 (VIA 2)".to_string(),
            13 => "13 (VIA 3)".to_string(),
            _ => protocol.to_string(),
        }
    }
}

pub fn demo_reset(db: &KeycodeDatabase) -> DemoState {
    let state = build_demo_defaults(db);
    if let Ok(mut shared) = demo_state_cell(db).lock() {
        *shared = state.clone();
    }
    state
}

pub fn _unused_duration() -> Duration {
    Duration::from_millis(0)
}

pub fn _unused_path() -> PathBuf {
    PathBuf::new()
}
