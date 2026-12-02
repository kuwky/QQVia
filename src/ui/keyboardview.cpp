// QQVia - native VIA-compatible keyboard configurator
// Copyright (C) 2026 QQVia contributors
// SPDX-License-Identifier: MIT

#include "keyboardview.h"

#include "core/keycodes.h"
#include "theme.h"

#include <QFontMetricsF>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QToolTip>
#include <QtMath>

namespace {

constexpr int kPressedStride = 1000;

// Leave a hairline of the card background between adjacent keycaps so they do
// not visually merge when both the key fill and the border use similar colors.
constexpr qreal kKeyGap = 0.6;

QPainterPath insetKeyPath(const QPainterPath &path, qreal gap)
{
    const QRectF bounds = path.boundingRect();
    if (bounds.width() <= gap * 4.0 || bounds.height() <= gap * 4.0) {
        return path;
    }
    QTransform shrink;
    shrink.translate(bounds.center().x(), bounds.center().y());
    shrink.scale((bounds.width() - 2.0 * gap) / bounds.width(),
                 (bounds.height() - 2.0 * gap) / bounds.height());
    shrink.translate(-bounds.center().x(), -bounds.center().y());
    return shrink.map(path);
}

QColor blend(const QColor &a, const QColor &b, qreal amount)
{
    return QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * amount,
                            a.greenF() + (b.greenF() - a.greenF()) * amount,
                            a.blueF() + (b.blueF() - a.blueF()) * amount,
                            a.alphaF() + (b.alphaF() - a.alphaF()) * amount);
}

QColor alphaFill() { return QColor(QStringLiteral("#262a3c")); }
QColor modFill() { return QColor(QStringLiteral("#2f3550")); }
QColor accentFill() { return QColor(QStringLiteral("#33406b")); }
QColor alphaBorder() { return QColor(QStringLiteral("#343a55")); }
QColor modBorder() { return QColor(QStringLiteral("#414a6b")); }
QColor accentBorder() { return QColor(QStringLiteral("#586a9e")); }

} // namespace

