// QQVia - native VIA-compatible keyboard configurator
// Copyright (C) 2026 QQVia contributors
// SPDX-License-Identifier: MIT

#include "demo.h"

#include "keycodes.h"
#include "macros.h"
#include "via.h"

#include <QHash>
#include <QStringList>

namespace {

struct DemoState {
    QVector<quint16> keymap;
    QVector<quint16> encoders;
    QByteArray macros;
    quint32 layoutOptions = 0;
    QHash<quint16, QByteArray> custom;
    quint32 uptime = 1234;
};

quint16 kc(const char *code)
{
    const KeycodeDatabase &db = KeycodeDatabase::instance();
    quint16 value = 0;
    if (!db.parseExpression(QLatin1String(code), 13, &value)) {
        return 0;
    }
    return value;
}

void setKey(QVector<quint16> &keymap, int layer, int row, int col, const char *code)
{
    const int index = layer * DemoTransport::Rows * DemoTransport::Cols + row * DemoTransport::Cols + col;
    if (index >= 0 && index < keymap.size()) {
        keymap[index] = kc(code);
    }
}

DemoState buildDefaults()
{
    DemoState state;
    state.keymap.fill(0, DemoTransport::Layers * DemoTransport::Rows * DemoTransport::Cols);
    state.encoders.fill(0, DemoTransport::Layers * 2);

    // Layer 0: 65% ANSI.
    const char *row0[] = {"KC_ESC", "KC_1", "KC_2", "KC_3", "KC_4", "KC_5", "KC_6", "KC_7",
                          "KC_8", "KC_9", "KC_0", "KC_MINS", "KC_EQL", "KC_BSPC"};
    for (int c = 0; c < 14; ++c) {
        setKey(state.keymap, 0, 0, c, row0[c]);
    }
    setKey(state.keymap, 0, 0, 14, "KC_NO");

    const char *row1[] = {"KC_TAB", "KC_Q", "KC_W", "KC_E", "KC_R", "KC_T", "KC_Y",
                          "KC_U", "KC_I", "KC_O", "KC_P", "KC_LBRC", "KC_RBRC", "KC_BSLS"};
    for (int c = 0; c < 14; ++c) {
        setKey(state.keymap, 0, 1, c, row1[c]);
    }

    const char *row2[] = {"KC_CAPS", "KC_A", "KC_S", "KC_D", "KC_F", "KC_G", "KC_H",
                          "KC_J", "KC_K", "KC_L", "KC_SCLN", "KC_QUOT", "KC_ENT"};
    for (int c = 0; c < 13; ++c) {
        setKey(state.keymap, 0, 2, c, row2[c]);
    }

    const char *row3[] = {"KC_LSFT", "KC_Z", "KC_X", "KC_C", "KC_V", "KC_B", "KC_N",
                          "KC_M", "KC_COMM", "KC_DOT", "KC_SLSH", "KC_RSFT"};
    for (int c = 0; c < 12; ++c) {
        setKey(state.keymap, 0, 3, c, row3[c]);
    }

    const char *row4[] = {"KC_LCTL", "KC_LGUI", "KC_LALT", "KC_SPC", "KC_RALT", "MO(1)", "MO(2)"};
    for (int c = 0; c < 7; ++c) {
        setKey(state.keymap, 0, 4, c, row4[c]);
    }

    // Layer 1: function keys and navigation.
    const char *fkeys[] = {"KC_F1", "KC_F2", "KC_F3", "KC_F4", "KC_F5", "KC_F6",
                           "KC_F7", "KC_F8", "KC_F9", "KC_F10", "KC_F11", "KC_F12"};
    for (int c = 0; c < 12; ++c) {
        setKey(state.keymap, 1, 0, c, fkeys[c]);
    }
    setKey(state.keymap, 1, 0, 12, "KC_PSCR");
    setKey(state.keymap, 1, 0, 13, "KC_DEL");
    setKey(state.keymap, 1, 0, 14, "KC_NO");
    setKey(state.keymap, 1, 2, 9, "KC_LEFT");
    setKey(state.keymap, 1, 2, 10, "KC_DOWN");
    setKey(state.keymap, 1, 2, 11, "KC_UP");
    setKey(state.keymap, 1, 2, 12, "KC_RGHT");
    setKey(state.keymap, 1, 1, 11, "KC_HOME");
    setKey(state.keymap, 1, 1, 12, "KC_PGUP");
    setKey(state.keymap, 1, 3, 10, "KC_END");
    setKey(state.keymap, 1, 3, 11, "KC_PGDN");

    // Layer 2: media controls.
    const char *media[] = {"KC_TRNS", "KC_MPLY", "KC_MPRV", "KC_MNXT", "KC_VOLD", "KC_VOLU", "KC_MUTE"};
    for (int c = 0; c < 7; ++c) {
        setKey(state.keymap, 2, 0, c, media[c]);
    }

    // Layer 3: underglow.
    const char *light[] = {"KC_TRNS", "UG_TOGG", "UG_NEXT", "UG_PREV", "UG_HUEU", "UG_HUED",
                           "UG_SATU", "UG_SATD", "UG_VALU", "UG_VALD", "UG_SPDU", "UG_SPDD"};
    for (int c = 0; c < 12; ++c) {
        setKey(state.keymap, 3, 0, c, light[c]);
    }

    // Encoder: volume on layer 0, zoom on layer 1.
    state.encoders[0] = kc("KC_VOLD");
    state.encoders[1] = kc("KC_VOLU");
    state.encoders[2] = kc("KC_PGDN");
    state.encoders[3] = kc("KC_PGUP");

    // A few example macros.
    MacroList macros;
    MacroSequence hello;
    Macros::parseExpression(QStringLiteral("Hello from QQVia!"), &hello);
    macros.append(hello);
    MacroSequence copy;
    Macros::parseExpression(QStringLiteral("{KC_LCTL,KC_C}"), &copy);
    macros.append(copy);
    MacroSequence signature;
    Macros::parseExpression(QStringLiteral("QQVia {50} macro"), &signature);
    macros.append(signature);
    while (macros.size() < 8) {
        macros.append(MacroSequence());
    }
    state.macros = Macros::toBuffer(macros, 13, KeycodeDatabase::instance());
    state.macros.resize(512);

    state.custom.insert(0x0001, QByteArray(1, char(200)));  // brightness
    state.custom.insert(0x0002, QByteArray(1, char(3)));    // effect
    state.custom.insert(0x0003, QByteArray(1, char(128)));  // speed
    state.custom.insert(0x0004, QByteArray{char(170), char(210)}); // hue, sat
    state.custom.insert(0x0005, QByteArray(1, char(5)));    // knob step
    state.custom.insert(0x0006, QByteArray(1, char(0)));    // knob reverse
    return state;
}

DemoState &state()
{
    static DemoState s = buildDefaults();
    return s;
}

QByteArray baseReply(const QByteArray &command)
{
    QByteArray reply(32, '\0');
    if (!command.isEmpty()) {
        reply[0] = command.at(0);
    }
    return reply;
}

QVector<quint16> &keymapState()
{
    return state().keymap;
}

} // namespace

