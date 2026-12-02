// QQVia - native VIA-compatible keyboard configurator
// Copyright (C) 2026 QQVia contributors
// SPDX-License-Identifier: MIT

#include "keycodes.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QtMath>

namespace {

struct ModToken {
    const char *name;
    quint16 value;
};

// Values from QMK quantum/quantum_keycodes.h. The order defines how nested
// modifier expressions are rendered.
const ModToken kModifiers[] = {
    {"LCTL", 0x0100}, {"C", 0x0100},      {"LSFT", 0x0200}, {"S", 0x0200},
    {"LALT", 0x0400}, {"A", 0x0400},      {"LGUI", 0x0800}, {"G", 0x0800},
    {"LCMD", 0x0800}, {"LWIN", 0x0800},   {"RCTL", 0x1100}, {"RSFT", 0x1200},
    {"ALGR", 0x1400}, {"RALT", 0x1400},   {"RCMD", 0x1800}, {"RWIN", 0x1800},
    {"RGUI", 0x1800}, {"SCMD", 0x0A00},   {"SWIN", 0x0A00}, {"SGUI", 0x0A00},
    {"LSG", 0x0A00},  {"LAG", 0x0C00},    {"RSG", 0x1A00},  {"RAG", 0x1C00},
    {"LCA", 0x0500},  {"LSA", 0x0600},    {"SAGR", 0x1600}, {"RSA", 0x1600},
    {"RCS", 0x1300},  {"LCAG", 0x0D00},   {"MEH", 0x0700},  {"HYPR", 0x0F00},
};

struct ModMask {
    const char *name;
    quint16 value;
};

const ModMask kModMasks[] = {
    {"MOD_LCTL", 0x0001}, {"MOD_LSFT", 0x0002}, {"MOD_LALT", 0x0004}, {"MOD_LGUI", 0x0008},
    {"MOD_RCTL", 0x0011}, {"MOD_RSFT", 0x0012}, {"MOD_RALT", 0x0014}, {"MOD_RGUI", 0x0018},
    {"MOD_HYPR", 0x000f}, {"MOD_MEH", 0x0007},
};

const char *const kTopLevelNames[] = {"MT", "LT", "LM", "TO", "MO", "DF", "TG", "OSL", "OSM", "TT",
                                      "CUSTOM", "MACRO"};

QString cleanToken(const QString &token)
{
    QString t = token.trimmed().toUpper();
    t.remove(QLatin1Char(' '));
    return t;
}

bool modifierValue(const QString &token, quint16 *value)
{
    const QString t = cleanToken(token);
    for (const ModToken &m : kModifiers) {
        if (t == QLatin1String(m.name)) {
            *value = m.value;
            return true;
        }
    }
    return false;
}

bool modifierMask(const QString &text, quint16 *mask)
{
    quint16 out = 0;
    const QStringList parts = cleanToken(text).split(QLatin1Char('|'));
    for (const QString &part : parts) {
        if (part.isEmpty()) {
            return false;
        }
        bool found = false;
        for (const ModMask &m : kModMasks) {
            if (part == QLatin1String(m.name)) {
                out |= m.value;
                found = true;
                break;
            }
        }
        if (!found) {
            return false;
        }
    }
    *mask = out;
    return out != 0;
}

QString maskToString(quint16 mask)
{
    QStringList parts;
    for (const ModMask &m : kModMasks) {
        if (m.value == 0x000f || m.value == 0x0007) {
            continue;
        }
        if ((mask & m.value) == m.value) {
            parts.append(QLatin1String(m.name));
        }
    }
    if (parts.isEmpty()) {
        return QString::number(mask);
    }
    return parts.join(QStringLiteral(" | "));
}

} // namespace

KeycodeDatabase &KeycodeDatabase::instance()
{
    static KeycodeDatabase db;
    db.load();
    return db;
}

