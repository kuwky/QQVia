// QQVia TUI - application shell, device lifecycle, file I/O and self-test
// Copyright (C) 2026 QQVia contributors
// SPDX-License-Identifier: MIT

use std::collections::HashMap;
use std::io::stdout;
use std::path::{Path, PathBuf};
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};

use crossterm::cursor::{Hide, Show};
use crossterm::event::{
    self, DisableMouseCapture, EnableMouseCapture, Event, KeyCode, KeyEvent, KeyModifiers,
    MouseButton, MouseEvent, MouseEventKind,
};
use crossterm::execute;
use crossterm::terminal::{
    disable_raw_mode, enable_raw_mode, EnterAlternateScreen, LeaveAlternateScreen,
};
use ratatui::backend::CrosstermBackend;
use ratatui::Terminal;
use serde::Serialize;
use serde_json::Value;

use crate::definitions::Definition;
use crate::helpers::unpack_layout_options;
use crate::keycodes::KeycodeDatabase;
use crate::macros as macro_mod;
use crate::modals::{DevicePickerModal, HelpModal, LogModal, Modal, PromptModal};
use crate::model::{ConfirmAction, PickTarget, PromptAction};
use crate::pages::{create_pages, KeymapPage, MacrosPage, Page};
use crate::runtime::{load_config, save_config, Config, Runtime};
use crate::ui::{
    compact_label, pad_text, text_width, truncate, Frame as UiFrame, Hotspot, Key, Theme,
};
use crate::via::{
    enumerate_devices, Client, DemoTransport, DeviceDescriptor, DeviceState, HidTransport,
    Transport, ViaError,
};

#[derive(Serialize)]
struct SavedLayout {
    name: String,
    #[serde(rename = "vendorProductId")]
    vendor_product_id: u32,
    layers: Vec<Value>,
    #[serde(skip_serializing_if = "Option::is_none")]
    macros: Option<Vec<String>>,
    #[serde(skip_serializing_if = "Option::is_none")]
    encoders: Option<Vec<Value>>,
}

pub struct App {
    pub runtime: Runtime,
    pub start_demo: bool,
    pub start_device: Option<String>,
    pub forced_definition: Option<String>,
    pub client: Option<Client>,
    pub definition: Definition,
    pub state: DeviceState,
    pub uptime: u32,
    pub keymap: Vec<Vec<u16>>,
    pub layer_count: usize,
    pub rows: usize,
    pub cols: usize,
    pub encoder_count: usize,
    pub encoder_values: Vec<Vec<(u16, u16)>>,
    pub options: HashMap<usize, usize>,
    pub macros: Vec<macro_mod::MacroSequence>,
    pub custom_values: HashMap<(u8, u8), Vec<u8>>,
    pub data_epoch: u64,
    pub pages: Vec<Box<dyn Page>>,
    pub keymap_page_layer: usize,
    pub page_index: usize,
    pub modals: Vec<Box<dyn Modal>>,
    pub base_hotspots: Vec<Hotspot>,
    pub modal_hotspots: Vec<Hotspot>,
    pub mouse_x: i32,
    pub mouse_y: i32,
    pub running: bool,
    pub status: String,
    pub status_level: String,
    pub status_time: Instant,
    pub log_lines: Arc<Mutex<Vec<String>>>,
    pub custom_save_due: Option<Instant>,
    pub last_click: Option<(String, Instant)>,
    pub theme: Theme,
}

impl App {
    pub fn new(
        runtime: Runtime,
        start_demo: bool,
        start_device: Option<String>,
        forced_definition: Option<String>,
    ) -> Self {
        let forced_definition = forced_definition.or_else(|| {
            let saved = load_config().definition?;
            Path::new(&saved).is_file().then_some(saved)
        });
        Self {
            runtime,
            start_demo,
            start_device,
            forced_definition,
            client: None,
            definition: Definition::default(),
            state: DeviceState::default(),
            uptime: 0,
            keymap: Vec::new(),
            layer_count: 0,
            rows: 0,
            cols: 0,
            encoder_count: 0,
            encoder_values: Vec::new(),
            options: HashMap::new(),
            macros: Vec::new(),
            custom_values: HashMap::new(),
            data_epoch: 0,
            pages: create_pages(),
            keymap_page_layer: 0,
            page_index: 0,
            modals: Vec::new(),
            base_hotspots: Vec::new(),
            modal_hotspots: Vec::new(),
            mouse_x: -1,
            mouse_y: -1,
            running: true,
            status: "Ready".to_string(),
            status_level: "info".to_string(),
            status_time: Instant::now(),
            log_lines: Arc::new(Mutex::new(Vec::new())),
            custom_save_due: None,
            last_click: None,
            theme: Theme::new(),
        }
    }

    // -- simple properties ----------------------------------------------
    pub fn db(&self) -> &KeycodeDatabase {
        &self.runtime.db
    }

    pub fn protocol(&self) -> u8 {
        self.state.protocol
    }

    pub fn connected(&self) -> bool {
        self.client
            .as_ref()
            .map(|client| client.connected)
            .unwrap_or(false)
    }

    pub fn valid(&self) -> bool {
        self.definition.valid
    }

    pub fn descriptor(&self) -> DeviceDescriptor {
        self.client
            .as_ref()
            .map(|client| client.descriptor())
            .unwrap_or_default()
    }

    pub fn custom_names(&self) -> Vec<String> {
        if self.valid() {
            self.definition.custom_keycode_names()
        } else {
            Vec::new()
        }
    }

    pub fn macro_names(&self) -> Vec<String> {
        (0..self.state.macro_count)
            .map(|index| format!("M{index}"))
            .collect()
    }

    pub fn set_status(&mut self, text: &str, level: &str) {
        self.status = text.to_string();
        self.status_level = level.to_string();
        self.status_time = Instant::now();
    }

    // -- logging ---------------------------------------------------------
    pub fn log_snapshot(&self) -> Vec<String> {
        self.log_lines
            .lock()
            .map(|lines| lines.clone())
            .unwrap_or_default()
    }

    pub fn clear_log(&mut self) {
        if let Ok(mut lines) = self.log_lines.lock() {
            lines.clear();
        }
        self.set_status("Protocol log cleared.", "info");
    }

    // -- modals ----------------------------------------------------------
    pub fn open_modal(&mut self, modal: Box<dyn Modal>) {
        self.modals.push(modal);
    }