DemoTransport::DemoTransport() = default;

DeviceDescriptor DemoTransport::descriptor() const
{
    DeviceDescriptor d;
    d.name = QStringLiteral("QQVia Demo 65");
    d.manufacturer = QStringLiteral("QQVia");
    d.serial = QStringLiteral("DEMO-0001");
    d.path = QStringLiteral("demo://keyboard");
    d.vendorId = 0x1209;
    d.productId = 0x0001;
    d.demo = true;
    return d;
}

bool DemoTransport::open(QString *error)
{
    if (error) {
        error->clear();
    }
    m_open = true;
    return true;
}

void DemoTransport::close()
{
    m_open = false;
}

void DemoTransport::resetDemoState()
{
    state() = buildDefaults();
}

bool DemoTransport::sendReport(const QByteArray &report, QString *error)
{
    if (!m_open) {
        if (error) {
            *error = QStringLiteral("The demo keyboard is not open.");
        }
        return false;
    }
    m_pending = handle(report);
    if (error) {
        error->clear();
    }
    return true;
}

QByteArray DemoTransport::readReport(int timeoutMs, QString *error)
{
    Q_UNUSED(timeoutMs);
    if (!m_open) {
        if (error) {
            *error = QStringLiteral("The demo keyboard is not open.");
        }
        return {};
    }
    QByteArray out = m_pending;
    m_pending.clear();
    if (error) {
        error->clear();
    }
    return out;
}

