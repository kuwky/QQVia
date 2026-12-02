// QQVia - native VIA-compatible keyboard configurator
// Copyright (C) 2026 QQVia contributors
// SPDX-License-Identifier: MIT

#pragma once

#include "hid.h"

#include <QByteArray>
#include <QString>
#include <QVector>

#include <functional>
#include <memory>

namespace Via {

using LogHandler = std::function<void(const QString &line)>;
void setLogHandler(LogHandler handler);
QString hexDump(const QByteArray &data, int maxBytes = 32);

enum Command : quint8 {
    GetProtocolVersion = 0x01,
    GetKeyboardValue = 0x02,
    SetKeyboardValue = 0x03,
    GetKeycode = 0x04,
    SetKeycode = 0x05,
    ResetKeymap = 0x06,
    CustomSetValue = 0x07,
    CustomGetValue = 0x08,
    CustomSave = 0x09,
    EepromReset = 0x0A,
    BootloaderJump = 0x0B,
    MacroGetCount = 0x0C,
    MacroGetBufferSize = 0x0D,
    MacroGetBuffer = 0x0E,
    MacroSetBuffer = 0x0F,
    MacroReset = 0x10,
    GetLayerCount = 0x11,
    GetBuffer = 0x12,
    SetBuffer = 0x13,
    GetEncoder = 0x14,
    SetEncoder = 0x15,
    Unhandled = 0xFF,
};

enum KeyboardValue : quint8 {
    Uptime = 0x01,
    LayoutOptions = 0x02,
    SwitchMatrixState = 0x03,
    FirmwareVersion = 0x04,
    DeviceIndication = 0x05,
    KeycodesVersion = 0x06,
};

enum Channel : quint8 {
    CustomChannel = 0,
    BacklightChannel = 1,
    RgblightChannel = 2,
    RgbMatrixChannel = 3,
    AudioChannel = 4,
    LedMatrixChannel = 5,
};

struct DeviceState {
    int protocol = 0;
    int firmwareVersion = 0;
    quint32 keycodesVersion = 0;
    int layerCount = 0;
    int macroCount = 0;
    int macroBufferSize = 0;
    bool macrosSupported = false;
    bool encodersSupported = false;
};

class Client
{
public:
    explicit Client(std::unique_ptr<Transport> transport);
    ~Client();

    DeviceDescriptor descriptor() const;
    const DeviceState &state() const { return m_state; }
    bool isConnected() const { return m_connected; }
    Transport *transport() const { return m_transport.get(); }

    bool connect(QString *error = nullptr);
    void disconnect();

    bool request(const QByteArray &command, QByteArray *reply, QString *error = nullptr,
                 int timeoutMs = 900);

    bool readProtocolVersion(int *version, QString *error = nullptr);
    bool readLayerCount(int *count, QString *error = nullptr);
    bool readLayoutOptions(quint32 *options, QString *error = nullptr);
    bool writeLayoutOptions(quint32 options, QString *error = nullptr);
    bool readUptime(quint32 *value, QString *error = nullptr);
    bool readFirmwareVersion(quint32 *version, QString *error = nullptr);
    bool readKeycodesVersion(quint32 *version, QString *error = nullptr);
    bool deviceIndication(quint8 value, QString *error = nullptr);

    bool readKeycode(int layer, int row, int col, quint16 *keycode, QString *error = nullptr);
    bool writeKeycode(int layer, int row, int col, quint16 keycode, QString *error = nullptr);
    bool readKeymap(int rows, int cols, int layers, QVector<QVector<quint16>> *keymap,
                    QString *error = nullptr);
    bool writeKeymap(const QVector<QVector<quint16>> &keymap, int cols, QString *error = nullptr);
    bool resetKeymap(QString *error = nullptr);

    bool readEncoder(int layer, int index, bool clockwise, quint16 *keycode, QString *error = nullptr);
    bool writeEncoder(int layer, int index, bool clockwise, quint16 keycode, QString *error = nullptr);

    bool readMacroInfo(QString *error = nullptr);
    QByteArray readMacroBuffer(QString *error = nullptr);
    bool writeMacroBuffer(const QByteArray &buffer, QString *error = nullptr);
    bool resetMacros(QString *error = nullptr);

    bool getCustomValue(quint8 channel, quint8 valueId, QByteArray *value, QString *error = nullptr,
                        int expected = 1);
    bool setCustomValue(quint8 channel, quint8 valueId, const QByteArray &value,
                        QString *error = nullptr);
    bool saveCustomValues(QString *error = nullptr);

    // Returns up to 28 bytes of packed matrix data starting at offset.
    QByteArray readMatrixState(int offset, QString *error = nullptr);

    bool eepromReset(QString *error = nullptr);
    bool jumpToBootloader(QString *error = nullptr);

    static QString protocolName(int protocol);

private:
    std::unique_ptr<Transport> m_transport;
    DeviceState m_state;
    bool m_connected = false;
};

} // namespace Via