    pub fn show_help(&mut self) {
        self.open_modal(Box::new(HelpModal::new()));
    }

    pub fn show_log(&mut self) {
        self.open_modal(Box::new(LogModal::new()));
    }

    pub fn open_device_picker(&mut self) {
        self.open_modal(Box::new(DevicePickerModal::new()));
    }

    // -- device lifecycle ------------------------------------------------
    pub fn connect_demo(&mut self) {
        let db = self.runtime.db.clone();
        if let Err(error) = self.connect_transport(Box::new(DemoTransport::new(&db))) {
            self.set_status(&error.0, "bad");
        }
    }

    pub fn connect_transport(&mut self, transport: Box<dyn Transport>) -> Result<(), ViaError> {
        if let Some(mut old) = self.client.take() {
            old.disconnect();
        }
        let mut client = Client::new(transport, self.log_lines.clone());
        self.set_status("Connecting…", "info");
        if let Err(error) = client.connect() {
            client.disconnect();
            self.set_status(&error.0, "bad");
            return Err(error);
        }
        let descriptor = client.descriptor();
        self.state = client.state.clone();
        self.client = Some(client);
        let definition = if let Some(path) = self.forced_definition.clone() {
            self.runtime.definition_for_path(Path::new(&path))
        } else {
            self.runtime.definition_for_device(
                descriptor.vendor_id,
                descriptor.product_id,
                descriptor.demo,
            )
        };
        self.definition = definition;
        if self.definition.valid {
            if let Some(path) = self.forced_definition.clone() {
                let _ = self.remember_definition(Path::new(&path));
            }
        }
        self.rows = if self.definition.valid {
            self.definition.rows
        } else {
            0
        };
        self.cols = if self.definition.valid {
            self.definition.cols
        } else {
            0
        };
        self.encoder_count = if self.definition.valid {
            self.definition.encoder_count()
        } else {
            0
        };
        self.keymap.clear();
        self.encoder_values.clear();
        self.options.clear();
        self.macros.clear();
        self.custom_values.clear();
        self.load_state();
        let label = if self.definition.valid {
            self.definition.name.clone()
        } else {
            descriptor.name.clone()
        };
        let level = if self.definition.valid { "ok" } else { "warn" };
        self.set_status(&format!("Connected to {label}."), level);
        self.data_epoch += 1;
        self.on_page_enter();
        Ok(())
    }

    pub fn disconnect_device(&mut self) {
        if let Some(client) = self.client.as_mut() {
            client.disconnect();
        }
        self.client = None;
        self.state = DeviceState::default();
        self.definition = Definition::default();
        self.keymap.clear();
        self.encoder_values.clear();
        self.options.clear();
        self.macros.clear();
        self.layer_count = 0;
        self.rows = 0;
        self.cols = 0;
        self.encoder_count = 0;
        self.data_epoch += 1;
        self.set_status("Disconnected.", "warn");
    }

    pub fn load_state(&mut self) {
        if self.client.is_none() {
            return;
        }
        self.state = self
            .client
            .as_ref()
            .map(|client| client.state.clone())
            .unwrap_or_default();
        self.uptime = self
            .client
            .as_mut()
            .and_then(|client| client.read_uptime().ok())
            .unwrap_or(0);
        if !self.definition.valid {
            self.keymap.clear();
            self.encoder_values.clear();
            self.options.clear();
            self.macros.clear();
            self.layer_count = 0;
            return;
        }
        self.rows = self.definition.rows;
        self.cols = self.definition.cols;
        self.layer_count = self.state.layer_count.max(1);

        let length = self.rows * self.cols;
        let keymap = self
            .client
            .as_mut()
            .map(|client| client.read_keymap(self.rows, self.cols, self.layer_count));
        match keymap {
            Some(Ok(mut layers)) => {
                for layer in &mut layers {
                    if layer.len() < length {
                        layer.resize(length, 0);
                    }
                }
                self.keymap = layers;
            }
            Some(Err(error)) => {
                self.keymap = vec![vec![0u16; length]; self.layer_count];
                self.set_status(&format!("Could not read the keymap: {error}"), "warn");
            }
            None => self.keymap = vec![vec![0u16; length]; self.layer_count],
        }

        self.encoder_count = self.definition.encoder_count();
        self.encoder_values.clear();
        for layer in 0..self.layer_count {
            let mut values = Vec::new();
            for encoder in 0..self.encoder_count {
                let pair = self
                    .client
                    .as_mut()
                    .map(|client| {
                        let ccw = client.read_encoder(layer, encoder, false).unwrap_or(0);
                        let cw = client.read_encoder(layer, encoder, true).unwrap_or(0);
                        (ccw, cw)
                    })
                    .unwrap_or((0, 0));
                values.push(pair);
            }
            self.encoder_values.push(values);
        }

        if self.definition.layout_labels.is_empty() {
            self.options.clear();
        } else {
            let packed = self
                .client
                .as_mut()
                .and_then(|client| client.read_layout_options().ok());
            self.options = match packed {
                Some(packed) => unpack_layout_options(&self.definition, packed),
                None => (0..self.definition.layout_labels.len())
                    .map(|group| (group, 0))
                    .collect(),
            };
        }

        self.macros.clear();
        self.custom_values.clear();
        if self.state.macros_supported {
            let buffer = self
                .client
                .as_mut()
                .and_then(|client| client.read_macro_buffer().ok());
            match buffer {
                Some(buffer) => {
                    self.macros = macro_mod::parse_buffer(
                        &buffer,
                        self.protocol(),
                        self.state.macro_count,
                        &self.runtime.db,
                    );
                }
                None => {
                    self.macros = vec![Vec::new(); self.state.macro_count];
                }
            }
        } else {
            self.macros = vec![Vec::new(); self.state.macro_count];
        }

        self.data_epoch += 1;
    }

    pub fn reload_from_device(&mut self) {
        if self.client.is_none() {
            self.set_status("Connect a keyboard first.", "warn");
            return;
        }
        self.load_state();
        self.on_page_enter();
        self.set_status("Reloaded keyboard state.", "ok");
    }

