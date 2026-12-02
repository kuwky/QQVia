// QQVia - native VIA-compatible keyboard configurator
// Copyright (C) 2026 QQVia contributors
// SPDX-License-Identifier: MIT

#include "definition.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonValue>
#include <QSet>
#include <QTransform>
#include <QtMath>
#include <algorithm>
#include <functional>

namespace {

// VIA uses the same KLE legend alignment table as kle-serial.
const int kAlignment[8][12] = {
    {0, 6, 2, 8, 9, 11, 3, 5, 1, 4, 7, 10},
    {1, 7, -1, -1, 9, 11, 4, -1, -1, -1, -1, 10},
    {3, -1, 5, -1, 9, 11, -1, -1, 4, -1, -1, 10},
    {4, -1, -1, -1, 9, 11, -1, -1, -1, -1, -1, 10},
    {0, 6, 2, 8, 10, -1, 3, 5, 1, 4, 7, -1},
    {1, 7, -1, -1, 10, -1, 4, -1, -1, -1, -1, -1},
    {3, -1, 5, -1, 10, -1, -1, -1, 4, -1, -1, -1},
    {4, -1, -1, -1, 10, -1, -1, -1, -1, -1, -1, -1},
};

QStringList normalizeLabels(const QString &text, int alignment)
{
    alignment = qBound(0, alignment, 7);
    const QStringList in = text.split(QLatin1Char('\n'));
    QStringList out(12);
    for (int i = 0; i < in.size() && i < 12; ++i) {
        const int dst = kAlignment[alignment][i];
        if (dst >= 0) {
            out[dst] = in.at(i).trimmed();
        }
    }
    return out;
}

bool parsePair(const QString &text, int *a, int *b)
{
    if (text.trimmed().isEmpty()) {
        return false;
    }
    const QString normalized = QString(text).replace(QChar(0xFF0C), QLatin1Char(','));
    const QStringList parts = normalized.split(QLatin1Char(','));
    if (parts.size() != 2) {
        return false;
    }
    bool ok1 = false;
    bool ok2 = false;
    const int x = parts.at(0).trimmed().toInt(&ok1);
    const int y = parts.at(1).trimmed().toInt(&ok2);
    if (!ok1 || !ok2) {
        return false;
    }
    *a = x;
    *b = y;
    return true;
}

QPointF pivotPoint(const LayoutKey &k)
{
    bool secondRect = k.y2 == 0 ? k.x > (k.x + k.x2) : k.y2 < 0;
    if (secondRect) {
        return QPointF(k.x + k.x2, k.y + k.y2);
    }
    return QPointF(k.x, k.y);
}

const LayoutKey *findPivot(const QVector<LayoutKey> &keys)
{
    if (keys.isEmpty()) {
        return nullptr;
    }
    const LayoutKey *best = &keys.first();
    for (const LayoutKey &k : keys) {
        if (k.y < best->y || (qFuzzyCompare(k.y + 1.0, best->y + 1.0) && k.x < best->x)) {
            best = &k;
        }
    }
    return best;
}

QVector<LayoutKey> normalizedOption(const QVector<LayoutKey> &keys, const QPointF &delta, const QPointF &origin,
                                    const QMap<QString, KeyColor> &colors)
{
    QVector<LayoutKey> out;
    out.reserve(keys.size());
    for (LayoutKey k : keys) {
        k.x -= delta.x() + origin.x();
        k.y -= delta.y() + origin.y();
        k.rx -= origin.x();
        k.ry -= origin.y();
        out.append(k);
    }
    Q_UNUSED(colors);
    return out;
}

} // namespace

quint16 parseIdNumber(const QString &text, bool *ok)
{
    QString s = text.trimmed();
    bool localOk = false;
    quint32 value = 0;
    if (s.startsWith(QLatin1String("0x"), Qt::CaseInsensitive)) {
        value = s.mid(2).toUInt(&localOk, 16);
    } else if (s.contains(QRegularExpression(QStringLiteral("[a-fA-F]")))) {
        value = s.toUInt(&localOk, 16);
    } else {
        value = s.toUInt(&localOk, 10);
    }
    if (ok) {
        *ok = localOk;
    }
    return static_cast<quint16>(value & 0xFFFF);
}