QByteArray DemoTransport::handle(const QByteArray &command)
{
    QByteArray reply = baseReply(command);
    if (command.size() < 1) {
        return reply;
    }
    const int id = static_cast<unsigned char>(command.at(0));
    auto arg = [&command](int index) -> int {
        return index < command.size() ? static_cast<unsigned char>(command.at(index)) : 0;
    };

    switch (id) {
    case Via::GetProtocolVersion:
        reply[1] = 0x00;
        reply[2] = 0x0D;
        break;
    case Via::GetKeyboardValue: {
        const int valueId = arg(1);
        reply[1] = static_cast<char>(valueId);
        if (valueId == Via::LayoutOptions) {
            reply[2] = static_cast<char>((state().layoutOptions >> 24) & 0xFF);
            reply[3] = static_cast<char>((state().layoutOptions >> 16) & 0xFF);
            reply[4] = static_cast<char>((state().layoutOptions >> 8) & 0xFF);
            reply[5] = static_cast<char>(state().layoutOptions & 0xFF);
        } else if (valueId == Via::Uptime) {
            const quint32 value = state().uptime;
            reply[2] = static_cast<char>((value >> 24) & 0xFF);
            reply[3] = static_cast<char>((value >> 16) & 0xFF);
            reply[4] = static_cast<char>((value >> 8) & 0xFF);
            reply[5] = static_cast<char>(value & 0xFF);
        } else if (valueId == Via::FirmwareVersion) {
            reply[2] = 0x00;
            reply[3] = 0x01;
            reply[4] = 0x00;
            reply[5] = 0x00;
        } else if (valueId == Via::KeycodesVersion) {
            reply[2] = 0x00;
            reply[3] = 0x00;
            reply[4] = 0x00;
            reply[5] = 0x09;
        } else if (valueId == Via::SwitchMatrixState) {
            // Packed matrix rows. The demo matrix is idle, but we expose the
            // correct shape so the tester can draw it.
            const int offset = arg(2);
            const int bytesPerRow = (Cols + 7) / 8;
            int out = 3;
            for (int row = 0; row < Rows && row + offset < Rows; ++row) {
                for (int b = 0; b < bytesPerRow && out < 32; ++b) {
                    reply[out++] = 0;
                }
            }
        } else {
            reply[0] = static_cast<char>(Via::Unhandled);
        }
        break;
    }
    case Via::SetKeyboardValue: {
        const int valueId = arg(1);
        if (valueId == Via::LayoutOptions) {
            state().layoutOptions = (static_cast<quint32>(arg(2)) << 24) |
                                    (static_cast<quint32>(arg(3)) << 16) |
                                    (static_cast<quint32>(arg(4)) << 8) | static_cast<quint32>(arg(5));
        } else if (valueId == Via::DeviceIndication) {
            // Nothing to flash in the demo.
        } else {
            reply[0] = static_cast<char>(Via::Unhandled);
        }
        break;
    }
    case Via::GetKeycode: {
        const int layer = arg(1);
        const int row = arg(2);
        const int col = arg(3);
        const int index = layer * Rows * Cols + row * Cols + col;
        const quint16 value = (index >= 0 && index < state().keymap.size()) ? state().keymap.at(index) : 0;
        reply[4] = static_cast<char>((value >> 8) & 0xFF);
        reply[5] = static_cast<char>(value & 0xFF);
        break;
    }
    case Via::SetKeycode: {
        const int layer = arg(1);
        const int row = arg(2);
        const int col = arg(3);
        const int index = layer * Rows * Cols + row * Cols + col;
        if (index >= 0 && index < state().keymap.size()) {
            state().keymap[index] = static_cast<quint16>((arg(4) << 8) | arg(5));
        }
        break;
    }
    case Via::ResetKeymap: {
        const DemoState defaults = buildDefaults();
        state().keymap = defaults.keymap;
        state().encoders = defaults.encoders;
        break;
    }
    case Via::GetLayerCount:
        reply[1] = static_cast<char>(Layers);
        break;
    case Via::GetBuffer: {
        const int offset = (arg(1) << 8) | arg(2);
        const int size = qMin(arg(3), 28);
        const QVector<quint16> &keymap = keymapState();
        for (int i = 0; i < size; ++i) {
            const int byteIndex = offset + i;
            const int keyIndex = byteIndex / 2;
            const bool high = (byteIndex % 2) == 0;
            const quint16 value = (keyIndex >= 0 && keyIndex < keymap.size()) ? keymap.at(keyIndex) : 0;
            reply[4 + i] = static_cast<char>(high ? ((value >> 8) & 0xFF) : (value & 0xFF));
        }
        break;
    }
    case Via::SetBuffer: {
        const int offset = (arg(1) << 8) | arg(2);
        const int size = qMin(arg(3), 28);
        QVector<quint16> &keymap = keymapState();
        for (int i = 0; i < size; ++i) {
            const int byteIndex = offset + i;
            const int keyIndex = byteIndex / 2;
            if (keyIndex < 0 || keyIndex >= keymap.size()) {
                continue;
            }
            const int value = arg(4 + i);
            if ((byteIndex % 2) == 0) {
                keymap[keyIndex] = static_cast<quint16>((keymap.at(keyIndex) & 0x00FF) | (value << 8));
            } else {
                keymap[keyIndex] = static_cast<quint16>((keymap.at(keyIndex) & 0xFF00) | value);
            }
        }
        break;
    }
    case Via::GetEncoder: {
        const int layer = arg(1);
        const int index = arg(2);
        const int direction = arg(3) ? 1 : 0;
        const int slot = layer * 2 + direction;
        const quint16 value = (index == 0 && slot < state().encoders.size()) ? state().encoders.at(slot) : 0;
        reply[4] = static_cast<char>((value >> 8) & 0xFF);
        reply[5] = static_cast<char>(value & 0xFF);
        break;
    }
    case Via::SetEncoder: {
        const int layer = arg(1);
        const int index = arg(2);
        const int direction = arg(3) ? 1 : 0;
        const int slot = layer * 2 + direction;
        if (index == 0 && slot < state().encoders.size()) {
            state().encoders[slot] = static_cast<quint16>((arg(4) << 8) | arg(5));
        }
        break;
    }
    case Via::MacroGetCount:
        reply[1] = 8;
        break;
    case Via::MacroGetBufferSize:
        reply[1] = static_cast<char>((state().macros.size() >> 8) & 0xFF);
        reply[2] = static_cast<char>(state().macros.size() & 0xFF);
        break;
    case Via::MacroGetBuffer: {
        const int offset = (arg(1) << 8) | arg(2);
        const int size = qMin(arg(3), 28);
        for (int i = 0; i < size; ++i) {
            reply[4 + i] = (offset + i < state().macros.size()) ? state().macros.at(offset + i) : 0;
        }
        break;
    }
    case Via::MacroSetBuffer: {
        const int offset = (arg(1) << 8) | arg(2);
        const int size = qMin(arg(3), 28);
        if (offset + size > state().macros.size()) {
            state().macros.resize(offset + size);
        }
        for (int i = 0; i < size; ++i) {
            state().macros[offset + i] = command.at(4 + i);
        }
        break;
    }
    case Via::MacroReset:
        state().macros.fill('\0');
        break;
    case Via::CustomGetValue: {
        const int channel = arg(1);
        const int valueId = arg(2);
        reply[1] = static_cast<char>(channel);
        reply[2] = static_cast<char>(valueId);
        const QByteArray value = state().custom.value(static_cast<quint16>((channel << 8) | valueId));
        for (int i = 0; i < value.size() && 3 + i < reply.size(); ++i) {
            reply[3 + i] = value.at(i);
        }
        break;
    }
    case Via::CustomSetValue: {
        const int channel = arg(1);
        const int valueId = arg(2);
        QByteArray value;
        for (int i = 3; i < command.size(); ++i) {
            value.append(command.at(i));
        }
        while (value.size() > 1 && value.endsWith('\0')) {
            value.chop(1);
        }
        state().custom.insert(static_cast<quint16>((channel << 8) | valueId), value);
        break;
    }
    case Via::CustomSave:
        break;
    case Via::EepromReset:
        state() = buildDefaults();
        break;
    case Via::BootloaderJump:
        reply[0] = static_cast<char>(Via::Unhandled);
        break;
    default:
        reply[0] = static_cast<char>(Via::Unhandled);
        break;
    }
    return reply;
}