    pub fn reload_definition(&mut self) {
        let Some(client) = self.client.as_ref() else {
            self.set_status("Connect a keyboard first.", "warn");
            return;
        };
        let descriptor = client.descriptor();
        let definition = if let Some(path) = self.forced_definition.clone() {
            self.runtime.definition_for_path(Path::new(&path))
        } else if descriptor.demo {
            self.runtime
                .definition_for_path(&self.runtime.data_dir().join("demo.json"))
        } else {
            match self
                .runtime
                .index
                .path_for(descriptor.vendor_id, descriptor.product_id)
            {
                Some(path) => self.runtime.definition_for_path(&path),
                None => Definition {
                    name: "Unknown keyboard".to_string(),
                    error: format!(
                        "No VIA definition for {:04X}:{:04X}. Import one from Settings.",
                        descriptor.vendor_id, descriptor.product_id
                    ),
                    ..Default::default()
                },
            }
        };
        self.definition = definition;
        self.rows = if self.definition.valid {
            self.definition.rows
        } else {
            0
        };
        self.cols = if self.definition.valid {
            self.definition.cols
        } else {
            0
        };
        self.encoder_count = if self.definition.valid {
            self.definition.encoder_count()
        } else {
            0
        };
        self.load_state();
        self.on_page_enter();
        if self.definition.valid {
            self.set_status(
                &format!("Loaded definition: {}.", self.definition.name),
                "ok",
            );
        } else {
            let error = self.definition.error.clone();
            self.set_status(&error, "bad");
        }
    }

    fn remember_definition(&mut self, path: &Path) -> Result<(), String> {
        let path = path.canonicalize().unwrap_or_else(|_| path.to_path_buf());
        let value = path.display().to_string();
        self.forced_definition = Some(value.clone());
        save_config(&Config {
            definition: Some(value),
        })
    }

    pub fn load_definition_prompt(&mut self) {
        let initial = if self.valid() && !self.definition.path.is_empty() {
            self.definition.path.clone()
        } else {
            String::new()
        };
        self.open_modal(Box::new(PromptModal::new(
            "Import keyboard definition",
            "Path to a VIA JSON definition:",
            &initial,
            PromptAction::ImportDefinition,
            "",
        )));
    }

    fn on_page_enter(&mut self) {
        if self.page_index >= self.pages.len() {
            return;
        }
        let mut page = self.pages.remove(self.page_index);
        page.on_enter(self);
        self.pages.insert(self.page_index, page);
    }

    pub fn switch_page(&mut self, index: usize) {
        if self.pages.is_empty() {
            return;
        }
        let index = index.min(self.pages.len() - 1);
        if index == self.page_index {
            return;
        }
        self.page_index = index;
        self.on_page_enter();
    }

    // -- save and load layouts -------------------------------------------
    fn code_for(&self, value: u16) -> String {
        let code = self.runtime.db.code_for(value, self.protocol());
        if !code.is_empty() {
            return code;
        }
        if value == 0 {
            "KC_NO".to_string()
        } else {
            format!("0x{value:04X}")
        }
    }

    pub fn save_layout_prompt(&mut self) {
        if !self.connected() || !self.valid() {
            self.set_status("Connect a keyboard with a valid definition first.", "warn");
            return;
        }
        let cleaned: String = self
            .definition
            .name
            .chars()
            .map(|ch| {
                if ch.is_ascii_alphanumeric() || matches!(ch, '.' | '_' | '-') {
                    ch
                } else {
                    '-'
                }
            })
            .collect();
        let cleaned = cleaned.trim_matches('-');
        let name = if cleaned.is_empty() {
            "keyboard"
        } else {
            cleaned
        };
        let initial = std::env::var("HOME")
            .map(PathBuf::from)
            .unwrap_or_else(|_| PathBuf::from("."))
            .join(format!("qqvia-{name}.json"));
        self.open_modal(Box::new(PromptModal::new(
            "Save layout",
            "Save the keymap, macros and encoders to:",
            &initial.display().to_string(),
            PromptAction::SaveLayout,
            "",
        )));
    }

    pub fn save_layout_file(&self, path: &Path) -> Result<(), String> {
        if !self.connected() || !self.valid() {
            return Err("No keyboard with a valid definition is connected.".to_string());
        }
        if self.keymap.len() < self.layer_count {
            return Err("The keymap has not been loaded yet.".to_string());
        }
        let mut layers = Vec::new();
        for layer in 0..self.layer_count {
            let values = self
                .keymap
                .get(layer)
                .ok_or_else(|| format!("Layer {layer} is missing."))?;
            if values.len() != self.rows * self.cols {
                return Err(format!("Layer {layer} has the wrong number of keys."));
            }
            layers.push(Value::Array(
                values
                    .iter()
                    .map(|value| Value::String(self.code_for(*value)))
                    .collect::<Vec<_>>(),
            ));
        }
        let macros = if self.state.macros_supported {
            Some(
                self.macros
                    .iter()
                    .map(|sequence| macro_mod::to_expression(sequence))
                    .collect::<Vec<_>>(),
            )
        } else {
            None
        };
        let mut encoders = Vec::new();
        if self.encoder_count > 0 && !self.encoder_values.is_empty() {
            for encoder in 0..self.encoder_count {
                let mut layers_array = Vec::new();
                for layer in 0..self.layer_count {
                    let pair = self
                        .encoder_values
                        .get(layer)
                        .and_then(|values| values.get(encoder))
                        .copied()
                        .unwrap_or((0, 0));
                    layers_array.push(Value::Array(vec![
                        Value::String(self.code_for(pair.0)),
                        Value::String(self.code_for(pair.1)),
                    ]));
                }
                encoders.push(Value::Array(layers_array));
            }
        }
        let root = SavedLayout {
            name: self.definition.name.clone(),
            vendor_product_id: ((self.definition.vendor_id as u32) << 16)
                | self.definition.product_id as u32,
            layers,
            macros,
            encoders: if encoders.is_empty() {
                None
            } else {
                Some(encoders)
            },
        };
        if let Some(parent) = path.parent() {
            std::fs::create_dir_all(parent).map_err(|error| error.to_string())?;
        }
        let text = serde_json::to_string_pretty(&root).map_err(|error| error.to_string())?;
        std::fs::write(path, format!("{text}\n")).map_err(|error| error.to_string())
    }

    pub fn load_layout_prompt(&mut self) {
        if !self.connected() || !self.valid() {
            self.set_status("Connect a keyboard with a valid definition first.", "warn");
            return;
        }
        let initial = std::env::var("HOME")
            .map(PathBuf::from)
            .unwrap_or_else(|_| PathBuf::from("."));
        self.open_modal(Box::new(PromptModal::new(
            "Load layout",
            "Path to a saved VIA layout JSON:",
            &initial.display().to_string(),
            PromptAction::LoadLayout,
            "",
        )));
    }

