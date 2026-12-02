// QQVia - native VIA-compatible keyboard configurator
// Copyright (C) 2026 QQVia contributors
// SPDX-License-Identifier: MIT

#pragma once

#include <QColor>
#include <QFont>
#include <QString>

class QApplication;

namespace Theme {

inline QColor background() { return QColor(QStringLiteral("#16161e")); }
inline QColor surface() { return QColor(QStringLiteral("#1f2335")); }
inline QColor surfaceAlt() { return QColor(QStringLiteral("#24283b")); }
inline QColor raised() { return QColor(QStringLiteral("#292e42")); }
inline QColor border() { return QColor(QStringLiteral("#2f334d")); }
inline QColor borderStrong() { return QColor(QStringLiteral("#3b4261")); }
inline QColor text() { return QColor(QStringLiteral("#c0caf5")); }
inline QColor textDim() { return QColor(QStringLiteral("#7a82a8")); }
inline QColor textFaint() { return QColor(QStringLiteral("#565f89")); }
inline QColor accent() { return QColor(QStringLiteral("#7aa2f7")); }
inline QColor accentSoft() { return QColor(QStringLiteral("#364a82")); }
inline QColor purple() { return QColor(QStringLiteral("#bb9af7")); }
inline QColor green() { return QColor(QStringLiteral("#9ece6a")); }
inline QColor yellow() { return QColor(QStringLiteral("#e0af68")); }
inline QColor red() { return QColor(QStringLiteral("#f7768e")); }
inline QColor cyan() { return QColor(QStringLiteral("#7dcfff")); }

QFont uiFont(int pointSize = 10, bool bold = false);
QFont monoFont(int pointSize = 10, bool bold = false);

// True when QQVia is following the system Qt style and palette instead of the
// built-in dark theme.
bool systemTheme();
void setSystemTheme(bool enabled);

void apply(QApplication *app);
QString styleSheet();

} // namespace Theme
