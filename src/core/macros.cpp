// QQVia - native VIA-compatible keyboard configurator
// Copyright (C) 2026 QQVia contributors
// SPDX-License-Identifier: MIT

#include "macros.h"

#include "keycodes.h"

#include <QRegularExpression>

namespace {

constexpr int kTap = 1;
constexpr int kDown = 2;
constexpr int kUp = 3;
constexpr int kDelay = 4;
constexpr int kPrefix = 1;
constexpr int kDelayTerminator = 124; // '|'
constexpr int kMacroTerminator = 0;

bool isKeyAction(MacroActionType type)
{
    return type == MacroActionType::Tap || type == MacroActionType::Down || type == MacroActionType::Up;
}

} // namespace

namespace Macros {

bool validateExpression(const QString &expression, QString *error)
{
    int index = 0;
    while (index < expression.size()) {
        const QChar c = expression.at(index);
        if (c == QLatin1Char('\\') && index + 1 < expression.size() &&
            expression.at(index + 1) == QLatin1Char('{')) {
            index += 2;
            continue;
        }
        if (c != QLatin1Char('{')) {
            ++index;
            continue;
        }
        int end = index + 1;
        while (end < expression.size() && expression.at(end) != QLatin1Char('}')) {
            ++end;
        }
        if (end >= expression.size()) {
            if (error) {
                *error = QStringLiteral("Unclosed keycode block: missing '}'.");
            }
            return false;
        }
        const QString content = expression.mid(index + 1, end - index - 1).trimmed();
        if (content.isEmpty()) {
            if (error) {
                *error = QStringLiteral("Empty {} block. Use \\{} to type a literal brace.");
            }
            return false;
        }
        if (QRegularExpression(QStringLiteral("^\\d+$")).match(content).hasMatch()) {
            bool ok = false;
            const int ms = content.toInt(&ok);
            if (!ok || ms > 9999) {
                if (error) {
                    *error = QStringLiteral("Delays must be between 0 and 9999 ms.");
                }
                return false;
            }
        } else {
            QString body = content;
            if (body.startsWith(QLatin1Char('+')) || body.startsWith(QLatin1Char('-'))) {
                body = body.mid(1);
            }
            const QStringList keycodes = body.split(QLatin1Char(','));
            const KeycodeDatabase &db = KeycodeDatabase::instance();
            for (const QString &keycode : keycodes) {
                const QString k = keycode.trimmed();
                if (k.isEmpty()) {
                    continue;
                }
                quint16 value = 0;
                if (!db.parseExpression(k, 13, &value)) {
                    if (error) {
                        *error = QStringLiteral("Unknown keycode: %1").arg(k);
                    }
                    return false;
                }
            }
        }
        index = end + 1;
    }
    if (error) {
        error->clear();
    }
    return true;
}

bool parseExpression(const QString &expression, MacroSequence *sequence, QString *error)
{
    if (!validateExpression(expression, error)) {
        return false;
    }
    MacroSequence out;
    int index = 0;
    QString text;
    auto flushText = [&out, &text]() {
        if (!text.isEmpty()) {
            out.append({MacroActionType::Text, {}, 0, text});
            text.clear();
        }
    };

    while (index < expression.size()) {
        const QChar c = expression.at(index);
        if (c == QLatin1Char('\\') && index + 1 < expression.size() &&
            expression.at(index + 1) == QLatin1Char('{')) {
            text += QLatin1Char('{');
            index += 2;
            continue;
        }
        if (c != QLatin1Char('{')) {
            text += c;
            ++index;
            continue;
        }
        flushText();
        int end = index + 1;
        while (end < expression.size() && expression.at(end) != QLatin1Char('}')) {
            ++end;
        }
        const QString content = expression.mid(index + 1, end - index - 1).trimmed();
        index = end + 1;

        static const QRegularExpression digits(QStringLiteral("^\\d+$"));
        if (digits.match(content).hasMatch()) {
            out.append({MacroActionType::Delay, {}, content.toInt(), {}});
            continue;
        }
        QString body = content;
        QChar action;
        if (body.startsWith(QLatin1Char('+')) || body.startsWith(QLatin1Char('-'))) {
            action = body.at(0);
            body = body.mid(1);
        }
        QStringList keycodes;
        for (const QString &k : body.split(QLatin1Char(','))) {
            const QString trimmed = k.trimmed().toUpper();
            if (!trimmed.isEmpty()) {
                keycodes.append(trimmed);
            }
        }
        if (!action.isNull()) {
            if (!keycodes.isEmpty()) {
                out.append({action == QLatin1Char('+') ? MacroActionType::Down : MacroActionType::Up,
                            keycodes.first(), 0, {}});
            }
        } else if (keycodes.size() == 1) {
            out.append({MacroActionType::Tap, keycodes.first(), 0, {}});
        } else {
            // A chord is stored as down events in order, followed by ups in
            // reverse order. This mirrors VIA's optimized representation.
            for (const QString &k : keycodes) {
                out.append({MacroActionType::Down, k, 0, {}});
            }
            for (int i = keycodes.size() - 1; i >= 0; --i) {
                out.append({MacroActionType::Up, keycodes.at(i), 0, {}});
            }
        }
    }
    flushText();
    if (sequence) {
        *sequence = out;
    }
    return true;
}

QString toExpression(const MacroSequence &sequence)
{
    QStringList parts;
    for (const MacroAction &action : sequence) {
        switch (action.type) {
        case MacroActionType::Tap:
            parts.append(QLatin1Char('{') + action.keycode + QLatin1Char('}'));
            break;
        case MacroActionType::Down:
            parts.append(QStringLiteral("{+%1}").arg(action.keycode));
            break;
        case MacroActionType::Up:
            parts.append(QStringLiteral("{-%1}").arg(action.keycode));
            break;
        case MacroActionType::Delay:
            parts.append(QStringLiteral("{%1}").arg(action.delay));
            break;
        case MacroActionType::Text:
            parts.append(QString(action.text).replace(QLatin1Char('{'), QStringLiteral("\\{")));
            break;
        }
    }
    return parts.join(QString());
}

QByteArray toBytes(const MacroSequence &sequence, int protocol, const KeycodeDatabase &db)
{
    QByteArray bytes;
    const bool modern = protocol >= 11;
    for (const MacroAction &action : sequence) {
        switch (action.type) {
        case MacroActionType::Tap:
        case MacroActionType::Down:
        case MacroActionType::Up: {
            const quint16 value = db.valueFor(action.keycode, protocol);
            if (modern) {
                bytes.append(kPrefix);
            }
            bytes.append(action.type == MacroActionType::Tap ? kTap
                       : action.type == MacroActionType::Down ? kDown
                                                              : kUp);
            bytes.append(static_cast<char>(value & 0xff));
            break;
        }
        case MacroActionType::Delay: {
            if (!modern) {
                break;
            }
            bytes.append(kPrefix);
            bytes.append(kDelay);
            const QString digits = QString::number(qBound(0, action.delay, 9999));
            for (const QChar c : digits) {
                bytes.append(static_cast<char>(c.unicode()));
            }
            bytes.append(kDelayTerminator);
            break;
        }
        case MacroActionType::Text: {
            for (const QChar c : action.text) {
                if (c.unicode() < 0x100) {
                    bytes.append(static_cast<char>(c.unicode()));
                }
            }
            break;
        }
        }
    }
    bytes.append(kMacroTerminator);
    return bytes;
}

MacroList parseBuffer(const QByteArray &buffer, int protocol, int macroCount, const KeycodeDatabase &db)
{
    MacroList macros;
    MacroSequence current;
    const bool modern = protocol >= 11;
    int i = 0;
    while (i < buffer.size() && macros.size() < macroCount) {
        const int byte = static_cast<unsigned char>(buffer.at(i));
        if (byte == kMacroTerminator) {
            macros.append(current);
            current.clear();
            ++i;
            continue;
        }
        if (modern && byte == kPrefix) {
            if (i + 1 >= buffer.size()) {
                break;
            }
            const int action = static_cast<unsigned char>(buffer.at(i + 1));
            if (action == kTap || action == kDown || action == kUp) {
                if (i + 2 >= buffer.size()) {
                    break;
                }
                const int value = static_cast<unsigned char>(buffer.at(i + 2));
                QString code = db.codeFor(static_cast<quint16>(value), protocol);
                if (code.isEmpty()) {
                    code = QString::number(value);
                }
                current.append({action == kTap ? MacroActionType::Tap
                                : action == kDown ? MacroActionType::Down
                                                  : MacroActionType::Up,
                                code, 0, {}});
                i += 3;
                continue;
            }
            if (action == kDelay) {
                i += 2;
                QString digits;
                while (i < buffer.size()) {
                    const int b = static_cast<unsigned char>(buffer.at(i));
                    ++i;
                    if (b == kDelayTerminator) {
                        break;
                    }
                    if (b >= '0' && b <= '9') {
                        digits += QChar(b);
                    }
                }
                if (!digits.isEmpty()) {
                    current.append({MacroActionType::Delay, {}, digits.toInt(), {}});
                }
                continue;
            }
        }
        if (!modern && (byte == kTap || byte == kDown || byte == kUp)) {
            if (i + 1 >= buffer.size()) {
                break;
            }
            const int value = static_cast<unsigned char>(buffer.at(i + 1));
            QString code = db.codeFor(static_cast<quint16>(value), protocol);
            if (code.isEmpty()) {
                code = QString::number(value);
            }
            current.append({byte == kTap ? MacroActionType::Tap
                            : byte == kDown ? MacroActionType::Down
                                            : MacroActionType::Up,
                            code, 0, {}});
            i += 2;
            continue;
        }
        // Character stream. Coalesce adjacent characters.
        const QChar ch(static_cast<ushort>(byte));
        if (!current.isEmpty() && current.last().type == MacroActionType::Text) {
            current.last().text += ch;
        } else {
            current.append({MacroActionType::Text, {}, 0, QString(ch)});
        }
        ++i;
    }
    while (macros.size() < macroCount) {
        macros.append(MacroSequence());
    }
    return macros;
}

QByteArray toBuffer(const MacroList &macros, int protocol, const KeycodeDatabase &db)
{
    QByteArray out;
    for (const MacroSequence &sequence : macros) {
        out.append(toBytes(sequence, protocol, db));
    }
    return out;
}

QString preview(const MacroSequence &sequence, int maxLength)
{
    QString text;
    for (const MacroAction &action : sequence) {
        switch (action.type) {
        case MacroActionType::Tap:
            text += QStringLiteral("[%1]").arg(action.keycode);
            break;
        case MacroActionType::Down:
            text += QStringLiteral("↓%1 ").arg(action.keycode);
            break;
        case MacroActionType::Up:
            text += QStringLiteral("↑%1 ").arg(action.keycode);
            break;
        case MacroActionType::Delay:
            text += QStringLiteral("(%1 ms) ").arg(action.delay);
            break;
        case MacroActionType::Text:
            text += action.text;
            break;
        }
        if (text.size() > maxLength) {
            return text.left(maxLength - 1) + QChar(0x2026);
        }
    }
    return text;
}

} // namespace Macros