    fn parse_code(&self, raw: &Value) -> (u16, bool) {
        let code = match raw {
            Value::String(text) => text.trim().to_string(),
            Value::Null => String::new(),
            other => other.to_string(),
        };
        if code.is_empty() {
            return (0, true);
        }
        if let Some(hex) = code.strip_prefix("0x").or_else(|| code.strip_prefix("0X")) {
            return match u32::from_str_radix(hex, 16) {
                Ok(value) if value <= 0xFFFF => (value as u16, true),
                _ => (0, false),
            };
        }
        if let Ok(number) = code.parse::<i64>() {
            if (0..=0xFFFF).contains(&number) {
                return (number as u16, true);
            }
            return (0, false);
        }
        match self.runtime.db.parse_expression(&code, self.protocol()) {
            Some(value) => (value, true),
            None => (0, false),
        }
    }

    pub fn load_layout_file(&mut self, path: &Path) -> Result<usize, String> {
        if !self.connected() || !self.valid() {
            return Err("Connect a keyboard with a valid definition first.".to_string());
        }
        let text = std::fs::read_to_string(path).map_err(|error| error.to_string())?;
        let root: Value = serde_json::from_str(&text).map_err(|error| error.to_string())?;
        let Some(root) = root.as_object() else {
            return Err("The layout file is not a JSON object.".to_string());
        };
        let expected =
            ((self.definition.vendor_id as i64) << 16) | self.definition.product_id as i64;
        let saved = match root.get("vendorProductId") {
            Some(Value::String(text)) => {
                let text = text.trim();
                if let Some(hex) = text.strip_prefix("0x").or_else(|| text.strip_prefix("0X")) {
                    i64::from_str_radix(hex, 16).unwrap_or(-1)
                } else {
                    text.parse::<i64>().unwrap_or(-1)
                }
            }
            Some(Value::Number(number)) => number.as_i64().unwrap_or(-1),
            _ => -1,
        };
        if saved != expected {
            let name = root
                .get("name")
                .and_then(|value| value.as_str())
                .unwrap_or("unknown");
            return Err(format!(
                "This layout was created for a different keyboard ({name})."
            ));
        }
        let layers = root
            .get("layers")
            .and_then(|value| value.as_array())
            .ok_or_else(|| "The layout file has no layers.".to_string())?;
        if layers.len() != self.layer_count {
            return Err(format!(
                "The file has {} layers but this keyboard has {}.",
                layers.len(),
                self.layer_count
            ));
        }
        let mut keymap = Vec::new();
        let mut unknown = 0usize;
        for (index, layer) in layers.iter().enumerate() {
            let values = layer
                .as_array()
                .ok_or_else(|| format!("Layer {index} is not a list of keycodes."))?;
            if values.len() != self.rows * self.cols {
                return Err(format!(
                    "Layer {index} has {} keys; this keyboard needs {}.",
                    values.len(),
                    self.rows * self.cols
                ));
            }
            let mut parsed = Vec::with_capacity(values.len());
            for raw in values {
                let (value, ok) = self.parse_code(raw);
                if !ok {
                    unknown += 1;
                }
                parsed.push(value);
            }
            keymap.push(parsed);
        }
        if let Some(client) = self.client.as_mut() {
            client
                .write_keymap(&keymap, self.cols)
                .map_err(|error| error.0)?;
        }

        if self.state.macros_supported {
            if let Some(macro_values) = root.get("macros").and_then(|value| value.as_array()) {
                if macro_values.len() != self.state.macro_count {
                    return Err(format!(
                        "The file has {} macros but this keyboard has {}.",
                        macro_values.len(),
                        self.state.macro_count
                    ));
                }
                let mut parsed = Vec::new();
                for (index, text) in macro_values.iter().enumerate() {
                    let expression = text.as_str().unwrap_or("");
                    match macro_mod::parse_expression(expression, &self.runtime.db) {
                        Ok(sequence) => parsed.push(sequence),
                        Err(error) => return Err(format!("Macro {index} is invalid: {error}")),
                    }
                }
                let buffer = macro_mod::to_buffer(&parsed, self.protocol(), &self.runtime.db);
                if buffer.len() > self.state.macro_buffer_size {
                    return Err(format!(
                        "The macros need {} bytes but the keyboard has {}.",
                        buffer.len(),
                        self.state.macro_buffer_size
                    ));
                }
                if let Some(client) = self.client.as_mut() {
                    client
                        .write_macro_buffer(&buffer)
                        .map_err(|error| error.0)?;
                }
            }
        }

        if self.encoder_count > 0 {
            if let Some(encoders) = root.get("encoders").and_then(|value| value.as_array()) {
                if encoders.len() != self.encoder_count {
                    return Err(format!(
                        "The file has {} encoders but this keyboard has {}.",
                        encoders.len(),
                        self.encoder_count
                    ));
                }
                for (encoder, layers_array) in encoders.iter().enumerate() {
                    let layers_array = layers_array
                        .as_array()
                        .ok_or_else(|| format!("Encoder {encoder} is not a list of layers."))?;
                    if layers_array.len() != self.layer_count {
                        return Err(format!("Encoder {encoder} has the wrong number of layers."));
                    }
                    for (layer, pair) in layers_array.iter().enumerate() {
                        let pair = pair.as_array().ok_or_else(|| {
                            format!("Encoder {encoder} layer {layer} needs two keycodes.")
                        })?;
                        if pair.len() != 2 {
                            return Err(format!(
                                "Encoder {encoder} layer {layer} needs two keycodes."
                            ));
                        }
                        let (ccw, ok_ccw) = self.parse_code(&pair[0]);
                        let (cw, ok_cw) = self.parse_code(&pair[1]);
                        if !ok_ccw || !ok_cw {
                            unknown += 1;
                        }
                        if let Some(client) = self.client.as_mut() {
                            client
                                .write_encoder(layer, encoder, false, ccw)
                                .map_err(|error| error.0)?;
                            client
                                .write_encoder(layer, encoder, true, cw)
                                .map_err(|error| error.0)?;
                        }
                    }
                }
            }
        }

        self.load_state();
        Ok(unknown)
    }

