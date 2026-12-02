// QQVia - native VIA-compatible keyboard configurator
// Copyright (C) 2026 QQVia contributors
// SPDX-License-Identifier: MIT

#pragma once

#include "core/definition.h"

#include <QHash>
#include <QMap>
#include <QString>

namespace UiCommon {

// Number of selectable choices for a layout group (labels[0] is the group
// title, labels[1..] are the choices).
int layoutChoiceCount(const Definition &definition, int group);
int layoutGroupCount(const Definition &definition);

// VIA packs each group choice into the smallest possible number of bits.
quint32 packLayoutOptions(const Definition &definition, const QMap<int, int> &options);
QMap<int, int> unpackLayoutOptions(const Definition &definition, quint32 packed);

// Minimal evaluator for VIA menu showIf expressions. Supports {id} references,
// integer literals, parentheses, !, &&, ||, ==, !=, <, <=, > and >=.
bool evaluateShowIf(const QString &expression, const QHash<QString, int> &values,
                    bool *ok = nullptr);

QString formatFirmwareVersion(quint32 version);
QString formatUptime(quint32 seconds);

} // namespace UiCommon
