// QQVia TUI - entry point and self-test
// Copyright (C) 2026 QQVia contributors
// SPDX-License-Identifier: MIT

// Some helpers and model fields mirror the reference implementation and are
// kept available even when a particular screen does not read them yet.
#![allow(dead_code)]

mod app;
mod definitions;
mod helpers;
mod keycodes;
mod macros;
mod modals;
mod model;
mod pages;
mod runtime;
mod textfield;
mod ui;
mod via;

use std::collections::HashMap;
use std::path::PathBuf;
use std::sync::{Arc, Mutex};

use app::App;
use runtime::init_runtime;
use via::{Client, DemoTransport};

struct Args {
    demo: bool,
    device: Option<String>,
    definition: Option<String>,
    root: Option<String>,
    self_test: bool,
    version: bool,
    help: bool,
}

fn parse_args() -> Result<Args, String> {
    let mut args = Args {
        demo: false,
        device: None,
        definition: None,
        root: None,
        self_test: false,
        version: false,
        help: false,
    };
    let mut items = std::env::args().skip(1);
    while let Some(item) = items.next() {
        match item.as_str() {
            "--demo" => args.demo = true,
            "--self-test" => args.self_test = true,
            "--version" | "-V" => args.version = true,
            "--help" | "-h" => args.help = true,
            "--device" => {
                args.device = Some(
                    items
                        .next()
                        .ok_or_else(|| "--device needs a path".to_string())?,
                );
            }
            "--definition" => {
                args.definition = Some(
                    items
                        .next()
                        .ok_or_else(|| "--definition needs a file".to_string())?,
                );
            }
            "--root" => {
                args.root = Some(
                    items
                        .next()
                        .ok_or_else(|| "--root needs a directory".to_string())?,
                );
            }
            other => return Err(format!("Unknown option: {other}")),
        }
    }
    Ok(args)
}

fn usage() -> &'static str {
    "QQVia TUI - a lightweight, mouse-friendly VIA keyboard configurator

Usage: qqvia-tui [OPTIONS]

Options:
      --demo               connect the built-in demo keyboard
      --device PATH        connect a specific /dev/hidrawN device
      --definition FILE    use and remember a specific VIA definition JSON
      --root DIR           QQVia data root (contains data/ and definitions/)
      --self-test          run non-interactive checks and exit
  -V, --version            print the version and exit
  -h, --help               print this help and exit"
}

fn main() {
    let code = match run() {
        Ok(code) => code,
        Err(error) => {
            eprintln!("qqvia-tui: {error}");
            1
        }
    };
    std::process::exit(code);
}

fn run() -> Result<i32, String> {
    let args = parse_args()?;
    if args.help {
        println!("{}", usage());
        return Ok(0);
    }
    if args.version {
        println!("QQVia TUI {}", env!("CARGO_PKG_VERSION"));
        return Ok(0);
    }
    let root = args.root.map(|path| runtime::expand_tilde(&path));
    if args.self_test {
        return Ok(run_self_test(root));
    }
    let runtime = init_runtime(root)?;
    let mut app = App::new(runtime, args.demo, args.device, args.definition);
    app.run()?;
    Ok(0)
}

// ---------------------------------------------------------------------------
// Self-test
// ---------------------------------------------------------------------------