    // -- custom values ---------------------------------------------------
    pub fn schedule_custom_save(&mut self) {
        self.custom_save_due = Some(Instant::now() + Duration::from_millis(450));
    }

    fn flush_custom_save(&mut self) {
        let Some(due) = self.custom_save_due else {
            return;
        };
        if Instant::now() < due {
            return;
        }
        self.custom_save_due = None;
        let result = self
            .client
            .as_mut()
            .map(|client| client.save_custom_values());
        if let Some(Err(error)) = result {
            self.set_status(&format!("Could not save custom values: {error}"), "bad");
        }
    }

    // -- prompts and picks -----------------------------------------------
    fn parse_keycode_expression(&self, text: &str) -> Result<u16, String> {
        let code = text.trim();
        if code.is_empty() {
            return Err("Enter a keycode.".to_string());
        }
        let value = if let Some(hex) = code.strip_prefix("0x").or_else(|| code.strip_prefix("0X")) {
            i64::from_str_radix(hex, 16).map_err(|_| format!("Invalid keycode: {code}"))?
        } else if code.parse::<i64>().is_ok() {
            code.parse::<i64>().unwrap()
        } else {
            self.runtime
                .db
                .parse_expression(code, self.protocol())
                .ok_or_else(|| format!("Unknown keycode: {code}"))? as i64
        };
        if !(0..=0xFFFF).contains(&value) {
            return Err("Keycodes must fit in 16 bits.".to_string());
        }
        Ok(value as u16)
    }

    pub fn validate_prompt(&self, action: &PromptAction, text: &str) -> Option<String> {
        match action {
            PromptAction::SaveLayout => {
                if text.trim().is_empty() {
                    Some("Enter a file name.".to_string())
                } else {
                    None
                }
            }
            PromptAction::LoadLayout | PromptAction::ImportDefinition => {
                let path = crate::runtime::expand_tilde(text.trim());
                if !path.is_file() {
                    Some(format!("File not found: {}", path.display()))
                } else {
                    None
                }
            }
            PromptAction::AdvancedPick(_) => match self.parse_keycode_expression(text) {
                Ok(_) => None,
                Err(error) => Some(error),
            },
        }
    }

    pub fn apply_prompt(&mut self, action: &PromptAction, text: &str) {
        match action {
            PromptAction::SaveLayout => {
                let mut path = crate::runtime::expand_tilde(text.trim());
                let is_json = path
                    .extension()
                    .map(|ext| ext.to_string_lossy().eq_ignore_ascii_case("json"))
                    .unwrap_or(false);
                if !is_json {
                    let mut name = path.into_os_string();
                    name.push(".json");
                    path = PathBuf::from(name);
                }
                match self.save_layout_file(&path) {
                    Ok(()) => {
                        self.set_status(&format!("Saved layout to {}.", path.display()), "ok")
                    }
                    Err(error) => self.set_status(&error, "bad"),
                }
            }
            PromptAction::LoadLayout => {
                let path = crate::runtime::expand_tilde(text.trim());
                match self.load_layout_file(&path) {
                    Ok(0) => self.set_status("Layout loaded from file.", "ok"),
                    Ok(unknown) => self.set_status(
                        &format!("Loaded layout; {unknown} unknown keycodes were cleared."),
                        "warn",
                    ),
                    Err(error) => self.set_status(&error, "bad"),
                }
            }
            PromptAction::ImportDefinition => {
                let path = crate::runtime::expand_tilde(text.trim());
                let definition = self.runtime.definition_for_path(&path);
                if !definition.valid {
                    self.set_status(&definition.error, "bad");
                    return;
                }
                self.definition = definition;
                self.rows = self.definition.rows;
                self.cols = self.definition.cols;
                self.encoder_count = self.definition.encoder_count();
                self.load_state();
                let name = self.definition.name.clone();
                let remembered = self.remember_definition(&path);
                self.on_page_enter();
                match remembered {
                    Ok(()) => self.set_status(&format!("Loaded definition: {name}."), "ok"),
                    Err(error) => self.set_status(
                        &format!("Loaded definition: {name}. Could not remember the path: {error}"),
                        "warn",
                    ),
                }
            }
            PromptAction::AdvancedPick(target) => match self.parse_keycode_expression(text) {
                Ok(value) => self.apply_pick(target, value),
                Err(error) => self.set_status(&error, "bad"),
            },
        }
    }

    pub fn apply_pick(&mut self, target: &PickTarget, value: u16) {
        match target {
            PickTarget::Keymap { layer, selection } => {
                let layer = *layer;
                if selection.kind == "encoder" {
                    let encoder = selection.encoder.max(0) as usize;
                    let clockwise = selection.direction == 1;
                    let result = self
                        .client
                        .as_mut()
                        .map(|client| client.write_encoder(layer, encoder, clockwise, value));
                    match result {
                        Some(Ok(())) => {
                            if let Some(values) = self.encoder_values.get_mut(layer) {
                                if let Some(pair) = values.get_mut(encoder) {
                                    if clockwise {
                                        pair.1 = value;
                                    } else {
                                        pair.0 = value;
                                    }
                                }
                            }
                            let target = format!(
                                "encoder {encoder} {}",
                                if clockwise { "CW" } else { "CCW" }
                            );
                            let label = compact_label(&self.runtime.db.label(
                                value,
                                self.protocol(),
                                Some(&self.custom_names()),
                                Some(&self.macro_names()),
                            ));
                            self.set_status(&format!("{target} → {label}"), "ok");
                        }
                        Some(Err(error)) => self.set_status(&error.0, "bad"),
                        None => self.set_status("Connect a keyboard first.", "warn"),
                    }
                } else {
                    let row = selection.row;
                    let col = selection.col;
                    let index = row * self.cols as i32 + col;
                    let result = self.client.as_mut().map(|client| {
                        client.write_keycode(layer, row as usize, col as usize, value)
                    });
                    match result {
                        Some(Ok(())) => {
                            if let Some(values) = self.keymap.get_mut(layer) {
                                if index >= 0 && (index as usize) < values.len() {
                                    values[index as usize] = value;
                                }
                            }
                            let label = compact_label(&self.runtime.db.label(
                                value,
                                self.protocol(),
                                Some(&self.custom_names()),
                                Some(&self.macro_names()),
                            ));
                            self.set_status(&format!("R{row} C{col} → {label}"), "ok");
                        }
                        Some(Err(error)) => self.set_status(&error.0, "bad"),
                        None => self.set_status("Connect a keyboard first.", "warn"),
                    }
                }
            }
            PickTarget::MacroInsert { .. } => {
                if let Some(index) = self.pages.iter().position(|page| page.name() == "Macros") {
                    let mut page = self.pages.remove(index);
                    if let Some(macros) = page.as_any_mut().downcast_mut::<MacrosPage>() {
                        macros.apply_macro_insert(self, value);
                    }
                    self.pages.insert(index, page);
                }
            }
            PickTarget::Lighting { control } => {
                if control.channel < 0 || control.value_id < 0 {
                    return;
                }
                let width = control.expected();
                let payload = crate::helpers::byte_string(value as u32, width);
                let result = self.client.as_mut().map(|client| {
                    client.set_custom_value(control.channel as u8, control.value_id as u8, &payload)
                });
                match result {
                    Some(Ok(())) => {
                        self.custom_values
                            .insert((control.channel as u8, control.value_id as u8), payload);
                        if !control.ident.is_empty() {
                            self.schedule_custom_save();
                        }
                        self.set_status("Lighting keycode assigned.", "ok");
                    }
                    Some(Err(error)) => self.set_status(&error.0, "bad"),
                    None => self.set_status("Connect a keyboard first.", "warn"),
                }
            }
        }
    }