KeyboardView::KeyboardView(QWidget *parent)
    : QWidget(parent)
{
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setMinimumSize(320, 120);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

void KeyboardView::setDefinition(const Definition &definition)
{
    m_definition = definition;
    rebuild();
    update();
}

void KeyboardView::setLayerData(const QVector<quint16> &keys, int layer, int protocol)
{
    m_keys = keys;
    m_layer = layer;
    m_protocol = protocol;
    update();
}

void KeyboardView::setOptions(const QMap<int, int> &options)
{
    if (m_options == options) {
        return;
    }
    m_options = options;
    rebuild();
    update();
}

void KeyboardView::setNames(const QStringList &customNames, const QStringList &macroNames)
{
    m_customNames = customNames;
    m_macroNames = macroNames;
    update();
}

void KeyboardView::setEncoderValues(const QMap<int, QPair<quint16, quint16>> &encoders)
{
    m_encoders = encoders;
    update();
}

void KeyboardView::setTesterMode(bool enabled)
{
    m_testerMode = enabled;
    m_pressed.clear();
    m_latched.clear();
    update();
}

void KeyboardView::setPressedCells(const QSet<int> &cells)
{
    bool changed = m_pressed != cells;
    m_pressed = cells;
    if (m_testerMode) {
        const int before = m_latched.size();
        m_latched.unite(cells);
        changed = changed || m_latched.size() != before;
    }
    if (changed) {
        update();
    }
}

void KeyboardView::clearPressedCells()
{
    if (m_pressed.isEmpty() && m_latched.isEmpty()) {
        return;
    }
    m_pressed.clear();
    m_latched.clear();
    update();
}

void KeyboardView::rebuild()
{
    m_visible = m_definition.layout.visibleKeys(m_options);
    m_navIndex = -1;
    if (m_hasSelection && m_selectedEncoder < 0) {
        m_navIndex = indexOfMatrixKey(m_selectedRow, m_selectedCol);
    } else if (m_hasSelection) {
        m_navIndex = indexOfEncoder(m_selectedEncoder);
    }
}

QTransform KeyboardView::layoutTransform() const
{
    QRectF area = rect().adjusted(14, 12, -14, -12);
    const double width = qMax(0.1, m_definition.layout.width);
    const double height = qMax(0.1, m_definition.layout.height);
    if (area.width() <= 10 || area.height() <= 10) {
        return {};
    }
    const double scale = qMin(area.width() / width, area.height() / height);
    const double drawnW = width * scale;
    const double drawnH = height * scale;
    const double ox = area.left() + (area.width() - drawnW) / 2.0;
    const double oy = area.top() + (area.height() - drawnH) / 2.0;
    QTransform t;
    t.translate(ox, oy);
    t.scale(scale, scale);
    return t;
}

void KeyboardView::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);

    const bool native = Theme::systemTheme();
    const QPalette pal = palette();
    const QColor accentColor = native ? pal.color(QPalette::Highlight) : Theme::accent();
    const QColor cardFill = native ? pal.color(QPalette::Base) : QColor(QStringLiteral("#191b26"));
    const QColor cardBorder = native ? pal.color(QPalette::Mid) : QColor(QStringLiteral("#232739"));

    QPainterPath card;
    card.addRoundedRect(QRectF(rect()).adjusted(1, 1, -1, -1), 12, 12);
    p.fillPath(card, cardFill);
    p.setPen(QPen(cardBorder, 1));
    p.drawPath(card);

    if (m_visible.isEmpty()) {
        p.setPen(native ? pal.color(QPalette::Disabled, QPalette::Text) : Theme::textDim());
        p.drawText(rect(), Qt::AlignCenter, QStringLiteral("No keyboard layout loaded."));
        return;
    }

    const QTransform t = layoutTransform();
    const KeycodeDatabase &db = KeycodeDatabase::instance();
    const bool showFocus = m_focused;

    for (int i = 0; i < m_visible.size(); ++i) {
        const LayoutKey &key = m_visible.at(i);
        const QPainterPath screenPath = insetKeyPath(t.map(key.path()), kKeyGap);
        const QRectF bounds = screenPath.boundingRect();
        if (bounds.width() < 1.0 || bounds.height() < 1.0) {
            continue;
        }

        const bool isEncoder = key.isEncoder();
        const quint16 value = keycodeFor(key);
        const bool isTrans = !isEncoder && value == 1;
        const bool isNone = !isEncoder && value == 0;
        const bool pressed = key.isMatrixKey() && m_pressed.contains(key.row * kPressedStride + key.col);
        const bool latched = m_testerMode && key.isMatrixKey() &&
                             m_latched.contains(key.row * kPressedStride + key.col);
        const bool selected = m_hasSelection &&
                              ((isEncoder && key.encoder == m_selectedEncoder) ||
                               (!isEncoder && key.row == m_selectedRow && key.col == m_selectedCol));
        const bool hovered = i == m_hoverIndex;
        const bool navFocus = showFocus && i == m_navIndex;

        QColor fill;
        QColor stroke;
        QColor textColor;
        if (native) {
            const QColor button = pal.color(QPalette::Button);
            const QColor buttonText = pal.color(QPalette::ButtonText);
            const QColor mid = pal.color(QPalette::Mid);
            const QColor disabledText = pal.color(QPalette::Disabled, QPalette::Text);
            if (isEncoder) {
                fill = blend(button, accentColor, 0.18);
                stroke = blend(mid, accentColor, 0.35);
                textColor = buttonText;
            } else if (key.color == KeyColor::Mod) {
                fill = blend(button, accentColor, 0.10);
                stroke = blend(mid, accentColor, 0.25);
                textColor = buttonText;
            } else if (key.color == KeyColor::Accent) {
                fill = blend(button, accentColor, 0.28);
                stroke = blend(mid, accentColor, 0.55);
                textColor = buttonText;
            } else {
                fill = button;
                stroke = mid;
                textColor = buttonText;
            }
            if (isTrans) {
                fill = blend(button, cardFill, 0.55);
                stroke = blend(mid, cardFill, 0.40);
                textColor = disabledText;
            } else if (isNone) {
                fill = blend(button, cardFill, 0.70);
                stroke = blend(mid, cardFill, 0.50);
                textColor = disabledText;
            }
        } else {
            textColor = Theme::text();
            if (isEncoder) {
                fill = QColor(QStringLiteral("#2a3350"));
                stroke = QColor(QStringLiteral("#4a5680"));
            } else if (key.color == KeyColor::Mod) {
                fill = modFill();
                stroke = modBorder();
                textColor = QColor(QStringLiteral("#b8c0e0"));
            } else if (key.color == KeyColor::Accent) {
                fill = accentFill();
                stroke = accentBorder();
                textColor = QColor(QStringLiteral("#dbe4ff"));
            } else {
                fill = alphaFill();
                stroke = alphaBorder();
            }
            if (isTrans) {
                fill = QColor(QStringLiteral("#1e2130"));
                stroke = QColor(QStringLiteral("#2a2e42"));
                textColor = Theme::textFaint();
            } else if (isNone) {
                fill = QColor(QStringLiteral("#1c1f2b"));
                stroke = QColor(QStringLiteral("#282c3d"));
                textColor = Theme::textFaint();
            }
        }
        if (pressed) {
            fill = QColor(QStringLiteral("#2f5a49"));
            stroke = Theme::green();
            textColor = QColor(QStringLiteral("#e8fff0"));
        } else if (latched) {
            fill = QColor(QStringLiteral("#29483c"));
            stroke = QColor(QStringLiteral("#5c9c7d"));
            textColor = QColor(QStringLiteral("#cfe9dc"));
        }

        p.fillPath(screenPath, fill);

        if (selected || hovered || navFocus) {
            QColor glow = accentColor;
            glow.setAlpha(selected ? 70 : 40);
            p.setPen(QPen(glow, selected ? 6.0 : 4.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPath(screenPath);
        }

        QPen borderPen(stroke, 1.0);
        if (pressed) {
            borderPen = QPen(Theme::green(), 1.6);
        } else if (selected) {
            borderPen = QPen(accentColor, 2.0);
        } else if (navFocus && !selected) {
            borderPen = QPen(accentColor, 1.2, Qt::DashLine);
        } else if (hovered) {
            borderPen = QPen(accentColor, 1.2);
        }
        p.setPen(borderPen);
        p.setBrush(Qt::NoBrush);
        p.drawPath(screenPath);

        if (key.decal) {
            continue;
        }

        QStringList lines;
        if (isEncoder) {
            const auto pair = m_encoders.value(key.encoder, {0, 0});
            const QString ccw = pair.first ? db.label(pair.first, m_protocol, m_customNames, m_macroNames)
                                           : QStringLiteral("CCW");
            const QString cw = pair.second ? db.label(pair.second, m_protocol, m_customNames, m_macroNames)
                                           : QStringLiteral("CW");
            lines << QStringLiteral("◀ %1").arg(ccw);
            lines << QStringLiteral("%1 ▶").arg(cw);
        } else {
            const QString label = db.label(value, m_protocol, m_customNames, m_macroNames);
            lines = label.split(QLatin1Char('\n'));
            while (lines.size() > 1 && lines.last().isEmpty()) {
                lines.removeLast();
            }
            while (lines.size() > 1 && lines.first().isEmpty()) {
                lines.removeFirst();
            }
        }
        if (lines.join(QString()).trimmed().isEmpty()) {
            continue;
        }

        double px = qBound(6.0, qMin(bounds.width(), bounds.height()) * 0.28, 17.0);
        if (lines.size() > 1) {
            px *= 0.88;
        }
        if (isEncoder) {
            px *= 0.82;
        }
        QFont font = native ? this->font() : Theme::uiFont();
        font.setPixelSize(qMax(6, qRound(px)));
        font.setBold(selected || pressed);
        QFontMetricsF fm(font);
        double widest = 0;
        for (const QString &line : lines) {
            widest = qMax(widest, fm.horizontalAdvance(line));
        }
        const double maxWidth = bounds.width() * 0.84;
        if (widest > maxWidth && widest > 0.1) {
            px *= maxWidth / widest;
        }
        double lineHeight = fm.height();
        const double maxHeight = bounds.height() * 0.82;
        if (lines.size() * lineHeight > maxHeight) {
            px *= maxHeight / (lines.size() * lineHeight);
        }
        font.setPixelSize(qMax(6, qRound(px)));
        fm = QFontMetricsF(font);
        lineHeight = fm.height();

        p.save();
        p.translate(bounds.center());
        if (!qFuzzyIsNull(key.r)) {
            p.rotate(key.r);
        }
        p.setFont(font);
        p.setPen(textColor);
        const double totalHeight = lineHeight * lines.size();
        double y = -totalHeight / 2.0;
        for (const QString &line : lines) {
            const QRectF lineRect(-bounds.width() / 2.0, y, bounds.width(), lineHeight);
            p.drawText(lineRect, Qt::AlignHCenter | Qt::AlignVCenter, line);
            y += lineHeight;
        }
        p.restore();
    }
}

const LayoutKey *KeyboardView::keyAt(const QPointF &widgetPos, int *direction) const
{
    if (direction) {
        *direction = -1;
    }
    const QTransform t = layoutTransform();
    bool invertible = false;
    const QTransform inv = t.inverted(&invertible);
    if (!invertible) {
        return nullptr;
    }
    const QPointF local = inv.map(widgetPos);
    for (int i = m_visible.size() - 1; i >= 0; --i) {
        const LayoutKey &key = m_visible.at(i);
        if (key.decal) {
            continue;
        }
        if (key.path().contains(local)) {
            if (direction && key.isEncoder()) {
                const QRectF b = key.bounds();
                *direction = local.x() < (b.left() + b.width() / 2.0) ? 0 : 1;
            }
            return &key;
        }
    }
    return nullptr;
}

void KeyboardView::mousePressEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) {
        QWidget::mousePressEvent(event);
        return;
    }
    int direction = -1;
    const LayoutKey *key = keyAt(event->position(), &direction);
    if (!key) {
        return;
    }
    setFocus(Qt::MouseFocusReason);
    if (key->isEncoder()) {
        selectEncoder(key->encoder, qMax(0, direction));
        activateKey(*key, qMax(0, direction));
    } else if (key->isMatrixKey()) {
        selectMatrixKey(key->row, key->col);
        activateKey(*key, -1);
    }
}

