// QQVia - native VIA-compatible keyboard configurator
// Copyright (C) 2026 QQVia contributors
// SPDX-License-Identifier: MIT

#include "uicommon.h"

#include <QStringList>

namespace {

int bitSizeForChoices(int count)
{
    int bits = 1;
    while ((1 << bits) < qMax(1, count)) {
        ++bits;
    }
    return bits;
}

class ExpressionParser
{
public:
    ExpressionParser(const QString &text, const QHash<QString, int> &values)
        : m_text(text), m_values(values)
    {
    }

    bool evaluate(bool *ok)
    {
        m_pos = 0;
        m_failed = false;
        const int value = parseOr();
        skipSpace();
        const bool good = !m_failed && m_pos >= m_text.size();
        if (ok) {
            *ok = good;
        }
        return good && value != 0;
    }

private:
    void skipSpace()
    {
        while (m_pos < m_text.size() && m_text.at(m_pos).isSpace()) {
            ++m_pos;
        }
    }

    bool consume(const QString &token)
    {
        skipSpace();
        if (m_text.mid(m_pos, token.size()) == token) {
            m_pos += token.size();
            return true;
        }
        return false;
    }

    int parseOr()
    {
        int value = parseAnd();
        while (true) {
            skipSpace();
            if (m_text.mid(m_pos, 2) == QLatin1String("||")) {
                m_pos += 2;
                const int right = parseAnd();
                value = (value != 0 || right != 0) ? 1 : 0;
            } else {
                break;
            }
        }
        return value;
    }

    int parseAnd()
    {
        int value = parseCompare();
        while (true) {
            skipSpace();
            if (m_text.mid(m_pos, 2) == QLatin1String("&&")) {
                m_pos += 2;
                const int right = parseCompare();
                value = (value != 0 && right != 0) ? 1 : 0;
            } else {
                break;
            }
        }
        return value;
    }

    int parseCompare()
    {
        const int left = parseUnary();
        skipSpace();
        struct Op {
            const char *text;
            int length;
        };
        static const Op ops[] = {
            {"==", 2}, {"!=", 2}, {">=", 2}, {"<=", 2}, {">", 1}, {"<", 1},
        };
        for (const Op &op : ops) {
            if (m_text.mid(m_pos, op.length) == QLatin1String(op.text)) {
                m_pos += op.length;
                const int right = parseUnary();
                if (qstrcmp(op.text, "==") == 0) {
                    return left == right ? 1 : 0;
                }
                if (qstrcmp(op.text, "!=") == 0) {
                    return left != right ? 1 : 0;
                }
                if (qstrcmp(op.text, ">=") == 0) {
                    return left >= right ? 1 : 0;
                }
                if (qstrcmp(op.text, "<=") == 0) {
                    return left <= right ? 1 : 0;
                }
                if (qstrcmp(op.text, ">") == 0) {
                    return left > right ? 1 : 0;
                }
                return left < right ? 1 : 0;
            }
        }
        return left;
    }

    int parseUnary()
    {
        skipSpace();
        if (consume(QStringLiteral("!"))) {
            return parseUnary() == 0 ? 1 : 0;
        }
        if (consume(QStringLiteral("-"))) {
            return -parseUnary();
        }
        return parsePrimary();
    }

    int parsePrimary()
    {
        skipSpace();
        if (m_pos >= m_text.size()) {
            m_failed = true;
            return 0;
        }
        if (consume(QStringLiteral("("))) {
            const int value = parseOr();
            if (!consume(QStringLiteral(")"))) {
                m_failed = true;
            }
            return value;
        }
        if (m_text.at(m_pos) == QLatin1Char('{')) {
            const int start = ++m_pos;
            while (m_pos < m_text.size() && m_text.at(m_pos) != QLatin1Char('}')) {
                ++m_pos;
            }
            if (m_pos >= m_text.size()) {
                m_failed = true;
                return 0;
            }
            const QString id = m_text.mid(start, m_pos - start).trimmed();
            ++m_pos;
            return m_values.value(id, 0);
        }
        if (m_text.at(m_pos).isDigit()) {
            bool ok = false;
            const QString number = readNumber();
            const int value = number.toInt(&ok, 0);
            if (!ok) {
                m_failed = true;
                return 0;
            }
            return value;
        }
        // Also accept bare identifiers and treat the first byte as the value.
        const int start = m_pos;
        while (m_pos < m_text.size() &&
               (m_text.at(m_pos).isLetterOrNumber() || m_text.at(m_pos) == QLatin1Char('_'))) {
            ++m_pos;
        }
        if (start == m_pos) {
            m_failed = true;
            return 0;
        }
        return m_values.value(m_text.mid(start, m_pos - start), 0);
    }