    pub fn confirm_action(&mut self, action: ConfirmAction) {
        match action {
            ConfirmAction::ResetKeymap => {
                let result = self.client.as_mut().map(|client| client.reset_keymap());
                match result {
                    Some(Ok(())) => {
                        self.reload_from_device();
                        self.set_status("Keymap reset to firmware defaults.", "ok");
                    }
                    Some(Err(error)) => self.set_status(&error.0, "bad"),
                    None => self.set_status("Connect a keyboard first.", "warn"),
                }
            }
            ConfirmAction::ResetEeprom => {
                let result = self.client.as_mut().map(|client| client.eeprom_reset());
                match result {
                    Some(Ok(())) => {
                        self.reload_from_device();
                        self.set_status("EEPROM reset. State reloaded from the keyboard.", "ok");
                    }
                    Some(Err(error)) => self.set_status(&error.0, "bad"),
                    None => self.set_status("Connect a keyboard first.", "warn"),
                }
            }
            ConfirmAction::Bootloader => {
                let result = self
                    .client
                    .as_mut()
                    .map(|client| client.jump_to_bootloader());
                match result {
                    Some(Ok(())) => {
                        self.disconnect_device();
                        self.set_status("Keyboard asked to enter the bootloader.", "ok");
                    }
                    Some(Err(error)) => self.set_status(&error.0, "bad"),
                    None => self.set_status("Connect a keyboard first.", "warn"),
                }
            }
        }
    }

    // -- initial connection ----------------------------------------------
    pub fn initial_connect(&mut self) {
        if self.start_demo {
            self.connect_demo();
            return;
        }
        let devices = enumerate_devices();
        if let Some(path) = self.start_device.clone() {
            if let Some(info) = devices.into_iter().find(|info| info.path == path) {
                if let Err(error) = self.connect_transport(Box::new(HidTransport::new(info))) {
                    self.set_status(&error.0, "bad");
                }
            } else {
                self.set_status(&format!("Device not found: {path}"), "bad");
                self.open_device_picker();
            }
            return;
        }
        let raw: Vec<_> = devices.into_iter().filter(|info| info.raw_hid).collect();
        if raw.len() == 1 {
            let info = raw.into_iter().next().unwrap();
            match self.connect_transport(Box::new(HidTransport::new(info))) {
                Ok(()) => return,
                Err(error) => self.set_status(&error.0, "warn"),
            }
        }
        self.open_device_picker();
    }

    // -- key handling ----------------------------------------------------
    fn page_key(&mut self, key: &Key) -> bool {
        if self.pages.is_empty() {
            return false;
        }
        let index = self.page_index.min(self.pages.len() - 1);
        let mut page = self.pages.remove(index);
        let handled = page.handle_key(key, self);
        self.pages.insert(index, page);
        handled
    }

    fn page_captures_keyboard(&self) -> bool {
        if self.pages.is_empty() {
            return false;
        }
        let index = self.page_index.min(self.pages.len() - 1);
        self.pages[index].captures_keyboard(self)
    }

    fn dispatch_modal_key(&mut self, key: &Key) -> bool {
        let Some(mut modal) = self.modals.pop() else {
            return false;
        };
        let lower = self.modals.len();
        let handled = modal.handle_key(key, self);
        if !modal.closed() {
            self.modals.insert(lower, modal);
        }
        handled
    }

    pub fn handle_key(&mut self, key: Key) {
        if self.modals.is_empty() && self.page_captures_keyboard() {
            // A running matrix test owns the keyboard, so shortcuts such as
            // digits, Tab, F-keys or Ctrl+Q cannot steal the tested key.
            self.page_key(&key);
            return;
        }
        if key == Key::Ctrl('q') {
            self.running = false;
            return;
        }
        if !self.modals.is_empty() && self.dispatch_modal_key(&key) {
            return;
        }
        match &key {
            Key::Function(1) | Key::Char('?') => {
                self.show_help();
                return;
            }
            Key::Function(2) => {
                self.show_log();
                return;
            }
            Key::Ctrl('d') => {
                self.open_device_picker();
                return;
            }
            Key::Ctrl('r') => {
                self.reload_from_device();
                return;
            }
            Key::Tab => {
                let next = (self.page_index + 1) % self.pages.len().max(1);
                self.switch_page(next);
                return;
            }
            Key::BackTab => {
                let count = self.pages.len().max(1);
                let previous = (self.page_index + count - 1) % count;
                self.switch_page(previous);
                return;
            }
            Key::Char(ch) if ch.is_ascii_digit() && *ch != '0' => {
                let index = (*ch as u8 - b'1') as usize;
                if index < self.pages.len() {
                    self.switch_page(index);
                    return;
                }
            }
            _ => {}
        }
        let handled = self.page_key(&key);
        if handled {
            return;
        }
        if matches!(&key, Key::Char('q') | Key::Char('Q')) {
            // Never quit on a bare letter while typing; pages consume text.
        }
    }