void KeyboardView::mouseMoveEvent(QMouseEvent *event)
{
    int direction = -1;
    const LayoutKey *key = keyAt(event->position(), &direction);
    int index = -1;
    if (key) {
        index = static_cast<int>(key - m_visible.constData());
    }
    if (index != m_hoverIndex || direction != m_hoverDirection) {
        m_hoverIndex = index;
        m_hoverDirection = direction;
        setCursor(key ? Qt::PointingHandCursor : Qt::ArrowCursor);
        update();
        if (key && key->isEncoder()) {
            QToolTip::showText(event->globalPosition().toPoint(),
                               QStringLiteral("Click the left half for counter-clockwise, "
                                              "right half for clockwise. Shift+Enter for CW."));
        } else if (key) {
            QToolTip::hideText();
        }
    }
    QWidget::mouseMoveEvent(event);
}

void KeyboardView::leaveEvent(QEvent *event)
{
    if (m_hoverIndex >= 0) {
        m_hoverIndex = -1;
        m_hoverDirection = -1;
        update();
    }
    QWidget::leaveEvent(event);
}

void KeyboardView::focusInEvent(QFocusEvent *event)
{
    m_focused = true;
    if (m_navIndex < 0) {
        m_navIndex = m_visible.isEmpty() ? -1 : 0;
    }
    update();
    QWidget::focusInEvent(event);
}

