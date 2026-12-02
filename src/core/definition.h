// QQVia - native VIA-compatible keyboard configurator
// Copyright (C) 2026 QQVia contributors
// SPDX-License-Identifier: MIT

#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QPainterPath>
#include <QString>
#include <QVector>

enum class KeyColor { Alpha, Mod, Accent };

struct LayoutKey {
    double x = 0;
    double y = 0;
    double w = 1;
    double h = 1;
    double x2 = 0;
    double y2 = 0;
    double w2 = 0;
    double h2 = 0;
    double r = 0;
    double rx = 0;
    double ry = 0;
    bool decal = false;
    int row = -1;
    int col = -1;
    int group = -1;
    int option = 0;
    int encoder = -1;
    int led = -1;
    KeyColor color = KeyColor::Alpha;

    bool isMatrixKey() const { return row >= 0 && col >= 0; }
    bool isEncoder() const { return encoder >= 0; }

    // Shape in layout units, including compound (ISO/BAE) rectangles and rotation.
    QPainterPath path() const;
    QRectF bounds() const;
    QPointF center() const;
};

struct Layout {
    QVector<LayoutKey> keys;
    QMap<int, QMap<int, QVector<LayoutKey>>> optionKeys;
    double minX = 0;
    double minY = 0;
    double width = 0;
    double height = 0;

    // Keys visible for the selected option of each layout group.
    QVector<LayoutKey> visibleKeys(const QMap<int, int> &selected) const;
    int maxGroup() const;
};

struct Definition {
    QString path;
    QString name;
    QString error;
    quint16 vendorId = 0;
    quint16 productId = 0;
    int rows = 0;
    int cols = 0;
    bool valid = false;

    QJsonArray keymapKle;
    QJsonArray rawMenus;       // menus with built-in names expanded to objects
    QJsonArray customKeycodes; // [{name,title,shortName}, ...]
    QStringList keycodeModules;
    QStringList layoutLabelText;                // display text for layout controls
    QVector<QVector<QString>> layoutLabels;     // option labels, [0] is the control label
    Layout layout;

    static Definition fromFile(const QString &file, const QJsonObject &builtinMenus, QString *error = nullptr);
    static Definition fromJson(const QJsonObject &obj, const QString &source, const QJsonObject &builtinMenus,
                               QString *error = nullptr);

    QString customKeycodeName(int index) const;
    QStringList customKeycodeNames() const;
};

quint16 parseIdNumber(const QString &text, bool *ok = nullptr);

// Parses a VIA KLE array. Exposed for tests and the definition designer.
bool parseViaLayout(const QJsonArray &kle, Layout *out, QString *error = nullptr);

QJsonObject loadBuiltinMenus();