void KeycodeDatabase::load()
{
    if (m_loaded) {
        return;
    }
    Q_INIT_RESOURCE(qqvia);
    QFile file(QStringLiteral(":/data/keycodes.json"));
    if (!file.open(QIODevice::ReadOnly)) {
        return;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    const QJsonObject root = doc.object();

    const QJsonObject maps = root.value(QLatin1String("maps")).toObject();
    for (auto it = maps.begin(); it != maps.end(); ++it) {
        QMap<QString, quint16> map;
        const QJsonObject obj = it.value().toObject();
        for (auto v = obj.begin(); v != obj.end(); ++v) {
            if (v.value().isDouble()) {
                map.insert(v.key(), static_cast<quint16>(v.value().toInt()));
            }
        }
        m_maps.insert(it.key(), map);
    }

    for (const QJsonValue &groupValue : root.value(QLatin1String("groups")).toArray()) {
        const QJsonObject go = groupValue.toObject();
        KeycodeGroup group;
        group.id = go.value(QLatin1String("id")).toString();
        group.label = go.value(QLatin1String("label")).toString();
        for (const QJsonValue &itemValue : go.value(QLatin1String("keycodes")).toArray()) {
            const QJsonObject io = itemValue.toObject();
            KeycodeItem item;
            item.name = io.value(QLatin1String("name")).toString();
            item.code = io.value(QLatin1String("code")).toString();
            item.title = io.value(QLatin1String("title")).toString();
            item.keys = io.value(QLatin1String("keys")).toString();
            if (item.code.isEmpty()) {
                continue;
            }
            if (!m_itemsByCode.contains(item.code)) {
                m_itemsByCode.insert(item.code, item);
            }
            group.items.append(item);
        }
        if (!group.items.isEmpty()) {
            m_groups.append(group);
        }
    }

    for (const QString &name : m_maps.keys()) {
        buildReverse(name);
    }
    m_loaded = true;
}

void KeycodeDatabase::buildReverse(const QString &mapName)
{
    const QMap<QString, quint16> &map = m_maps[mapName];
    QHash<quint16, QString> reverse;
    for (auto it = map.begin(); it != map.end(); ++it) {
        if (it.key().startsWith(QLatin1Char('_'))) {
            continue;
        }
        // Prefer the first short code for a value, but keep aliases usable
        // through the forward map.
        if (!reverse.contains(it.value())) {
            reverse.insert(it.value(), it.key());
        }
    }
    m_reverse.insert(mapName, reverse);

    QuantumRanges r;
    auto read = [&map](const char *key, quint16 fallback) {
        return map.value(QLatin1String(key), fallback);
    };
    r.mods = read("_QK_MODS", r.mods);
    r.modsMax = read("_QK_MODS_MAX", r.modsMax);
    r.modTap = read("_QK_MOD_TAP", r.modTap);
    r.modTapMax = read("_QK_MOD_TAP_MAX", r.modTapMax);
    r.layerTap = read("_QK_LAYER_TAP", r.layerTap);
    r.layerTapMax = read("_QK_LAYER_TAP_MAX", r.layerTapMax);
    r.layerMod = read("_QK_LAYER_MOD", r.layerMod);
    r.layerModMax = read("_QK_LAYER_MOD_MAX", r.layerModMax);
    r.to = read("_QK_TO", r.to);
    r.toMax = read("_QK_TO_MAX", r.toMax);
    r.momentary = read("_QK_MOMENTARY", r.momentary);
    r.momentaryMax = read("_QK_MOMENTARY_MAX", r.momentaryMax);
    r.defLayer = read("_QK_DEF_LAYER", r.defLayer);
    r.defLayerMax = read("_QK_DEF_LAYER_MAX", r.defLayerMax);
    r.toggleLayer = read("_QK_TOGGLE_LAYER", r.toggleLayer);
    r.toggleLayerMax = read("_QK_TOGGLE_LAYER_MAX", r.toggleLayerMax);
    r.oneShotLayer = read("_QK_ONE_SHOT_LAYER", r.oneShotLayer);
    r.oneShotLayerMax = read("_QK_ONE_SHOT_LAYER_MAX", r.oneShotLayerMax);
    r.oneShotMod = read("_QK_ONE_SHOT_MOD", r.oneShotMod);
    r.oneShotModMax = read("_QK_ONE_SHOT_MOD_MAX", r.oneShotModMax);
    r.layerTapToggle = read("_QK_LAYER_TAP_TOGGLE", r.layerTapToggle);
    r.layerTapToggleMax = read("_QK_LAYER_TAP_TOGGLE_MAX", r.layerTapToggleMax);
    r.layerModMask = read("_QK_LAYER_MOD_MASK", r.layerModMask);
    r.macro = read("_QK_MACRO", r.macro);
    r.macroMax = read("_QK_MACRO_MAX", r.macroMax);
    r.custom = read("_QK_KB", r.custom);
    r.customMax = read("_QK_KB_MAX", r.customMax);
    m_ranges.insert(mapName, r);
}

QString KeycodeDatabase::mapNameForProtocol(int protocol) const
{
    if (protocol >= 13) {
        return QStringLiteral("v13");
    }
    if (protocol == 12) {
        return QStringLiteral("v12");
    }
    if (protocol == 11) {
        return QStringLiteral("v11");
    }
    if (protocol == 10) {
        return QStringLiteral("v10");
    }
    return QStringLiteral("default");
}

const QMap<QString, quint16> &KeycodeDatabase::mapForProtocol(int protocol) const
{
    static const QMap<QString, quint16> empty;
    const auto it = m_maps.constFind(mapNameForProtocol(protocol));
    return it == m_maps.cend() ? empty : it.value();
}

const QHash<quint16, QString> &KeycodeDatabase::reverseMapForProtocol(int protocol) const
{
    static const QHash<quint16, QString> empty;
    const auto it = m_reverse.constFind(mapNameForProtocol(protocol));
    return it == m_reverse.cend() ? empty : it.value();
}

const QuantumRanges &KeycodeDatabase::rangesForProtocol(int protocol) const
{
    static const QuantumRanges fallback;
    const auto it = m_ranges.constFind(mapNameForProtocol(protocol));
    return it == m_ranges.cend() ? fallback : it.value();
}

quint16 KeycodeDatabase::valueFor(const QString &code, int protocol) const
{
    const QString c = code.trimmed().toUpper();
    return mapForProtocol(protocol).value(c, 0);
}

QString KeycodeDatabase::codeFor(quint16 value, int protocol) const
{
    return reverseMapForProtocol(protocol).value(value);
}

const KeycodeItem *KeycodeDatabase::itemForCode(const QString &code) const
{
    auto it = m_itemsByCode.constFind(code);
    return it == m_itemsByCode.cend() ? nullptr : &it.value();
}

const KeycodeItem *KeycodeDatabase::itemForValue(quint16 value, int protocol) const
{
    const QString code = codeFor(value, protocol);
    if (code.isEmpty()) {
        return nullptr;
    }
    return itemForCode(code);
}

bool KeycodeDatabase::parseExpression(const QString &expression, int protocol, quint16 *value) const
{
    const QString trimmed = expression.trimmed();
    if (trimmed.isEmpty()) {
        return false;
    }
    const QMap<QString, quint16> &map = mapForProtocol(protocol);
    auto direct = map.constFind(trimmed.toUpper());
    if (direct != map.cend()) {
        *value = direct.value();
        return true;
    }

    const QString upper = trimmed.toUpper();
    const int open = upper.indexOf(QLatin1Char('('));
    if (open < 0) {
        return false;
    }
    const int close = upper.lastIndexOf(QLatin1Char(')'));
    if (close <= open) {
        return false;
    }
    const QString head = cleanToken(upper.left(open));
    const QString inner = upper.mid(open + 1, close - open - 1).trimmed();
    const QuantumRanges &r = rangesForProtocol(protocol);

    auto parseInt = [](const QString &text, int *out) {
        bool ok = false;
        const int n = text.trimmed().toInt(&ok);
        if (ok) {
            *out = n;
        }
        return ok;
    };
    auto splitParams = [&inner]() {
        return inner.split(QLatin1Char(','), Qt::KeepEmptyParts);
    };

    if (head == QLatin1String("MO") || head == QLatin1String("DF") || head == QLatin1String("TG") ||
        head == QLatin1String("OSL") || head == QLatin1String("TT") || head == QLatin1String("TO")) {
        int layer = 0;
        if (!parseInt(inner, &layer) || layer < 0) {
            return false;
        }
        quint16 base = 0;
        if (head == QLatin1String("MO")) {
            base = r.momentary;
        } else if (head == QLatin1String("DF")) {
            base = r.defLayer;
        } else if (head == QLatin1String("TG")) {
            base = r.toggleLayer;
        } else if (head == QLatin1String("OSL")) {
            base = r.oneShotLayer;
        } else if (head == QLatin1String("TT")) {
            base = r.layerTapToggle;
        } else {
            base = r.to;
        }
        *value = base | static_cast<quint16>(layer & 0xff);
        return true;
    }
    if (head == QLatin1String("OSM")) {
        quint16 mods = 0;
        if (!modifierMask(inner, &mods)) {
            return false;
        }
        *value = r.oneShotMod | (mods & 0xff);
        return true;
    }
    if (head == QLatin1String("LM")) {
        const QStringList parts = splitParams();
        if (parts.size() != 2) {
            return false;
        }
        int layer = 0;
        quint16 mods = 0;
        if (!parseInt(parts.at(0), &layer) || layer < 0 || !modifierMask(parts.at(1), &mods)) {
            return false;
        }
        int shift = 0;
        quint16 mask = r.layerModMask;
        while ((mask >> shift) > 1) {
            ++shift;
        }
        *value = r.layerMod | (static_cast<quint16>(layer & 0xf) << shift) | (mods & mask);
        return true;
    }
    if (head == QLatin1String("LT") || head == QLatin1String("MT")) {
        const QStringList parts = splitParams();
        if (parts.size() != 2) {
            return false;
        }
        quint16 keycode = 0;
        if (!parseExpression(parts.at(1), protocol, &keycode)) {
            return false;
        }
        if (head == QLatin1String("LT")) {
            int layer = 0;
            if (!parseInt(parts.at(0), &layer) || layer < 0) {
                return false;
            }
            *value = r.layerTap | (static_cast<quint16>(layer & 0xf) << 8) | (keycode & 0xff);
        } else {
            quint16 mods = 0;
            if (!modifierMask(parts.at(0), &mods)) {
                return false;
            }
            *value = r.modTap | ((mods & 0x1f) << 8) | (keycode & 0xff);
        }
        return true;
    }
    if (head == QLatin1String("CUSTOM") || head == QLatin1String("MACRO")) {
        int index = 0;
        if (!parseInt(inner, &index) || index < 0) {
            return false;
        }
        if (head == QLatin1String("CUSTOM")) {
            if (r.customMax < r.custom || r.custom + index > r.customMax) {
                return false;
            }
            *value = r.custom + static_cast<quint16>(index);
        } else {
            if (r.macroMax < r.macro || r.macro + index > r.macroMax) {
                return false;
            }
            *value = r.macro + static_cast<quint16>(index);
        }
        return true;
    }

    quint16 mod = 0;
    if (!modifierValue(head, &mod)) {
        return false;
    }
    quint16 innerValue = 0;
    if (!parseExpression(inner, protocol, &innerValue)) {
        return false;
    }
    *value = mod | innerValue;
    return true;
}

QString KeycodeDatabase::modifierMaskName(quint16 mask)
{
    return maskToString(mask);
}

QString KeycodeDatabase::advancedExpression(quint16 value, int protocol) const
{
    const QuantumRanges &r = rangesForProtocol(protocol);
    const QHash<quint16, QString> &reverse = reverseMapForProtocol(protocol);

    struct Range {
        quint16 lo;
        quint16 hi;
        QString name;
    };
    const QVector<Range> ranges = {
        {r.mods, r.modsMax, QStringLiteral("MODS")},
        {r.modTap, r.modTapMax, QStringLiteral("MT")},
        {r.layerTap, r.layerTapMax, QStringLiteral("LT")},
        {r.layerMod, r.layerModMax, QStringLiteral("LM")},
        {r.to, r.toMax, QStringLiteral("TO")},
        {r.momentary, r.momentaryMax, QStringLiteral("MO")},
        {r.defLayer, r.defLayerMax, QStringLiteral("DF")},
        {r.toggleLayer, r.toggleLayerMax, QStringLiteral("TG")},
        {r.oneShotLayer, r.oneShotLayerMax, QStringLiteral("OSL")},
        {r.oneShotMod, r.oneShotModMax, QStringLiteral("OSM")},
        {r.layerTapToggle, r.layerTapToggleMax, QStringLiteral("TT")},
        {r.custom, r.customMax, QStringLiteral("CUSTOM")},
        {r.macro, r.macroMax, QStringLiteral("MACRO")},
    };

    QString rangeName;
    quint16 rangeLow = 0;
    for (const Range &range : ranges) {
        if (range.hi >= range.lo && value >= range.lo && value <= range.hi) {
            rangeName = range.name;
            rangeLow = range.lo;
        }
    }
    if (rangeName.isEmpty()) {
        return {};
    }

    const quint16 remainder = value - rangeLow;
    auto keycodeName = [&reverse](quint16 v) {
        const QString code = reverse.value(v);
        return code.isEmpty() ? QStringLiteral("KC_NO") : code;
    };

    if (rangeName == QLatin1String("MODS")) {
        const QString contained = keycodeName(value & 0x00ff);
        const quint16 modValue = value & 0x1f00;

        // Prefer a compact well known combination such as HYPR or MEH.
        static const ModToken combos[] = {
            {"HYPR", 0x0f00}, {"MEH", 0x0700}, {"LCAG", 0x0d00}, {"LAG", 0x0c00},
            {"LCA", 0x0500},  {"LSA", 0x0600}, {"SAGR", 0x1600}, {"RCS", 0x1300},
            {"RSG", 0x1a00},  {"RAG", 0x1c00}, {"SGUI", 0x0a00},
        };
        for (const ModToken &m : combos) {
            if (modValue == m.value) {
                return QStringLiteral("%1(%2)").arg(QLatin1String(m.name), contained);
            }
        }

        struct Simple {
            const char *name;
            quint16 value;
        };
        static const Simple mods[] = {
            {"LCTL", 0x0100}, {"LSFT", 0x0200}, {"LALT", 0x0400}, {"LGUI", 0x0800},
            {"RCTL", 0x1100}, {"RSFT", 0x1200}, {"RALT", 0x1400}, {"RGUI", 0x1800},
        };
        QStringList names;
        for (const Simple &m : mods) {
            if ((modValue & m.value) == m.value) {
                names.append(QLatin1String(m.name));
            }
        }
        if (names.isEmpty()) {
            return QStringLiteral("KC_NO");
        }
        QString out = names.first();
        for (int i = 1; i < names.size(); ++i) {
            out += QLatin1Char('(') + names.at(i);
        }
        out += QLatin1Char('(') + contained;
        out += QString(QLatin1Char(')')).repeated(names.size());
        return out;
    }

    if (rangeName == QLatin1String("MT")) {
        const quint16 mods = (remainder >> 8) & 0x1f;
        return QStringLiteral("MT(%1, %2)").arg(maskToString(mods), keycodeName(remainder & 0xff));
    }
    if (rangeName == QLatin1String("LT")) {
        const int layer = remainder >> 8;
        return QStringLiteral("LT(%1, %2)").arg(layer).arg(keycodeName(remainder & 0xff));
    }
    if (rangeName == QLatin1String("LM")) {
        int shift = 0;
        quint16 mask = r.layerModMask;
        while ((mask >> shift) > 1) {
            ++shift;
        }
        const int layer = remainder >> shift;
        const quint16 mods = remainder & mask;
        return QStringLiteral("LM(%1, %2)").arg(layer).arg(maskToString(mods));
    }
    if (rangeName == QLatin1String("OSM")) {
        return QStringLiteral("OSM(%1)").arg(maskToString(remainder & 0xff));
    }
    if (rangeName == QLatin1String("CUSTOM") || rangeName == QLatin1String("MACRO")) {
        return QStringLiteral("%1(%2)").arg(rangeName).arg(remainder);
    }
    return QStringLiteral("%1(%2)").arg(rangeName).arg(remainder);
}

QString KeycodeDatabase::label(quint16 value, int protocol, const QStringList &customNames,
                               const QStringList &macroNames) const
{
    const QuantumRanges &r = rangesForProtocol(protocol);
    if (r.customMax >= r.custom && value >= r.custom && value <= r.customMax) {
        const int index = value - r.custom;
        if (index < customNames.size() && !customNames.at(index).isEmpty()) {
            return customNames.at(index);
        }
        return QStringLiteral("USER(%1)").arg(index);
    }
    if (r.macroMax >= r.macro && value >= r.macro && value <= r.macroMax) {
        const int index = value - r.macro;
        if (index < macroNames.size() && !macroNames.at(index).isEmpty()) {
            return QStringLiteral("M%1").arg(index);
        }
        return QStringLiteral("MACRO(%1)").arg(index);
    }

    if (const KeycodeItem *item = itemForValue(value, protocol)) {
        if (!item->name.isEmpty()) {
            return item->name;
        }
        if (!item->title.isEmpty()) {
            return item->title;
        }
        return item->code;
    }
    const QString adv = advancedExpression(value, protocol);
    if (!adv.isEmpty()) {
        return adv;
    }
    return QStringLiteral("0x%1").arg(value, 4, 16, QLatin1Char('0')).toUpper();
}

QString KeycodeDatabase::codeLabel(const QString &code) const
{
    if (const KeycodeItem *item = itemForCode(code)) {
        if (!item->name.isEmpty()) {
            return item->name;
        }
        if (!item->title.isEmpty()) {
            return item->title;
        }
    }
    return code;
}

QString KeycodeDatabase::codeShortLabel(const QString &code) const
{
    if (const KeycodeItem *item = itemForCode(code)) {
        if (!item->keys.isEmpty()) {
            return item->keys;
        }
        if (!item->name.isEmpty()) {
            return item->name;
        }
    }
    return code;
}