void KeyboardView::focusOutEvent(QFocusEvent *event)
{
    m_focused = false;
    update();
    QWidget::focusOutEvent(event);
}

void KeyboardView::keyPressEvent(QKeyEvent *event)
{
    switch (event->key()) {
    case Qt::Key_Left:
        navigate(-1, 0);
        return;
    case Qt::Key_Right:
        navigate(1, 0);
        return;
    case Qt::Key_Up:
        navigate(0, -1);
        return;
    case Qt::Key_Down:
        navigate(0, 1);
        return;
    case Qt::Key_Tab:
        navigate(event->modifiers() & Qt::ShiftModifier ? -1 : 1, 0);
        return;
    case Qt::Key_Backtab:
        navigate(-1, 0);
        return;
    case Qt::Key_Return:
    case Qt::Key_Enter:
    case Qt::Key_Space: {
        if (m_navIndex >= 0 && m_navIndex < m_visible.size()) {
            const LayoutKey &key = m_visible.at(m_navIndex);
            if (key.isEncoder()) {
                const int dir = (event->modifiers() & Qt::ShiftModifier) ? 1 : 0;
                selectEncoder(key.encoder, dir);
                activateKey(key, dir);
            } else if (key.isMatrixKey()) {
                selectMatrixKey(key.row, key.col);
                activateKey(key, -1);
            }
        }
        return;
    }
    default:
        QWidget::keyPressEvent(event);
    }
}

int KeyboardView::indexOfMatrixKey(int row, int col) const
{
    for (int i = 0; i < m_visible.size(); ++i) {
        const LayoutKey &key = m_visible.at(i);
        if (!key.isEncoder() && key.row == row && key.col == col) {
            return i;
        }
    }
    return -1;
}

int KeyboardView::indexOfEncoder(int index) const
{
    for (int i = 0; i < m_visible.size(); ++i) {
        if (m_visible.at(i).isEncoder() && m_visible.at(i).encoder == index) {
            return i;
        }
    }
    return -1;
}