    // -- mouse handling --------------------------------------------------
    fn hotspot_at(hotspots: &[Hotspot], x: i32, y: i32) -> Option<String> {
        hotspots
            .iter()
            .rev()
            .find(|hotspot| hotspot.contains(x, y))
            .map(|hotspot| hotspot.id.clone())
    }

    fn dispatch_modal_hotspot(&mut self, id: &str, double: bool) -> bool {
        let Some(mut modal) = self.modals.pop() else {
            return false;
        };
        let lower = self.modals.len();
        let handled = modal.handle_hotspot(id, double, self);
        if !modal.closed() {
            self.modals.insert(lower, modal);
        }
        handled
    }

    fn dispatch_modal_wheel(&mut self, direction: i32) -> bool {
        let Some(mut modal) = self.modals.pop() else {
            return false;
        };
        let lower = self.modals.len();
        let handled = modal.handle_wheel(direction, self.mouse_x, self.mouse_y, self);
        if !modal.closed() {
            self.modals.insert(lower, modal);
        }
        handled
    }

    fn base_hotspot(&mut self, id: &str, double: bool) -> bool {
        if let Some(rest) = id.strip_prefix("tab.") {
            if let Ok(index) = rest.parse::<usize>() {
                self.switch_page(index);
                return true;
            }
        }
        if id == "header.device" {
            self.open_device_picker();
            return true;
        }
        if self.pages.is_empty() {
            return false;
        }
        let index = self.page_index.min(self.pages.len() - 1);
        let mut page = self.pages.remove(index);
        let handled = page.handle_hotspot(id, double, self);
        self.pages.insert(index, page);
        handled
    }

    pub fn handle_mouse(&mut self, mouse: MouseEvent) {
        self.mouse_x = mouse.column as i32;
        self.mouse_y = mouse.row as i32;
        match mouse.kind {
            MouseEventKind::ScrollUp => {
                self.dispatch_wheel(-1);
            }
            MouseEventKind::ScrollDown => {
                self.dispatch_wheel(1);
            }
            MouseEventKind::Down(MouseButton::Left) => {
                self.dispatch_click(mouse.column as i32, mouse.row as i32);
            }
            _ => {}
        }
    }

    fn dispatch_click(&mut self, x: i32, y: i32) {
        let id = if self.modals.is_empty() {
            Self::hotspot_at(&self.base_hotspots, x, y)
        } else {
            Self::hotspot_at(&self.modal_hotspots, x, y)
        };
        let Some(id) = id else {
            return;
        };
        let now = Instant::now();
        let double = self
            .last_click
            .as_ref()
            .map(|(last_id, last_time)| {
                last_id == &id && now.duration_since(*last_time) < Duration::from_millis(450)
            })
            .unwrap_or(false);
        let handled = if self.modals.is_empty() {
            self.base_hotspot(&id, double)
        } else {
            self.dispatch_modal_hotspot(&id, double)
        };
        if handled {
            if double {
                self.last_click = None;
            } else {
                self.last_click = Some((id, now));
            }
        }
    }

    fn dispatch_wheel(&mut self, direction: i32) {
        if !self.modals.is_empty() {
            self.dispatch_modal_wheel(direction);
            return;
        }
        if self.pages.is_empty() {
            return;
        }
        let index = self.page_index.min(self.pages.len() - 1);
        let mut page = self.pages.remove(index);
        page.on_wheel(direction, self.mouse_x, self.mouse_y, self);
        self.pages.insert(index, page);
    }

    // -- periodic work ---------------------------------------------------
    pub fn tick(&mut self) {
        self.flush_custom_save();
        if !self.modals.is_empty() {
            return;
        }
        if let Some(index) = self.pages.iter().position(|page| page.name() == "Tester") {
            let mut page = self.pages.remove(index);
            page.poll(self);
            self.pages.insert(index, page);
        }
    }

    // -- rendering -------------------------------------------------------
    fn draw_header(&mut self, frame: &mut UiFrame) {
        let width = frame.width();
        let height = 1;
        frame.fill(0, 0, height, width, ' ', "header");
        frame.put(0, 1, "QQVia", "title");
        frame.put(0, 7, "TUI", "dim");
        let descriptor = self.descriptor();
        let name = if self.valid() {
            self.definition.name.clone()
        } else if self.client.is_some() {
            descriptor.name.clone()
        } else {
            "No keyboard".to_string()
        };
        let mut detail = String::new();
        if self.client.is_some() {
            detail = format!("Protocol {} · {} layers", self.protocol(), self.layer_count);
            if descriptor.demo {
                detail = format!("Demo · {detail}");
            } else if descriptor.vendor_id != 0 || descriptor.product_id != 0 {
                detail.push_str(&format!(" · {}", descriptor.id_string()));
            }
        }
        if !name.is_empty() {
            frame.put(0, 11, &truncate(&name, (width - 40).max(4)), "text");
        }
        if !detail.is_empty() {
            let x = 12.max(width - 34 - text_width(&detail) as i32);
            frame.put(0, x, &truncate(&detail, 33), "dim");
        }
        let pill = if !self.connected() {
            " Disconnected "
        } else if descriptor.demo {
            " Demo "
        } else {
            " Connected "
        };
        let style = if !self.connected() {
            "bad"
        } else if descriptor.demo {
            "warn"
        } else {
            "good"
        };
        let pill_w = text_width(pill) as i32;
        let pill_x = width - pill_w - 1;
        frame.put(0, pill_x, pill, style);
        frame.add_hotspot(pill_x, 0, pill_w, 1, "header.device");
    }

    fn draw_tabs(&mut self, frame: &mut UiFrame) {
        let y = 1;
        frame.put(y, 1, " ", "text");
        let mut x = 2;
        let width = frame.width();
        for index in 0..self.pages.len() {
            let label = format!(" {} {} ", index + 1, self.pages[index].name());
            let label_width = text_width(&label) as i32;
            let active = index == self.page_index;
            frame.put(
                y,
                x,
                &label,
                if active { "tab_active" } else { "tab_inactive" },
            );
            if active {
                frame.put(
                    y + 1,
                    x + 1,
                    &"▔".repeat((label_width - 2).max(1) as usize),
                    "accent",
                );
            }
            frame.add_hotspot(x, y, label_width, 1, format!("tab.{index}"));
            x += label_width;
            if x >= width - 2 {
                break;
            }
        }
        frame.hline(2, 0, width, '─', "border");
    }

