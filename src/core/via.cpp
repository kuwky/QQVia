// QQVia - native VIA-compatible keyboard configurator
// Copyright (C) 2026 QQVia contributors
// SPDX-License-Identifier: MIT

#include "via.h"

#include <QThread>

namespace {

constexpr int kReportSize = 32;
constexpr int kMaxChunk = 28;

Via::LogHandler g_logHandler;

void logLine(const QString &line)
{
    if (g_logHandler) {
        g_logHandler(line);
    }
}

void setError(QString *error, const QString &text)
{
    if (error) {
        *error = text;
    }
}

quint32 readU32(const QByteArray &data, int offset)
{
    if (data.size() < offset + 4) {
        return 0;
    }
    return (static_cast<quint32>(static_cast<unsigned char>(data.at(offset))) << 24) |
           (static_cast<quint32>(static_cast<unsigned char>(data.at(offset + 1))) << 16) |
           (static_cast<quint32>(static_cast<unsigned char>(data.at(offset + 2))) << 8) |
           static_cast<quint32>(static_cast<unsigned char>(data.at(offset + 3)));
}

} // namespace

namespace Via {

void setLogHandler(LogHandler handler)
{
    g_logHandler = std::move(handler);
}

QString hexDump(const QByteArray &data, int maxBytes)
{
    QStringList parts;
    const int count = qMin(maxBytes, data.size());
    parts.reserve(count);
    for (int i = 0; i < count; ++i) {
        parts.append(QStringLiteral("%1").arg(static_cast<unsigned char>(data.at(i)), 2, 16, QLatin1Char('0')).toUpper());
    }
    if (data.size() > count) {
        parts.append(QStringLiteral("…"));
    }
    return parts.join(QLatin1Char(' '));
}

Client::Client(std::unique_ptr<Transport> transport)
    : m_transport(std::move(transport))
{
}

Client::~Client()
{
    disconnect();
}

DeviceDescriptor Client::descriptor() const
{
    return m_transport ? m_transport->descriptor() : DeviceDescriptor();
}

void Client::disconnect()
{
    if (m_transport && m_transport->isOpen()) {
        m_transport->close();
    }
    m_connected = false;
}

bool Client::request(const QByteArray &command, QByteArray *reply, QString *error, int timeoutMs)
{
    if (!m_transport) {
        setError(error, QStringLiteral("No transport available."));
        return false;
    }
    if (!m_transport->isOpen()) {
        setError(error, QStringLiteral("Device is not open."));
        return false;
    }
    QByteArray out = command;
    out.resize(kReportSize);

    for (int attempt = 0; attempt < 2; ++attempt) {
        QString sendError;
        logLine(QStringLiteral("→ %1").arg(hexDump(out)));
        if (!m_transport->sendReport(out, &sendError)) {
            logLine(QStringLiteral("✖ %1").arg(sendError));
            setError(error, sendError);
            return false;
        }
        QString readError;
        QByteArray data = m_transport->readReport(timeoutMs, &readError);
        if (data.isEmpty()) {
            if (!readError.isEmpty()) {
                logLine(QStringLiteral("✖ %1").arg(readError));
                setError(error, readError);
                return false;
            }
            // A single dropped report happens on some hubs; retry once.
            logLine(QStringLiteral("… timeout, retrying"));
            continue;
        }
        logLine(QStringLiteral("← %1").arg(hexDump(data)));
        if (data.size() < 1) {
            continue;
        }
        const int id = static_cast<unsigned char>(data.at(0));
        if (id == Unhandled) {
            setError(error, QStringLiteral("The keyboard does not support command 0x%1.")
                                .arg(static_cast<int>(static_cast<unsigned char>(command.at(0))), 2, 16, QLatin1Char('0')));
            return false;
        }
        if (id != static_cast<unsigned char>(command.at(0))) {
            // Stale reply; try again.
            continue;
        }
        data.resize(kReportSize);
        if (reply) {
            *reply = data;
        }
        if (error) {
            error->clear();
        }
        return true;
    }
    setError(error, QStringLiteral("The keyboard did not answer. Check that it is connected and unlocked."));
    return false;
}

bool Client::readProtocolVersion(int *version, QString *error)
{
    QByteArray reply;
    QByteArray cmd;
    cmd.append(static_cast<char>(GetProtocolVersion));
    if (!request(cmd, &reply, error)) {
        return false;
    }
    const int v = (static_cast<unsigned char>(reply.at(1)) << 8) | static_cast<unsigned char>(reply.at(2));
    if (version) {
        *version = v;
    }
    return true;
}

bool Client::readLayerCount(int *count, QString *error)
{
    QByteArray reply;
    QByteArray cmd;
    cmd.append(static_cast<char>(GetLayerCount));
    if (!request(cmd, &reply, error)) {
        return false;
    }
    if (count) {
        *count = static_cast<unsigned char>(reply.at(1));
    }
    return true;
}

bool Client::readLayoutOptions(quint32 *options, QString *error)
{
    QByteArray reply;
    QByteArray cmd;
    cmd.append(static_cast<char>(GetKeyboardValue));
    cmd.append(static_cast<char>(LayoutOptions));
    if (!request(cmd, &reply, error)) {
        return false;
    }
    if (options) {
        *options = readU32(reply, 2);
    }
    return true;
}

bool Client::writeLayoutOptions(quint32 options, QString *error)
{
    QByteArray reply;
    QByteArray cmd;
    cmd.append(static_cast<char>(SetKeyboardValue));
    cmd.append(static_cast<char>(LayoutOptions));
    cmd.append(static_cast<char>((options >> 24) & 0xFF));
    cmd.append(static_cast<char>((options >> 16) & 0xFF));
    cmd.append(static_cast<char>((options >> 8) & 0xFF));
    cmd.append(static_cast<char>(options & 0xFF));
    return request(cmd, &reply, error);
}

bool Client::readUptime(quint32 *value, QString *error)
{
    QByteArray reply;
    QByteArray cmd;
    cmd.append(static_cast<char>(GetKeyboardValue));
    cmd.append(static_cast<char>(Uptime));
    if (!request(cmd, &reply, error)) {
        return false;
    }
    if (value) {
        *value = readU32(reply, 2);
    }
    return true;
}

bool Client::readFirmwareVersion(quint32 *version, QString *error)
{
    QByteArray reply;
    QByteArray cmd;
    cmd.append(static_cast<char>(GetKeyboardValue));
    cmd.append(static_cast<char>(FirmwareVersion));
    if (!request(cmd, &reply, error)) {
        return false;
    }
    if (version) {
        *version = readU32(reply, 2);
    }
    return true;
}

bool Client::readKeycodesVersion(quint32 *version, QString *error)
{
    QByteArray reply;
    QByteArray cmd;
    cmd.append(static_cast<char>(GetKeyboardValue));
    cmd.append(static_cast<char>(KeycodesVersion));
    if (!request(cmd, &reply, error)) {
        return false;
    }
    if (version) {
        *version = readU32(reply, 2);
    }
    return true;
}

bool Client::deviceIndication(quint8 value, QString *error)
{
    QByteArray reply;
    QByteArray cmd;
    cmd.append(static_cast<char>(SetKeyboardValue));
    cmd.append(static_cast<char>(DeviceIndication));
    cmd.append(static_cast<char>(value));
    return request(cmd, &reply, error);
}

bool Client::readKeycode(int layer, int row, int col, quint16 *keycode, QString *error)
{
    QByteArray reply;
    QByteArray cmd;
    cmd.append(static_cast<char>(GetKeycode));
    cmd.append(static_cast<char>(layer));
    cmd.append(static_cast<char>(row));
    cmd.append(static_cast<char>(col));
    if (!request(cmd, &reply, error)) {
        return false;
    }
    if (keycode) {
        *keycode = (static_cast<quint16>(static_cast<unsigned char>(reply.at(4))) << 8) |
                   static_cast<unsigned char>(reply.at(5));
    }
    return true;
}

bool Client::writeKeycode(int layer, int row, int col, quint16 keycode, QString *error)
{
    QByteArray reply;
    QByteArray cmd;
    cmd.append(static_cast<char>(SetKeycode));
    cmd.append(static_cast<char>(layer));
    cmd.append(static_cast<char>(row));
    cmd.append(static_cast<char>(col));
    cmd.append(static_cast<char>((keycode >> 8) & 0xFF));
    cmd.append(static_cast<char>(keycode & 0xFF));
    return request(cmd, &reply, error);
}

bool Client::readKeymap(int rows, int cols, int layers, QVector<QVector<quint16>> *keymap, QString *error)
{
    const int length = rows * cols;
    if (length <= 0 || layers <= 0) {
        setError(error, QStringLiteral("Invalid matrix dimensions."));
        return false;
    }
    QVector<QVector<quint16>> out;
    out.reserve(layers);

    if (m_state.protocol >= 8) {
        const int byteCount = length * 2;
        for (int layer = 0; layer < layers; ++layer) {
            QVector<quint16> keys;
            keys.reserve(length);
            for (int offset = 0; offset < byteCount; offset += kMaxChunk) {
                const int chunk = qMin(kMaxChunk, byteCount - offset);
                QByteArray cmd;
                cmd.append(static_cast<char>(GetBuffer));
                const int absolute = layer * byteCount + offset;
                cmd.append(static_cast<char>((absolute >> 8) & 0xFF));
                cmd.append(static_cast<char>(absolute & 0xFF));
                cmd.append(static_cast<char>(chunk));
                QByteArray reply;
                if (!request(cmd, &reply, error)) {
                    return false;
                }
                for (int i = 0; i + 1 < chunk; i += 2) {
                    const int index = 4 + i;
                    if (index + 1 >= reply.size()) {
                        break;
                    }
                    const quint16 value =
                        (static_cast<quint16>(static_cast<unsigned char>(reply.at(index))) << 8) |
                        static_cast<unsigned char>(reply.at(index + 1));
                    keys.append(value);
                }
            }
            while (keys.size() < length) {
                keys.append(0);
            }
            out.append(keys);
        }
    } else {
        for (int layer = 0; layer < layers; ++layer) {
            QVector<quint16> keys;
            keys.reserve(length);
            for (int index = 0; index < length; ++index) {
                quint16 value = 0;
                if (!readKeycode(layer, index / cols, index % cols, &value, error)) {
                    return false;
                }
                keys.append(value);
            }
            out.append(keys);
        }
    }
    if (keymap) {
        *keymap = out;
    }
    return true;
}

bool Client::writeKeymap(const QVector<QVector<quint16>> &keymap, int cols, QString *error)
{
    QVector<quint16> flat;
    for (const QVector<quint16> &layer : keymap) {
        flat += layer;
    }
    if (m_state.protocol >= 8) {
        QByteArray bytes;
        bytes.reserve(flat.size() * 2);
        for (quint16 value : flat) {
            bytes.append(static_cast<char>((value >> 8) & 0xFF));
            bytes.append(static_cast<char>(value & 0xFF));
        }
        for (int offset = 0; offset < bytes.size(); offset += kMaxChunk) {
            const int chunk = qMin(kMaxChunk, bytes.size() - offset);
            QByteArray cmd;
            cmd.append(static_cast<char>(SetBuffer));
            cmd.append(static_cast<char>((offset >> 8) & 0xFF));
            cmd.append(static_cast<char>(offset & 0xFF));
            cmd.append(static_cast<char>(chunk));
            cmd += bytes.mid(offset, chunk);
            QByteArray reply;
            if (!request(cmd, &reply, error)) {
                return false;
            }
        }
        return true;
    }

    if (cols <= 0) {
        setError(error, QStringLiteral("Invalid matrix dimensions."));
        return false;
    }
    for (int layer = 0; layer < keymap.size(); ++layer) {
        const QVector<quint16> &keys = keymap.at(layer);
        for (int index = 0; index < keys.size(); ++index) {
            if (!writeKeycode(layer, index / cols, index % cols, keys.at(index), error)) {
                return false;
            }
        }
    }
    return true;
}

bool Client::resetKeymap(QString *error)
{
    QByteArray reply;
    QByteArray cmd;
    cmd.append(static_cast<char>(ResetKeymap));
    return request(cmd, &reply, error);
}

bool Client::readEncoder(int layer, int index, bool clockwise, quint16 *keycode, QString *error)
{
    QByteArray reply;
    QByteArray cmd;
    cmd.append(static_cast<char>(GetEncoder));
    cmd.append(static_cast<char>(layer));
    cmd.append(static_cast<char>(index));
    cmd.append(static_cast<char>(clockwise ? 1 : 0));
    if (!request(cmd, &reply, error)) {
        return false;
    }
    if (keycode) {
        *keycode = (static_cast<quint16>(static_cast<unsigned char>(reply.at(4))) << 8) |
                   static_cast<unsigned char>(reply.at(5));
    }
    return true;
}

bool Client::writeEncoder(int layer, int index, bool clockwise, quint16 keycode, QString *error)
{
    QByteArray reply;
    QByteArray cmd;
    cmd.append(static_cast<char>(SetEncoder));
    cmd.append(static_cast<char>(layer));
    cmd.append(static_cast<char>(index));
    cmd.append(static_cast<char>(clockwise ? 1 : 0));
    cmd.append(static_cast<char>((keycode >> 8) & 0xFF));
    cmd.append(static_cast<char>(keycode & 0xFF));
    return request(cmd, &reply, error);
}

bool Client::readMacroInfo(QString *error)
{
    QByteArray countReply;
    QByteArray countCmd;
    countCmd.append(static_cast<char>(MacroGetCount));
    if (!request(countCmd, &countReply, error)) {
        return false;
    }
    m_state.macroCount = static_cast<unsigned char>(countReply.at(1));

    QByteArray sizeReply;
    QByteArray sizeCmd;
    sizeCmd.append(static_cast<char>(MacroGetBufferSize));
    if (!request(sizeCmd, &sizeReply, error)) {
        return false;
    }
    m_state.macroBufferSize =
        (static_cast<unsigned char>(sizeReply.at(1)) << 8) | static_cast<unsigned char>(sizeReply.at(2));
    m_state.macrosSupported = m_state.macroCount > 0 && m_state.macroBufferSize > 0;
    return true;
}

QByteArray Client::readMacroBuffer(QString *error)
{
    QByteArray out;
    if (!m_state.macrosSupported || m_state.macroBufferSize <= 0) {
        return out;
    }
    out.reserve(m_state.macroBufferSize);
    for (int offset = 0; offset < m_state.macroBufferSize; offset += kMaxChunk) {
        const int chunk = qMin(kMaxChunk, m_state.macroBufferSize - offset);
        QByteArray cmd;
        cmd.append(static_cast<char>(MacroGetBuffer));
        cmd.append(static_cast<char>((offset >> 8) & 0xFF));
        cmd.append(static_cast<char>(offset & 0xFF));
        cmd.append(static_cast<char>(chunk));
        QByteArray reply;
        if (!request(cmd, &reply, error)) {
            return {};
        }
        out += reply.mid(4, chunk);
    }
    return out;
}

bool Client::writeMacroBuffer(const QByteArray &buffer, QString *error)
{
    if (!m_state.macrosSupported) {
        setError(error, QStringLiteral("Macros are not supported by this keyboard."));
        return false;
    }
    if (buffer.size() > m_state.macroBufferSize) {
        setError(error, QStringLiteral("The macro buffer is too small (%1 bytes).")
                            .arg(m_state.macroBufferSize));
        return false;
    }
    if (!resetMacros(error)) {
        return false;
    }
    QByteArray reply;

    auto setChunk = [&](int offset, const QByteArray &data) {
        QByteArray cmd;
        cmd.append(static_cast<char>(MacroSetBuffer));
        cmd.append(static_cast<char>((offset >> 8) & 0xFF));
        cmd.append(static_cast<char>(offset & 0xFF));
        cmd.append(static_cast<char>(data.size()));
        cmd += data;
        return request(cmd, &reply, error);
    };

    const int lastOffset = m_state.macroBufferSize - 1;
    if (!setChunk(lastOffset, QByteArray(1, char(0xFF)))) {
        return false;
    }
    for (int offset = 0; offset < buffer.size(); offset += kMaxChunk) {
        if (!setChunk(offset, buffer.mid(offset, kMaxChunk))) {
            return false;
        }
    }
    if (!setChunk(lastOffset, QByteArray(1, char(0x00)))) {
        return false;
    }
    if (error) {
        error->clear();
    }
    return true;
}

bool Client::resetMacros(QString *error)
{
    QByteArray reply;
    QByteArray cmd;
    cmd.append(static_cast<char>(MacroReset));
    return request(cmd, &reply, error);
}

bool Client::getCustomValue(quint8 channel, quint8 valueId, QByteArray *value, QString *error, int expected)
{
    QByteArray cmd;
    cmd.append(static_cast<char>(CustomGetValue));
    cmd.append(static_cast<char>(channel));
    cmd.append(static_cast<char>(valueId));
    QByteArray reply;
    if (!request(cmd, &reply, error)) {
        return false;
    }
    if (value) {
        *value = reply.mid(3, expected);
    }
    return true;
}

bool Client::setCustomValue(quint8 channel, quint8 valueId, const QByteArray &value, QString *error)
{
    QByteArray cmd;
    cmd.append(static_cast<char>(CustomSetValue));
    cmd.append(static_cast<char>(channel));
    cmd.append(static_cast<char>(valueId));
    cmd += value;
    QByteArray reply;
    return request(cmd, &reply, error);
}

bool Client::saveCustomValues(QString *error)
{
    QByteArray reply;
    QByteArray cmd;
    cmd.append(static_cast<char>(CustomSave));
    return request(cmd, &reply, error);
}

QByteArray Client::readMatrixState(int offset, QString *error)
{
    QByteArray cmd;
    cmd.append(static_cast<char>(GetKeyboardValue));
    cmd.append(static_cast<char>(SwitchMatrixState));
    cmd.append(static_cast<char>(offset));
    QByteArray reply;
    if (!request(cmd, &reply, error)) {
        return {};
    }
    return reply.mid(3);
}

bool Client::eepromReset(QString *error)
{
    QByteArray reply;
    QByteArray cmd;
    cmd.append(static_cast<char>(EepromReset));
    return request(cmd, &reply, error);
}

bool Client::jumpToBootloader(QString *error)
{
    QByteArray reply;
    QByteArray cmd;
    cmd.append(static_cast<char>(BootloaderJump));
    return request(cmd, &reply, error);
}

bool Client::connect(QString *error)
{
    disconnect();
    if (!m_transport) {
        setError(error, QStringLiteral("No transport available."));
        return false;
    }
    if (!m_transport->open(error)) {
        return false;
    }
    m_state = DeviceState();
    QString localError;
    if (!readProtocolVersion(&m_state.protocol, &localError)) {
        disconnect();
        setError(error, QStringLiteral("Could not read the VIA protocol version: %1").arg(localError));
        return false;
    }
    if (m_state.protocol < 9 || m_state.protocol > 0x0F) {
        disconnect();
        setError(error, QStringLiteral("Unsupported VIA protocol version %1 (expected 9 through 15).")
                            .arg(m_state.protocol));
        return false;
    }

    if (!readLayerCount(&m_state.layerCount, &localError) || m_state.layerCount <= 0) {
        m_state.layerCount = 4;
    }
    quint32 firmware = 0;
    if (readFirmwareVersion(&firmware, &localError)) {
        m_state.firmwareVersion = static_cast<int>(firmware);
    }
    quint32 keycodes = 0;
    if (readKeycodesVersion(&keycodes, &localError)) {
        m_state.keycodesVersion = keycodes;
    }
    readMacroInfo(&localError);
    m_connected = true;
    if (error) {
        error->clear();
    }
    return true;
}

QString Client::protocolName(int protocol)
{
    switch (protocol) {
    case 9:
        return QStringLiteral("9 (VIA 2)");
    case 10:
        return QStringLiteral("10");
    case 11:
        return QStringLiteral("11");
    case 12:
        return QStringLiteral("12");
    case 13:
        return QStringLiteral("13 (VIA 3)");
    case 14:
        return QStringLiteral("14");
    case 15:
        return QStringLiteral("15");
    default:
        return QString::number(protocol);
    }
}

} // namespace Via