QPointF LayoutKey::center() const
{
    return path().boundingRect().center();
}

QRectF LayoutKey::bounds() const
{
    return path().boundingRect();
}

QPainterPath LayoutKey::path() const
{
    QPainterPath p;
    const qreal radius = 0.075;
    p.addRoundedRect(QRectF(x, y, w, h), radius, radius);
    if (w2 > 0.001 || h2 > 0.001) {
        p.addRoundedRect(QRectF(x + x2, y + y2, w2 > 0.001 ? w2 : w, h2 > 0.001 ? h2 : h), radius, radius);
    }
    if (!qFuzzyIsNull(r)) {
        QTransform t;
        t.translate(rx, ry);
        t.rotate(r);
        t.translate(-rx, -ry);
        p = t.map(p);
    }
    return p;
}

QVector<LayoutKey> Layout::visibleKeys(const QMap<int, int> &selected) const
{
    QVector<LayoutKey> out = keys;
    for (auto it = optionKeys.cbegin(); it != optionKeys.cend(); ++it) {
        const QMap<int, QVector<LayoutKey>> &options = it.value();
        int choice = selected.value(it.key(), 0);
        if (!options.contains(choice)) {
            choice = 0;
        }
        if (options.contains(choice)) {
            out += options.value(choice);
        }
    }
    return out;
}

int Layout::maxGroup() const
{
    int m = -1;
    for (auto it = optionKeys.cbegin(); it != optionKeys.cend(); ++it) {
        m = qMax(m, it.key());
    }
    return m;
}