    fn draw_footer(&mut self, frame: &mut UiFrame) {
        let width = frame.width();
        let height = frame.height();
        let y = height - 2;
        frame.hline(y, 0, width, '─', "border");
        let style = match self.status_level.as_str() {
            "ok" => "good",
            "warn" => "warn",
            "bad" => "bad",
            _ => "dim",
        };
        let hints = if self.pages.is_empty() {
            String::new()
        } else {
            self.pages[self.page_index].hints()
        };
        let status_text = format!(" {}", self.status);
        let status_natural = text_width(&status_text) as i32;
        let hint_natural = text_width(&hints) as i32;
        // Give the status up to a third of the row, then let the hint use
        // whatever is left. This keeps long hints readable without hiding
        // short status messages on narrower terminals.
        let status_cap = (width / 3).max(12);
        let hint_w = hint_natural.min((width - status_natural.min(status_cap) - 4).max(8));
        let status_w = (width - hint_w - 3).max(8);
        frame.put(
            height - 1,
            1,
            &pad_text(&status_text, status_w - 1, "left"),
            style,
        );
        frame.put(
            height - 1,
            width - hint_w - 1,
            &truncate(&hints, hint_w),
            "dim",
        );
    }

    pub fn draw(&mut self, terminal_frame: &mut ratatui::Frame) {
        let theme = self.theme.clone();
        let mut frame = UiFrame::new(
            terminal_frame.buffer_mut(),
            &theme,
            self.mouse_x,
            self.mouse_y,
        );
        let width = frame.width();
        let height = frame.height();
        frame.fill(0, 0, height, width, ' ', "text");
        frame.hotspots.clear();
        if height < 14 || width < 54 {
            frame.put(0, 0, "QQVia TUI needs at least 54×14 cells.", "warn");
            frame.put(
                1,
                0,
                &format!("Current size: {width}×{height}. Resize the terminal."),
                "dim",
            );
            self.base_hotspots = std::mem::take(&mut frame.hotspots);
            self.modal_hotspots.clear();
            return;
        }

        self.draw_header(&mut frame);
        self.draw_tabs(&mut frame);
        let body = (0, 3, width, height - 5);

        if self.modals.is_empty() {
            if !self.pages.is_empty() {
                let index = self.page_index.min(self.pages.len() - 1);
                let mut page = self.pages.remove(index);
                page.render(&mut frame, body, self);
                if index == 0 {
                    if let Some(keymap) = page.as_any_mut().downcast_mut::<KeymapPage>() {
                        self.keymap_page_layer = keymap.layer;
                    }
                }
                self.pages.insert(index, page);
            }
            self.draw_footer(&mut frame);
            self.base_hotspots = std::mem::take(&mut frame.hotspots);
            self.modal_hotspots.clear();
        } else {
            frame.fill(3, 0, height - 5, width, ' ', "text");
            self.draw_footer(&mut frame);
            self.base_hotspots = std::mem::take(&mut frame.hotspots);
            if let Some(mut modal) = self.modals.pop() {
                let lower = self.modals.len();
                modal.render(&mut frame, self);
                self.modal_hotspots = std::mem::take(&mut frame.hotspots);
                if !modal.closed() {
                    self.modals.insert(lower, modal);
                }
            } else {
                self.modal_hotspots.clear();
            }
        }
    }

    // -- main loop -------------------------------------------------------
    pub fn run(&mut self) -> Result<(), String> {
        enable_raw_mode().map_err(|error| error.to_string())?;
        let mut out = stdout();
        execute!(out, EnterAlternateScreen, EnableMouseCapture, Hide)
            .map_err(|error| error.to_string())?;
        let backend = CrosstermBackend::new(out);
        let mut terminal = Terminal::new(backend).map_err(|error| error.to_string())?;
        terminal.clear().map_err(|error| error.to_string())?;

        self.initial_connect();
        let result = self.event_loop(&mut terminal);

        let _ = disable_raw_mode();
        let _ = execute!(
            terminal.backend_mut(),
            DisableMouseCapture,
            LeaveAlternateScreen,
            Show
        );
        let _ = terminal.show_cursor();
        result
    }

    fn event_loop(
        &mut self,
        terminal: &mut Terminal<CrosstermBackend<std::io::Stdout>>,
    ) -> Result<(), String> {
        while self.running {
            self.tick();
            terminal
                .draw(|frame| self.draw(frame))
                .map_err(|error| error.to_string())?;

            let ready =
                event::poll(Duration::from_millis(100)).map_err(|error| error.to_string())?;
            if !ready {
                continue;
            }
            let event = event::read().map_err(|error| error.to_string())?;
            match event {
                Event::Key(key) if key.kind != crossterm::event::KeyEventKind::Release => {
                    if let Some(key) = map_key(key) {
                        self.handle_key(key);
                    }
                }
                Event::Mouse(mouse) => self.handle_mouse(mouse),
                Event::Resize(_, _) => {}
                _ => {}
            }
        }
        Ok(())
    }
}

fn map_key(event: KeyEvent) -> Option<Key> {
    let ctrl = event.modifiers.contains(KeyModifiers::CONTROL);
    match event.code {
        KeyCode::Char(ch) => {
            if ctrl {
                let lower = ch.to_ascii_lowercase();
                if lower.is_ascii_alphabetic() {
                    Some(Key::Ctrl(lower))
                } else {
                    Some(Key::Char(ch))
                }
            } else if ch.is_control() {
                Some(Key::Other)
            } else {
                Some(Key::Char(ch))
            }
        }
        KeyCode::Enter => Some(Key::Enter),
        KeyCode::Esc => Some(Key::Esc),
        KeyCode::Tab => Some(Key::Tab),
        KeyCode::BackTab => Some(Key::BackTab),
        KeyCode::Backspace => Some(Key::Backspace),
        KeyCode::Delete => Some(Key::Delete),
        KeyCode::Insert => Some(Key::Insert),
        KeyCode::Up => Some(Key::Up),
        KeyCode::Down => Some(Key::Down),
        KeyCode::Left => Some(Key::Left),
        KeyCode::Right => Some(Key::Right),
        KeyCode::Home => Some(Key::Home),
        KeyCode::End => Some(Key::End),
        KeyCode::PageUp => Some(Key::PageUp),
        KeyCode::PageDown => Some(Key::PageDown),
        KeyCode::F(number) => Some(Key::Function(number as u8)),
        _ => Some(Key::Other),
    }
}