    QString readNumber()
    {
        const int start = m_pos;
        if (m_text.mid(m_pos, 2).compare(QLatin1String("0x"), Qt::CaseInsensitive) == 0) {
            m_pos += 2;
            while (m_pos < m_text.size() && isHex(m_text.at(m_pos))) {
                ++m_pos;
            }
        } else {
            while (m_pos < m_text.size() && m_text.at(m_pos).isDigit()) {
                ++m_pos;
            }
        }
        return m_text.mid(start, m_pos - start);
    }

    static bool isHex(QChar c)
    {
        return (c >= QLatin1Char('0') && c <= QLatin1Char('9')) ||
               (c >= QLatin1Char('a') && c <= QLatin1Char('f')) ||
               (c >= QLatin1Char('A') && c <= QLatin1Char('F'));
    }

    QString m_text;
    const QHash<QString, int> &m_values;
    int m_pos = 0;
    bool m_failed = false;
};

} // namespace

namespace UiCommon {

int layoutChoiceCount(const Definition &definition, int group)
{
    if (group < 0 || group >= definition.layoutLabels.size()) {
        return 0;
    }
    return qMax(0, definition.layoutLabels.at(group).size() - 1);
}

int layoutGroupCount(const Definition &definition)
{
    return definition.layoutLabels.size();
}

quint32 packLayoutOptions(const Definition &definition, const QMap<int, int> &options)
{
    quint32 packed = 0;
    const int groups = layoutGroupCount(definition);
    for (int group = 0; group < groups; ++group) {
        const int choices = layoutChoiceCount(definition, group);
        if (choices <= 0) {
            continue;
        }
        const int bits = bitSizeForChoices(choices);
        const int choice = qBound(0, options.value(group, 0), choices - 1);
        packed = (packed << bits) | static_cast<quint32>(choice);
    }
    return packed;
}

QMap<int, int> unpackLayoutOptions(const Definition &definition, quint32 packed)
{
    QMap<int, int> options;
    const int groups = layoutGroupCount(definition);
    for (int group = groups - 1; group >= 0; --group) {
        const int choices = layoutChoiceCount(definition, group);
        if (choices <= 0) {
            continue;
        }
        const int bits = bitSizeForChoices(choices);
        const quint32 mask = (1u << bits) - 1u;
        options.insert(group, static_cast<int>(packed & mask));
        packed >>= bits;
    }
    return options;
}

bool evaluateShowIf(const QString &expression, const QHash<QString, int> &values, bool *ok)
{
    if (expression.trimmed().isEmpty()) {
        if (ok) {
            *ok = true;
        }
        return true;
    }
    ExpressionParser parser(expression, values);
    return parser.evaluate(ok);
}

QString formatFirmwareVersion(quint32 version)
{
    const int major = static_cast<int>((version >> 16) & 0xFF);
    const int minor = static_cast<int>((version >> 8) & 0xFF);
    const int patch = static_cast<int>(version & 0xFF);
    const QString hex = QString::number(version, 16).rightJustified(8, QLatin1Char('0')).toUpper();
    return QStringLiteral("%1.%2.%3 (0x%4)").arg(major).arg(minor).arg(patch).arg(hex);
}

QString formatUptime(quint32 seconds)
{
    const quint32 days = seconds / 86400;
    const quint32 hours = (seconds % 86400) / 3600;
    const quint32 minutes = (seconds % 3600) / 60;
    const quint32 secs = seconds % 60;
    if (days > 0) {
        return QStringLiteral("%1d %2h %3m").arg(days).arg(hours).arg(minutes);
    }
    return QStringLiteral("%1:%2:%3")
        .arg(hours, 2, 10, QLatin1Char('0'))
        .arg(minutes, 2, 10, QLatin1Char('0'))
        .arg(secs, 2, 10, QLatin1Char('0'));
}

} // namespace UiCommon
