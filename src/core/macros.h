// QQVia - native VIA-compatible keyboard configurator
// Copyright (C) 2026 QQVia contributors
// SPDX-License-Identifier: MIT

#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QVector>

enum class MacroActionType { Tap, Down, Up, Delay, Text };

struct MacroAction {
    MacroActionType type = MacroActionType::Tap;
    QString keycode; // KC_* for key actions
    int delay = 0;
    QString text;
};

using MacroSequence = QVector<MacroAction>;
using MacroList = QVector<MacroSequence>;

class KeycodeDatabase;

namespace Macros {

// Parses the VIA macro expression syntax:
//   {KC_A}        tap
//   {+KC_LCTL}    key down
//   {-KC_LCTL}    key up
//   {KC_LCTL,KC_C} chord
//   {100}         delay in milliseconds (protocol >= 11)
//   literal text  typed as a character stream
//   \{ and \}     literal braces
bool parseExpression(const QString &expression, MacroSequence *sequence, QString *error = nullptr);

QString toExpression(const MacroSequence &sequence);

// Converts a sequence to the byte format used by the VIA macro buffer.
QByteArray toBytes(const MacroSequence &sequence, int protocol, const KeycodeDatabase &db);

// Parses a complete macro buffer (one NUL terminated sequence per macro).
MacroList parseBuffer(const QByteArray &buffer, int protocol, int macroCount, const KeycodeDatabase &db);

QByteArray toBuffer(const MacroList &macros, int protocol, const KeycodeDatabase &db);

bool validateExpression(const QString &expression, QString *error = nullptr);

// Renders a sequence for the macro list preview.
QString preview(const MacroSequence &sequence, int maxLength = 80);

} // namespace Macros
