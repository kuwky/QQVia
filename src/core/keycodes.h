// QQVia - native VIA-compatible keyboard configurator
// Copyright (C) 2026 QQVia contributors
// SPDX-License-Identifier: MIT

#pragma once

#include <QHash>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QVector>

struct KeycodeItem {
    QString name;
    QString code;
    QString title;
    QString keys;
};

struct KeycodeGroup {
    QString id;
    QString label;
    QVector<KeycodeItem> items;
};

// QMK keycode constants used by the VIA advanced keycode notation.
struct QuantumRanges {
    quint16 mods = 0x0100;
    quint16 modsMax = 0x1fff;
    quint16 modTap = 0x6000;
    quint16 modTapMax = 0x7fff;
    quint16 layerTap = 0x4000;
    quint16 layerTapMax = 0x4fff;
    quint16 layerMod = 0x5900;
    quint16 layerModMax = 0x59ff;
    quint16 to = 0x5010;
    quint16 toMax = 0x501f;
    quint16 momentary = 0x5100;
    quint16 momentaryMax = 0x511f;
    quint16 defLayer = 0x5200;
    quint16 defLayerMax = 0x521f;
    quint16 toggleLayer = 0x5300;
    quint16 toggleLayerMax = 0x531f;
    quint16 oneShotLayer = 0x5400;
    quint16 oneShotLayerMax = 0x541f;
    quint16 oneShotMod = 0x5500;
    quint16 oneShotModMax = 0x55ff;
    quint16 layerTapToggle = 0x5800;
    quint16 layerTapToggleMax = 0x581f;
    quint16 layerModMask = 0x0f;
    quint16 macro = 0x5f12;
    quint16 macroMax = 0x5f21;
    quint16 custom = 0x5f80;
    quint16 customMax = 0x5f8f;
};

class KeycodeDatabase
{
public:
    static KeycodeDatabase &instance();

    void load();

    // Protocol v13 selects the v13 map; older protocols select their map.
    QString mapNameForProtocol(int protocol) const;
    const QMap<QString, quint16> &mapForProtocol(int protocol) const;
    const QHash<quint16, QString> &reverseMapForProtocol(int protocol) const;
    const QuantumRanges &rangesForProtocol(int protocol) const;

    quint16 valueFor(const QString &code, int protocol) const;
    QString codeFor(quint16 value, int protocol) const;

    const QVector<KeycodeGroup> &groups() const { return m_groups; }
    const KeycodeItem *itemForCode(const QString &code) const;
    const KeycodeItem *itemForValue(quint16 value, int protocol) const;

    // Parses KC_A as well as MT(MOD_LCTL, KC_A), MO(1), LM(2, MOD_LSFT),
    // LCTL(KC_C), CUSTOM(1) and MACRO(2).
    bool parseExpression(const QString &expression, int protocol, quint16 *value) const;

    // Returns a VIA-style expression for an advanced keycode, or an empty
    // string when the value is not an advanced keycode.
    QString advancedExpression(quint16 value, int protocol) const;

    // Full label, including advanced expressions and custom names.
    QString label(quint16 value, int protocol, const QStringList &customNames = {},
                  const QStringList &macroNames = {}) const;

    // Display label for a keycode code (e.g. KC_ESC -> Esc).
    QString codeLabel(const QString &code) const;
    QString codeShortLabel(const QString &code) const;

    static QString modifierMaskName(quint16 mask);

    bool isLoaded() const { return m_loaded; }

private:
    KeycodeDatabase() = default;

    void buildReverse(const QString &mapName);

    bool m_loaded = false;
    QVector<KeycodeGroup> m_groups;
    QHash<QString, KeycodeItem> m_itemsByCode;
    QMap<QString, QMap<QString, quint16>> m_maps;
    QHash<QString, QHash<quint16, QString>> m_reverse;
    QHash<QString, QuantumRanges> m_ranges;
};