void KeyboardView::selectMatrixKey(int row, int col)
{
    const bool changed = !m_hasSelection || m_selectedRow != row || m_selectedCol != col ||
                         m_selectedEncoder >= 0;
    m_hasSelection = true;
    m_selectedRow = row;
    m_selectedCol = col;
    m_selectedEncoder = -1;
    m_selectedEncoderDirection = 0;
    m_navIndex = indexOfMatrixKey(row, col);
    update();
    if (changed) {
        emit selectionChanged(row, col, -1, -1);
    }
}

void KeyboardView::selectEncoder(int index, int direction)
{
    const bool changed = !m_hasSelection || m_selectedEncoder != index ||
                         m_selectedEncoderDirection != direction;
    m_hasSelection = true;
    m_selectedRow = -1;
    m_selectedCol = -1;
    m_selectedEncoder = index;
    m_selectedEncoderDirection = direction;
    m_navIndex = indexOfEncoder(index);
    update();
    if (changed) {
        emit selectionChanged(-1, -1, index, direction);
    }
}

QString KeyboardView::selectedKeycode() const
{
    if (!m_hasSelection) {
        return {};
    }
    const KeycodeDatabase &db = KeycodeDatabase::instance();
    if (m_selectedEncoder >= 0) {
        const auto pair = m_encoders.value(m_selectedEncoder, {0, 0});
        const quint16 value = m_selectedEncoderDirection == 0 ? pair.first : pair.second;
        return db.codeFor(value, m_protocol);
    }
    const int index = m_selectedRow * qMax(1, m_definition.cols) + m_selectedCol;
    if (index < 0 || index >= m_keys.size()) {
        return {};
    }
    return db.codeFor(m_keys.at(index), m_protocol);
}

quint16 KeyboardView::keycodeFor(const LayoutKey &key) const
{
    if (key.isEncoder()) {
        return 0;
    }
    if (!key.isMatrixKey()) {
        return 0;
    }
    const int index = key.row * qMax(1, m_definition.cols) + key.col;
    return (index >= 0 && index < m_keys.size()) ? m_keys.at(index) : 0;
}

QString KeyboardView::labelFor(const LayoutKey &key) const
{
    const KeycodeDatabase &db = KeycodeDatabase::instance();
    return db.label(keycodeFor(key), m_protocol, m_customNames, m_macroNames);
}

void KeyboardView::activateKey(const LayoutKey &key, int direction)
{
    if (m_testerMode) {
        return;
    }
    if (key.isEncoder()) {
        emit keyActivated(-1, -1, key.encoder, direction);
    } else if (key.isMatrixKey()) {
        emit keyActivated(key.row, key.col, -1, -1);
    }
}

void KeyboardView::navigate(int dx, int dy)
{
    if (m_visible.isEmpty()) {
        return;
    }
    int current = m_navIndex;
    if (current < 0 || current >= m_visible.size()) {
        current = 0;
    }
    const LayoutKey &cur = m_visible.at(current);
    const QPointF origin = cur.path().boundingRect().center();

    int best = -1;
    double bestScore = std::numeric_limits<double>::max();
    for (int i = 0; i < m_visible.size(); ++i) {
        if (i == current) {
            continue;
        }
        const LayoutKey &candidate = m_visible.at(i);
        if (candidate.decal) {
            continue;
        }
        const QPointF center = candidate.path().boundingRect().center();
        const QPointF delta = center - origin;
        const double primary = dx != 0 ? delta.x() * dx : delta.y() * dy;
        if (primary <= 0.08) {
            continue;
        }
        const double secondary = qAbs(dx != 0 ? delta.y() : delta.x());
        const double score = primary + secondary * 2.4;
        if (score < bestScore) {
            bestScore = score;
            best = i;
        }
    }
    if (best < 0) {
        // No key in that direction: cycle for Tab and stay put for arrows.
        if (dx == 1) {
            best = (current + 1) % m_visible.size();
        } else if (dx == -1) {
            best = (current - 1 + m_visible.size()) % m_visible.size();
        } else {
            return;
        }
    }
    m_navIndex = best;
    const LayoutKey &next = m_visible.at(best);
    if (next.isEncoder()) {
        selectEncoder(next.encoder, m_selectedEncoderDirection);
    } else if (next.isMatrixKey()) {
        selectMatrixKey(next.row, next.col);
    }
    update();
}

QSize KeyboardView::sizeHint() const
{
    return QSize(900, 350);
}

QSize KeyboardView::minimumSizeHint() const
{
    return QSize(420, 180);
}