fn run_self_test(root: Option<PathBuf>) -> i32 {
    let mut checks = 0usize;
    let mut failures = 0usize;
    let mut check = |name: &str, function: &dyn Fn() -> Result<(), String>| {
        checks += 1;
        match function() {
            Ok(()) => println!("  ✓ {name}"),
            Err(error) => {
                failures += 1;
                println!("  ✗ {name}: {error}");
            }
        }
    };

    println!("QQVia TUI self-test");
    let runtime = match init_runtime(root) {
        Ok(runtime) => runtime,
        Err(error) => {
            println!("  ✗ runtime: {error}");
            return 1;
        }
    };
    let db = runtime.db.clone();
    println!("  root: {}", runtime.root.display());
    println!("  definitions indexed: {}", runtime.index.entries.len());

    check("keycode database and expressions", &|| {
        let mut result = Ok(());
        if db.groups.len() < 5 {
            result = Err("no keycode groups".to_string());
        }
        if db.map_for_protocol(13).is_empty() {
            result = Err("empty v13 map".to_string());
        }
        if db.value_for("KC_A", 13) == 0 {
            result = Err("KC_A maps to zero".to_string());
        }
        for expression in [
            "KC_A",
            "MO(1)",
            "LT(2, KC_B)",
            "MT(MOD_LCTL, KC_A)",
            "LCTL(KC_C)",
            "LM(2, MOD_LSFT)",
            "OSM(MOD_LSFT)",
            "CUSTOM(0)",
            "MACRO(1)",
        ] {
            if db.parse_expression(expression, 13).is_none() {
                result = Err(format!("cannot parse {expression}"));
            }
        }
        for value in [db.value_for("KC_A", 13), db.value_for("KC_ESC", 13)] {
            let advanced = db.advanced_expression(value, 13);
            if !advanced.is_empty() && db.parse_expression(&advanced, 13) != Some(value) {
                result = Err(format!("roundtrip failed: {advanced}"));
            }
        }
        result
    });

    check("KLE layout parsing and encoders", &|| {
        let definition = &runtime.demo_definition;
        if !definition.valid {
            return Err(format!("definition invalid: {}", definition.error));
        }
        if definition.rows != 5 || definition.cols != 15 {
            return Err(format!("matrix is {}×{}", definition.rows, definition.cols));
        }
        if definition.layout.keys.len() < 60 {
            return Err(format!("only {} layout keys", definition.layout.keys.len()));
        }
        if definition.layout_labels.len() != 1 {
            return Err(format!(
                "{} layout option groups",
                definition.layout_labels.len()
            ));
        }
        if definition.encoder_count() != 1 {
            return Err(format!("{} encoders", definition.encoder_count()));
        }
        let off = HashMap::from([(0usize, 0usize)]);
        let on = HashMap::from([(0usize, 1usize)]);
        if definition.layout.visible_keys(&off).len() < 60 {
            return Err("not enough visible keys".to_string());
        }
        if definition.layout.visible_keys(&on).len() <= definition.layout.visible_keys(&off).len() {
            return Err("layout option does not add keys".to_string());
        }
        Ok(())
    });

    check("tester ignores unused matrix positions", &|| {
        let definition = &runtime.demo_definition;
        let selected = HashMap::new();
        let used = definition.layout.visible_matrix_positions(&selected);
        let visible = definition.layout.visible_keys(&selected);
        let mut unused_found = false;
        for row in 0..definition.rows {
            for col in 0..definition.cols {
                let mapped = visible.iter().any(|key| {
                    key.is_matrix_key() && key.row == row as i32 && key.col == col as i32
                });
                if mapped {
                    if !used.contains(&(row as i32, col as i32)) {
                        return Err(format!("visible key {row},{col} missing"));
                    }
                } else {
                    unused_found = true;
                    if used.contains(&(row as i32, col as i32)) {
                        return Err(format!("unused position {row},{col} marked as used"));
                    }
                }
            }
        }
        if !unused_found {
            return Err("demo has no unused matrix position to test".to_string());
        }
        Ok(())
    });

    check("keycode picker resolves layers and ranks search", &|| {
        let value = db
            .parse_expression("MO(1)", 13)
            .ok_or_else(|| "MO(1) did not parse".to_string())?;
        let target = model::PickTarget::Keymap {
            layer: 0,
            selection: model::Selection::key(0, 0),
        };
        let picker = modals::KeycodePickerModal::new(&db, target, value, 13, "Choose keycode");
        let group = db
            .groups
            .get(picker.group_index)
            .ok_or_else(|| "picker selected no group".to_string())?;
        if group.label != "Layers" {
            return Err(format!("MO(1) opened group {}", group.label));
        }
        let selected = group
            .items
            .get(picker.selected)
            .ok_or_else(|| "picker selected no item".to_string())?;
        if selected.code != "MO(1)" {
            return Err(format!("MO(1) opened item {}", selected.code));
        }
        for (query, expected) in [("n", "KC_N"), ("a", "KC_A")] {
            let codes = modals::picker_search_codes(&db, query);
            if codes.first().map(String::as_str) != Some(expected) {
                return Err(format!(
                    "search {query:?} starts with {:?}, expected {expected}",
                    codes.first()
                ));
            }
        }
        let mut unresolved = Vec::new();
        for group in &db.groups {
            for item in &group.items {
                if db.parse_expression(&item.code, 13).is_none() {
                    unresolved.push(item.code.clone());
                }
            }
        }
        if !unresolved.is_empty() {
            return Err(format!(
                "picker items with no value: {}",
                unresolved.join(", ")
            ));
        }
        Ok(())
    });

    check("layout option packing", &|| {
        let definition = &runtime.demo_definition;
        let packed = helpers::pack_layout_options(&definition, &HashMap::from([(0, 1)]));
        if packed != 1 {
            return Err(format!("packed value is {packed}"));
        }
        let unpacked = helpers::unpack_layout_options(definition, packed);
        if unpacked != HashMap::from([(0, 1)]) {
            return Err(format!("unpacked value is {unpacked:?}"));
        }
        let packed = helpers::pack_layout_options(definition, &HashMap::from([(0, 0)]));
        if helpers::unpack_layout_options(definition, packed) != HashMap::from([(0, 0)]) {
            return Err("zero option did not roundtrip".to_string());
        }
        Ok(())
    });

    check("showIf evaluator", &|| {
        let visible = helpers::evaluate_show_if(
            "{id_demo_effect} >= 2",
            &HashMap::from([("id_demo_effect".to_string(), 3)]),
        );
        if !(visible.0 && visible.1) {
            return Err(format!("expected true, got {visible:?}"));
        }
        let hidden = helpers::evaluate_show_if(
            "{id_demo_effect} >= 2",
            &HashMap::from([("id_demo_effect".to_string(), 1)]),
        );
        if hidden.0 || !hidden.1 {
            return Err(format!("expected false, got {hidden:?}"));
        }
        let compound = helpers::evaluate_show_if(
            "({a} == 1 && {b} != 2) || 0",
            &HashMap::from([("a".to_string(), 1), ("b".to_string(), 3)]),
        );
        if !(compound.0 && compound.1) {
            return Err(format!("expected compound true, got {compound:?}"));
        }
        Ok(())
    });

    check("macro language and buffer", &|| {
        let expression = "Hello {KC_A} {+KC_LCTL}{-KC_LCTL} {50}";
        let sequence = match macros::parse_expression(expression, &db) {
            Ok(sequence) if !sequence.is_empty() => sequence,
            Ok(_) => return Err("empty macro".to_string()),
            Err(error) => return Err(error),
        };
        if macros::to_expression(&sequence) != expression {
            return Err(format!(
                "roundtrip produced {}",
                macros::to_expression(&sequence)
            ));
        }
        if macros::validate_expression("unclosed {", &db).is_none() {
            return Err("unclosed brace accepted".to_string());
        }
        let buffer = macros::to_buffer(&[sequence], 13, &db);
        let parsed = macros::parse_buffer(&buffer, 13, 1, &db);
        if parsed.len() != 1
            || !parsed[0]
                .iter()
                .any(|action| matches!(action, macros::MacroAction::Text(_)))
        {
            return Err("macro buffer did not roundtrip text".to_string());
        }
        Ok(())
    });

    check("demo keyboard over VIA protocol", &|| {
        let mut client = Client::new(
            Box::new(DemoTransport::new(&db)),
            Arc::new(Mutex::new(Vec::new())),
        );
        if let Err(error) = client.connect() {
            return Err(format!("connect failed: {error}"));
        }
        let result = (|| -> Result<(), String> {
            if client.state.protocol != 13 {
                return Err(format!("protocol is {}", client.state.protocol));
            }
            if client.state.layer_count != 4 {
                return Err(format!("{} layers", client.state.layer_count));
            }
            if !client.state.macros_supported {
                return Err("macros not supported".to_string());
            }
            if client.state.macro_count != 8 {
                return Err(format!("{} macros", client.state.macro_count));
            }
            let keymap = client.read_keymap(5, 15, 4).map_err(|error| error.0)?;
            if keymap.len() != 4 || keymap[0].len() != 75 {
                return Err("unexpected keymap shape".to_string());
            }
            if keymap[0][0] != db.value_for("KC_ESC", 13) {
                return Err("KC_ESC is not at 0,0".to_string());
            }
            let original = keymap[0][1];
            client
                .write_keycode(0, 0, 1, db.value_for("KC_A", 13))
                .map_err(|error| error.0)?;
            if client.read_keycode(0, 0, 1).map_err(|error| error.0)? != db.value_for("KC_A", 13) {
                return Err("keycode write did not stick".to_string());
            }
            client
                .write_keycode(0, 0, 1, original)
                .map_err(|error| error.0)?;
            let encoder = client.read_encoder(0, 0, false).map_err(|error| error.0)?;
            if encoder != db.value_for("KC_VOLD", 13) {
                return Err("encoder read failed".to_string());
            }
            client.write_layout_options(1).map_err(|error| error.0)?;
            if client.read_layout_options().map_err(|error| error.0)? != 1 {
                return Err("layout option write failed".to_string());
            }
            client.write_layout_options(0).map_err(|error| error.0)?;
            if client
                .get_custom_value(0, 1, 1, 0.9)
                .map_err(|error| error.0)?
                != vec![200]
            {
                return Err("custom value read failed".to_string());
            }
            client
                .set_custom_value(0, 1, &[42])
                .map_err(|error| error.0)?;
            if client
                .get_custom_value(0, 1, 1, 0.9)
                .map_err(|error| error.0)?
                != vec![42]
            {
                return Err("custom value write failed".to_string());
            }
            client.save_custom_values().map_err(|error| error.0)?;
            let matrix = client.read_matrix_state(0, 0.9).map_err(|error| error.0)?;
            if matrix.is_empty() {
                return Err("empty matrix state".to_string());
            }
            let buffer = client.read_macro_buffer().map_err(|error| error.0)?;
            let parsed = macros::parse_buffer(&buffer, 13, 8, &db);
            if parsed.len() != 8 {
                return Err(format!("{} macros parsed", parsed.len()));
            }
            if !parsed[0]
                .iter()
                .any(|action| matches!(action, macros::MacroAction::Text(_)))
            {
                return Err("macro text missing".to_string());
            }
            client
                .write_macro_buffer(&buffer)
                .map_err(|error| error.0)?;
            Ok(())
        })();
        client.disconnect();
        result
    });

    println!("\n{}/{checks} checks passed.", checks - failures);
    if failures == 0 {
        0
    } else {
        1
    }
}