bool parseViaLayout(const QJsonArray &kle, Layout *out, QString *error)
{
    // This follows the KLE serialization rules closely: cursor state persists
    // across rows, rows advance by exactly one unit, rotation clusters reset the
    // cursor to their origin, and only the key size is reset after each key.
    struct State {
        double x = 0;
        double y = 0;
        double rotationX = 0;
        double rotationY = 0;
        double w = 1;
        double h = 1;
        double r = 0;
        double rx = 0;
        double ry = 0;
        double x2 = 0;
        double y2 = 0;
        double w2 = 0;
        double h2 = 0;
        bool decal = false;
        QString color = QStringLiteral("#cccccc");
        QString textColor = QStringLiteral("#000000");
    };

    struct RawKey {
        LayoutKey key;
        QString colorKey;
    };

    QVector<RawKey> raw;
    QMap<QString, int> colorCounts;

    State current;
    QPointF cluster;
    int align = 4;

    for (const QJsonValue &rowValue : kle) {
        if (!rowValue.isArray()) {
            continue;
        }
        const QJsonArray row = rowValue.toArray();

        std::function<void(const QJsonValue &)> processValue;
        processValue = [&](const QJsonValue &value) {
            if (value.isArray()) {
                for (const QJsonValue &nested : value.toArray()) {
                    processValue(nested);
                }
                return;
            }
            if (value.isObject()) {
                const QJsonObject o = value.toObject();
                auto number = [&o](const char *name, double *target) {
                    const QJsonValue v = o.value(QLatin1String(name));
                    if (!v.isDouble()) {
                        return false;
                    }
                    *target = v.toDouble();
                    return true;
                };

                double origin = 0;
                if (number("rx", &origin)) {
                    cluster.setX(origin);
                    current.rotationX = origin;
                    current.rx = origin;
                    current.x = cluster.x();
                    current.y = cluster.y();
                }
                if (number("ry", &origin)) {
                    cluster.setY(origin);
                    current.rotationY = origin;
                    current.ry = origin;
                    current.x = cluster.x();
                    current.y = cluster.y();
                }

                double delta = 0;
                if (number("x", &delta)) {
                    current.x += delta;
                }
                if (number("y", &delta)) {
                    current.y += delta;
                }

                number("w", &current.w);
                number("h", &current.h);
                number("r", &current.r);
                number("x2", &current.x2);
                number("y2", &current.y2);
                number("w2", &current.w2);
                number("h2", &current.h2);

                const QJsonValue decal = o.value(QLatin1String("d"));
                if (decal.isBool()) {
                    current.decal = decal.toBool();
                }
                const QJsonValue alignment = o.value(QLatin1String("a"));
                if (alignment.isDouble()) {
                    align = alignment.toInt();
                }
                const QJsonValue color = o.value(QLatin1String("c"));
                if (color.isString()) {
                    current.color = color.toString();
                }
                const QJsonValue textColor = o.value(QLatin1String("t"));
                if (textColor.isString()) {
                    current.textColor = textColor.toString();
                }
                return;
            }
            if (!value.isString()) {
                return;
            }

            const QStringList labels = normalizeLabels(value.toString(), align);
            const QString rowColText = labels.value(0);
            const QString groupText = labels.value(8);
            const QString encoderText = labels.value(4);
            const QString ledText = labels.value(6);

            LayoutKey key;
            key.x = current.x;
            key.y = current.y;
            key.w = current.w;
            key.h = current.h;
            key.r = current.r;
            key.rx = current.rx;
            key.ry = current.ry;
            key.x2 = current.x2;
            key.y2 = current.y2;
            key.w2 = current.w2;
            key.h2 = current.h2;
            key.decal = current.decal;

            if (encoderText.startsWith(QLatin1Char('e'), Qt::CaseInsensitive)) {
                bool ok = false;
                const int idx = encoderText.mid(1).toInt(&ok);
                if (ok) {
                    key.encoder = idx;
                }
            }
            if (ledText.startsWith(QLatin1Char('l'), Qt::CaseInsensitive)) {
                bool ok = false;
                const int idx = ledText.mid(1).toInt(&ok);
                if (ok) {
                    key.led = idx;
                }
            }

            int group = -1;
            int option = 0;
            if (parsePair(groupText, &group, &option)) {
                key.group = group;
                key.option = option;
            }

            if (key.decal || (key.encoder >= 0 && rowColText.isEmpty())) {
                key.row = key.col = -1;
            } else {
                int r = -1;
                int c = -1;
                if (parsePair(rowColText, &r, &c)) {
                    key.row = r;
                    key.col = c;
                } else {
                    // Decorative legend without a matrix position.
                    key.row = key.col = -1;
                }
            }

            RawKey rk;
            rk.key = key;
            rk.colorKey = current.color + QLatin1Char(':') + current.textColor;
            colorCounts[rk.colorKey] += 1;
            raw.append(rk);

            current.x += current.w;
            current.w = 1;
            current.h = 1;
            current.x2 = current.y2 = current.w2 = current.h2 = 0;
            current.decal = false;
        };

        for (const QJsonValue &value : row) {
            processValue(value);
        }

        // Each KLE row is exactly one unit below the previous one.
        current.y += 1;
        current.x = current.rotationX;
    }

    if (raw.isEmpty()) {
        if (error) {
            *error = QStringLiteral("The definition has an empty keymap.");
        }
        return false;
    }

    QList<QPair<int, QString>> sortedColors;
    for (auto it = colorCounts.cbegin(); it != colorCounts.cend(); ++it) {
        sortedColors.append({it.value(), it.key()});
    }
    std::sort(sortedColors.begin(), sortedColors.end(), [](const auto &a, const auto &b) {
        if (a.first != b.first) {
            return a.first > b.first;
        }
        return a.second < b.second;
    });
    QMap<QString, KeyColor> colorMap;
    if (!sortedColors.isEmpty()) {
        colorMap[sortedColors.at(0).second] = KeyColor::Alpha;
    }
    if (sortedColors.size() > 1) {
        colorMap[sortedColors.at(1).second] = KeyColor::Mod;
    }
    if (sortedColors.size() > 2) {
        colorMap[sortedColors.at(2).second] = KeyColor::Accent;
    }

    QVector<LayoutKey> flat;
    flat.reserve(raw.size());
    for (RawKey &rk : raw) {
        rk.key.color = colorMap.value(rk.colorKey, KeyColor::Alpha);
        flat.append(rk.key);
    }

    QVector<LayoutKey> base;
    QMap<int, QMap<int, QVector<LayoutKey>>> groups;
    for (const LayoutKey &k : flat) {
        if (k.group >= 0) {
            groups[k.group][k.option].append(k);
        } else {
            base.append(k);
        }
    }

    // Compute the origin from the keys shown by default.
    QVector<LayoutKey> defaults;
    defaults.reserve(base.size());
    for (const LayoutKey &k : base) {
        if (!k.decal) {
            defaults.append(k);
        }
    }
    for (auto g = groups.cbegin(); g != groups.cend(); ++g) {
        if (g.value().contains(0)) {
            for (const LayoutKey &k : g.value().value(0)) {
                if (!k.decal) {
                    defaults.append(k);
                }
            }
        }
    }
    if (defaults.isEmpty()) {
        defaults = flat;
    }

    double minX = std::numeric_limits<double>::max();
    double minY = std::numeric_limits<double>::max();
    double maxX = std::numeric_limits<double>::lowest();
    double maxY = std::numeric_limits<double>::lowest();
    for (const LayoutKey &k : defaults) {
        const QRectF b = k.path().boundingRect();
        minX = qMin(minX, b.left());
        minY = qMin(minY, b.top());
        maxX = qMax(maxX, b.right());
        maxY = qMax(maxY, b.bottom());
    }

    Layout layout;
    layout.minX = minX;
    layout.minY = minY;
    layout.width = qMax(0.1, maxX - minX);
    layout.height = qMax(0.1, maxY - minY);

    for (LayoutKey k : base) {
        k.x -= minX;
        k.y -= minY;
        k.rx -= minX;
        k.ry -= minY;
        layout.keys.append(k);
    }

    for (auto g = groups.cbegin(); g != groups.cend(); ++g) {
        const QVector<LayoutKey> zero = g.value().value(0);
        const LayoutKey *zeroPivot = findPivot(zero);
        if (!zeroPivot) {
            for (auto o = g.value().cbegin(); o != g.value().cend(); ++o) {
                QVector<LayoutKey> keys;
                for (LayoutKey k : o.value()) {
                    k.x -= minX;
                    k.y -= minY;
                    k.rx -= minX;
                    k.ry -= minY;
                    keys.append(k);
                }
                layout.optionKeys[g.key()][o.key()] = keys;
            }
            continue;
        }
        const QPointF zp = pivotPoint(*zeroPivot);
        for (auto o = g.value().cbegin(); o != g.value().cend(); ++o) {
            const LayoutKey *p = findPivot(o.value());
            QPointF delta(0, 0);
            if (p) {
                const QPointF pp = pivotPoint(*p);
                delta = pp - zp;
            }
            layout.optionKeys[g.key()][o.key()] = normalizedOption(o.value(), delta, QPointF(minX, minY), colorMap);
        }
    }

    if (out) {
        *out = layout;
    }
    return true;
}

QJsonObject loadBuiltinMenus()
{
    Q_INIT_RESOURCE(qqvia);
    QFile f(QStringLiteral(":/data/menus.json"));
    if (!f.open(QIODevice::ReadOnly)) {
        return {};
    }
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    return doc.object();
}

Definition Definition::fromFile(const QString &file, const QJsonObject &builtinMenus, QString *error)
{
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error) {
            *error = QStringLiteral("Cannot open %1").arg(file);
        }
        return {};
    }
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError) {
        if (error) {
            *error = QStringLiteral("JSON error in %1: %2").arg(file, parseError.errorString());
        }
        return {};
    }
    return fromJson(doc.object(), file, builtinMenus, error);
}

Definition Definition::fromJson(const QJsonObject &obj, const QString &source, const QJsonObject &builtinMenus,
                               QString *error)
{
    Definition def;
    def.path = source;

    const QJsonValue nameValue = obj.value(QLatin1String("name"));
    if (nameValue.isString()) {
        def.name = nameValue.toString();
    } else if (nameValue.isObject()) {
        const QJsonObject n = nameValue.toObject();
        const QJsonArray options = n.value(QLatin1String("options")).toArray();
        def.name = options.isEmpty() ? QStringLiteral("Unnamed keyboard") : options.first().toString();
    } else {
        def.name = QStringLiteral("Unnamed keyboard");
    }

    bool okVid = false;
    bool okPid = false;
    def.vendorId = parseIdNumber(obj.value(QLatin1String("vendorId")).toVariant().toString(), &okVid);
    def.productId = parseIdNumber(obj.value(QLatin1String("productId")).toVariant().toString(), &okPid);
    const QJsonObject matrix = obj.value(QLatin1String("matrix")).toObject();
    def.rows = matrix.value(QLatin1String("rows")).toInt();
    def.cols = matrix.value(QLatin1String("cols")).toInt();
    if (!okVid || !okPid || def.rows <= 0 || def.cols <= 0) {
        def.error = QStringLiteral("Missing vendorId, productId or matrix dimensions.");
        if (error) {
            *error = def.error;
        }
        return def;
    }

    const QJsonObject layouts = obj.value(QLatin1String("layouts")).toObject();
    def.keymapKle = layouts.value(QLatin1String("keymap")).toArray();
    if (def.keymapKle.isEmpty()) {
        def.error = QStringLiteral("The definition has no layouts.keymap.");
        if (error) {
            *error = def.error;
        }
        return def;
    }

    const QJsonArray labels = layouts.value(QLatin1String("labels")).toArray();
    for (const QJsonValue &labelValue : labels) {
        QVector<QString> choices;
        if (labelValue.isString()) {
            choices.append(labelValue.toString());
            choices.append(QStringLiteral("Off"));
            choices.append(QStringLiteral("On"));
        } else if (labelValue.isArray()) {
            const QJsonArray arr = labelValue.toArray();
            for (const QJsonValue &v : arr) {
                choices.append(v.toString());
            }
        }
        if (!choices.isEmpty()) {
            def.layoutLabels.append(choices);
            def.layoutLabelText.append(choices.first());
        }
    }

    // Expand built-in menu names and map the legacy V2 "lighting" property.
    const QJsonArray menus = obj.value(QLatin1String("menus")).toArray();
    for (const QJsonValue &menuValue : menus) {
        if (menuValue.isString()) {
            const QString key = menuValue.toString();
            if (builtinMenus.contains(key)) {
                def.rawMenus.append(builtinMenus.value(key));
            }
        } else if (menuValue.isObject()) {
            def.rawMenus.append(menuValue);
        }
    }
    if (def.rawMenus.isEmpty()) {
        const QString lighting = obj.value(QLatin1String("lighting")).toString();
        if (!lighting.isEmpty() && lighting != QLatin1String("none") && builtinMenus.contains(lighting)) {
            def.rawMenus.append(builtinMenus.value(lighting));
        }
    }

    def.customKeycodes = obj.value(QLatin1String("customKeycodes")).toArray();
    const QJsonArray modules = obj.value(QLatin1String("keycodes")).toArray();
    for (const QJsonValue &v : modules) {
        if (v.isString()) {
            def.keycodeModules.append(v.toString());
        }
    }

    QString layoutError;
    if (!parseViaLayout(def.keymapKle, &def.layout, &layoutError)) {
        def.error = layoutError;
        if (error) {
            *error = layoutError;
        }
        return def;
    }

    def.valid = true;
    if (error) {
        error->clear();
    }
    return def;
}

QString Definition::customKeycodeName(int index) const
{
    if (index >= 0 && index < customKeycodes.size()) {
        const QJsonObject o = customKeycodes.at(index).toObject();
        const QString shortName = o.value(QLatin1String("shortName")).toString();
        if (!shortName.isEmpty()) {
            return shortName;
        }
        const QString name = o.value(QLatin1String("name")).toString();
        if (!name.isEmpty()) {
            return name;
        }
    }
    return QStringLiteral("CUSTOM(%1)").arg(index);
}

QStringList Definition::customKeycodeNames() const
{
    QStringList names;
    for (int i = 0; i < customKeycodes.size(); ++i) {
        names.append(customKeycodeName(i));
    }
    return names;
}
