// QQVia - native VIA-compatible keyboard configurator
// Copyright (C) 2026 QQVia contributors
// SPDX-License-Identifier: MIT

#include "keycodepicker.h"

#include "core/keycodes.h"
#include "theme.h"

#include <QComboBox>
#include <QEvent>
#include <QFontMetricsF>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QVBoxLayout>

namespace {

QString wrappedLabel(const QString &text)
{
    // Keycap legends use short lines (for example ":" over ";"). Split longer
    // names so they stay readable inside the square keycaps.
    if (text.contains(QLatin1Char('\n')) || text.size() <= 6 || !text.contains(QLatin1Char(' '))) {
        return text;
    }
    QString out = text;
    out.replace(QLatin1Char(' '), QLatin1Char('\n'));
    return out;
}

void styleKeycap(QPushButton *button, int cell)
{
    button->setFixedSize(cell, cell);
    int pointSize = cell >= 60 ? 9 : 8;
    QFont font = Theme::uiFont(pointSize);
    const qreal available = cell - 8.0;
    for (;;) {
        const QFontMetricsF metrics(font);
        qreal widest = 0;
        const QStringList lines = button->text().split(QLatin1Char('\n'));
        for (const QString &line : lines) {
            const qreal width = metrics.horizontalAdvance(line);
            if (width > widest) {
                widest = width;
            }
        }
        if (pointSize <= 6 || widest <= available) {
            break;
        }
        font = Theme::uiFont(--pointSize);
    }
    button->setStyleSheet(QStringLiteral("font-size: %1pt;").arg(pointSize));
    button->setFont(font);
}

QString itemText(const KeycodeItem &item)
{
    if (!item.name.isEmpty()) {
        return item.name;
    }
    if (!item.title.isEmpty()) {
        return item.title;
    }
    return item.code;
}

QString itemTooltip(const KeycodeItem &item, quint16 value)
{
    QStringList lines;
    if (!item.title.isEmpty() && item.title != item.name) {
        lines << item.title;
    }
    lines << item.code;
    lines << QStringLiteral("Value 0x%1").arg(value, 4, 16, QLatin1Char('0')).toUpper();
    return lines.join(QLatin1Char('\n'));
}

} // namespace

KeycodePicker::KeycodePicker(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("KeycodePicker"));

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(6);

    auto *top = new QHBoxLayout;
    top->setSpacing(6);
    m_searchEdit = new QLineEdit(this);
    m_searchEdit->setPlaceholderText(QStringLiteral("Search keycodes…  (Ctrl+K)"));
    m_searchEdit->setClearButtonEnabled(true);
    top->addWidget(m_searchEdit, 1);

    m_categories = new QComboBox(this);
    m_categories->setFocusPolicy(Qt::StrongFocus);
    m_categories->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_categories->setMinimumContentsLength(12);
    m_categories->setFixedWidth(158);
    top->addWidget(m_categories);

    root->addLayout(top);

    m_scroll = new QScrollArea(this);
    m_scroll->setWidgetResizable(true);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    root->addWidget(m_scroll, 1);

    auto *advancedRow = new QHBoxLayout;
    advancedRow->setSpacing(6);
    m_advanced = new QLineEdit(this);
    m_advanced->setPlaceholderText(
        QStringLiteral("Advanced expression, e.g. MO(1), LT(2, KC_SPC), MT(MOD_LSFT, KC_ESC)"));
    m_advanced->setToolTip(
        QStringLiteral("Type a keycode or VIA advanced expression. Press Enter to apply it to the "
                       "selected key."));
    m_advanced->setFont(Theme::monoFont(9));
    advancedRow->addWidget(m_advanced, 1);
    m_advancedButton = new QPushButton(QStringLiteral("Apply"), this);
    m_advancedButton->setObjectName(QStringLiteral("accent"));
    advancedRow->addWidget(m_advancedButton);
    root->addLayout(advancedRow);

    m_advancedHint = new QLabel(this);
    m_advancedHint->setObjectName(QStringLiteral("tiny"));
    m_advancedHint->setWordWrap(true);
    m_advancedHint->hide();
    root->addWidget(m_advancedHint);

    m_searchEdit->setToolTip(QStringLiteral("Filter keycodes by name, title or code."));
    m_categories->setToolTip(QStringLiteral("Keycode category."));

    connect(m_searchEdit, &QLineEdit::textChanged, this, [this](const QString &text) {
        Q_UNUSED(text);
        rebuildGrid();
    });
    connect(m_categories, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int index) {
        const QString category = m_categories->itemData(index).toString();
        if (!category.isEmpty()) {
            selectCategory(category);
        }
    });
    connect(m_advanced, &QLineEdit::returnPressed, this, &KeycodePicker::applyAdvanced);
    connect(m_advancedButton, &QPushButton::clicked, this, &KeycodePicker::applyAdvanced);

    clearGrid();
    rebuildCategories();
    rebuildGrid();
    m_scroll->viewport()->installEventFilter(this);
}

void KeycodePicker::setContext(const Definition &definition, int protocol, int macroCount)
{
    m_definition = definition;
    m_protocol = protocol;
    m_macroCount = macroCount;
    m_hasContext = definition.valid;
    rebuildCategories();
    rebuildGrid();
    updateHighlight();
}

void KeycodePicker::setCurrent(quint16 value)
{
    m_current = value;
    updateHighlight();
}

void KeycodePicker::focusSearch()
{
    m_searchEdit->setFocus(Qt::ShortcutFocusReason);
    m_searchEdit->selectAll();
}

void KeycodePicker::showCategory(const QString &category)
{
    if (!m_hasContext) {
        return;
    }
    for (int i = 0; i < m_categories->count(); ++i) {
        if (m_categories->itemData(i).toString() == category) {
            m_categories->setCurrentIndex(i);
            return;
        }
    }
}

void KeycodePicker::selectCategory(const QString &category)
{
    m_category = category;
    rebuildGrid();
}

void KeycodePicker::rebuildCategories()
{
    const QString previous = m_category;
    const QSignalBlocker blocker(m_categories);
    m_categories->clear();

    auto add = [this](const QString &label, const QString &id) {
        m_categories->addItem(label, id);
    };

    add(QStringLiteral("All keycodes"), QStringLiteral("all"));
    if (m_hasContext) {
        const KeycodeDatabase &db = KeycodeDatabase::instance();
        for (const KeycodeGroup &group : db.groups()) {
            add(group.label, QStringLiteral("group:") + group.id);
        }
        if (!m_definition.customKeycodes.isEmpty()) {
            add(QStringLiteral("Device custom"), QStringLiteral("device-custom"));
        }
        if (m_macroCount > 0) {
            add(QStringLiteral("Macros"), QStringLiteral("device-macros"));
        }
    }
    add(QStringLiteral("Advanced"), QStringLiteral("advanced"));

    int index = m_categories->findData(previous);
    if (index < 0) {
        index = m_categories->findData(QStringLiteral("group:basic"));
    }
    if (index < 0) {
        index = 0;
    }
    m_categories->setCurrentIndex(index);
    if (m_hasContext) {
        m_category = m_categories->itemData(index).toString();
    }
}

void KeycodePicker::clearGrid()
{
    if (m_gridHost) {
        QWidget *old = m_scroll->takeWidget();
        delete old;
    }
    m_buttons.clear();
    m_columns = computeColumns();
    m_gridHost = new QWidget(m_scroll);
    m_gridHost->setObjectName(QStringLiteral("KeycodeGrid"));
    m_grid = new QGridLayout(m_gridHost);
    m_grid->setContentsMargins(2, 2, 2, 2);
    m_grid->setHorizontalSpacing(4);
    m_grid->setVerticalSpacing(4);
    for (int column = 0; column < m_columns; ++column) {
        m_grid->setColumnStretch(column, 1);
    }
    m_scroll->setWidget(m_gridHost);
    resetPlacement();
}

void KeycodePicker::resetPlacement()
{
    m_nextRow = 0;
    m_nextCol = 0;
    m_rowHasContent = false;
}

void KeycodePicker::addHeading(const QString &text)
{
    if (m_rowHasContent) {
        ++m_nextRow;
        m_nextCol = 0;
    }
    auto *label = new QLabel(text, m_gridHost);
    label->setObjectName(QStringLiteral("sectionTitle"));
    label->setContentsMargins(2, 8, 2, 2);
    m_grid->addWidget(label, m_nextRow, 0, 1, m_columns);
    ++m_nextRow;
    m_nextCol = 0;
    m_rowHasContent = false;
}

void KeycodePicker::addKeycap(const QString &text, const QString &code, const QString &title, quint16 value)
{
    auto *button = new QPushButton(wrappedLabel(text), m_gridHost);
    button->setObjectName(QStringLiteral("keycap"));
    button->setCheckable(true);
    button->setCursor(Qt::PointingHandCursor);
    button->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    const int cell = keycapSize();
    if (cell > 0) {
        styleKeycap(button, cell);
    }
    QString tooltip = title;
    if (!code.isEmpty()) {
        if (!tooltip.isEmpty()) {
            tooltip += QLatin1Char('\n');
        }
        tooltip += code;
    }
    if (!tooltip.isEmpty()) {
        tooltip += QLatin1Char('\n');
    }
    tooltip += QStringLiteral("Value 0x%1").arg(value, 4, 16, QLatin1Char('0')).toUpper();
    button->setToolTip(tooltip);
    button->setProperty("keycode", value);
    connect(button, &QPushButton::clicked, this, [this, value]() {
        setCurrent(value);
        emit keycodeActivated(value);
    });

    m_grid->addWidget(button, m_nextRow, m_nextCol);
    m_buttons.append(button);
    ++m_nextCol;
    m_rowHasContent = true;
    if (m_nextCol >= m_columns) {
        m_nextCol = 0;
        ++m_nextRow;
        m_rowHasContent = false;
    }
}

void KeycodePicker::rebuildGrid()
{
    clearGrid();
    if (!m_hasContext) {
        addHeading(QStringLiteral("Connect a keyboard to browse keycodes."));
        return;
    }

    const KeycodeDatabase &db = KeycodeDatabase::instance();
    const QString search = m_searchEdit->text().trimmed();

    auto addItem = [this, &db](const KeycodeItem &item) {
        quint16 value = 0;
        if (!db.parseExpression(item.code, m_protocol, &value)) {
            value = db.valueFor(item.code, m_protocol);
        }
        addKeycap(itemText(item), item.code, itemTooltip(item, value), value);
    };

    if (!search.isEmpty()) {
        for (const KeycodeGroup &group : db.groups()) {
            for (const KeycodeItem &item : group.items) {
                if (item.code.contains(search, Qt::CaseInsensitive) ||
                    item.name.contains(search, Qt::CaseInsensitive) ||
                    item.title.contains(search, Qt::CaseInsensitive) ||
                    item.keys.contains(search, Qt::CaseInsensitive)) {
                    addItem(item);
                }
            }
        }
        if (!m_definition.customKeycodes.isEmpty()) {
            for (int i = 0; i < m_definition.customKeycodes.size(); ++i) {
                const QJsonObject o = m_definition.customKeycodes.at(i).toObject();
                const QString name = o.value(QLatin1String("name")).toString();
                const QString title = o.value(QLatin1String("title")).toString();
                const QString shortName = o.value(QLatin1String("shortName")).toString();
                const QString display = shortName.isEmpty() ? name : shortName;
                if (display.contains(search, Qt::CaseInsensitive) ||
                    title.contains(search, Qt::CaseInsensitive)) {
                    const quint16 value = static_cast<quint16>(
                        db.rangesForProtocol(m_protocol).custom + i);
                    addKeycap(display, QStringLiteral("CUSTOM(%1)").arg(i), title, value);
                }
            }
        }
        if (m_buttons.isEmpty()) {
            addHeading(QStringLiteral("No keycodes match. Try the Advanced field below."));
        }
        updateHighlight();
        return;
    }

    if (m_category == QLatin1String("advanced")) {
        addHeading(QStringLiteral("Use the Advanced field below to assign MO, LT, MT, LM, "
                                  "OSM, layer and other special keycodes."));
        m_advanced->setFocus(Qt::OtherFocusReason);
        return;
    }

    if (m_category == QLatin1String("device-custom")) {
        const quint16 base = db.rangesForProtocol(m_protocol).custom;
        for (int i = 0; i < m_definition.customKeycodes.size(); ++i) {
            const QJsonObject o = m_definition.customKeycodes.at(i).toObject();
            const QString name = o.value(QLatin1String("name")).toString();
            const QString title = o.value(QLatin1String("title")).toString();
            const QString shortName = o.value(QLatin1String("shortName")).toString();
            const QString display = shortName.isEmpty() ? name : shortName;
            addKeycap(display, QStringLiteral("CUSTOM(%1)").arg(i), title,
                      static_cast<quint16>(base + i));
        }
        updateHighlight();
        return;
    }

    if (m_category == QLatin1String("device-macros")) {
        const quint16 base = db.rangesForProtocol(m_protocol).macro;
        for (int i = 0; i < m_macroCount; ++i) {
            addKeycap(QStringLiteral("M%1").arg(i), QStringLiteral("MACRO(%1)").arg(i),
                      QStringLiteral("Play macro %1").arg(i),
                      static_cast<quint16>(base + i));
        }
        updateHighlight();
        return;
    }

    if (m_category == QLatin1String("all")) {
        for (const KeycodeGroup &group : db.groups()) {
            addHeading(group.label);
            for (const KeycodeItem &item : group.items) {
                addItem(item);
            }
        }
    } else if (m_category.startsWith(QLatin1String("group:"))) {
        const QString id = m_category.mid(6);
        for (const KeycodeGroup &group : db.groups()) {
            if (group.id != id) {
                continue;
            }
            for (const KeycodeItem &item : group.items) {
                addItem(item);
            }
            break;
        }
    }

    if (m_buttons.isEmpty()) {
        addHeading(QStringLiteral("No keycodes in this category."));
    }
    updateHighlight();
}

void KeycodePicker::applyAdvanced()
{
    if (!m_hasContext) {
        return;
    }
    const QString text = m_advanced->text().trimmed();
    if (text.isEmpty()) {
        return;
    }
    const KeycodeDatabase &db = KeycodeDatabase::instance();
    bool ok = false;
    quint16 value = 0;
    if (text.startsWith(QLatin1String("0x"), Qt::CaseInsensitive)) {
        value = static_cast<quint16>(text.mid(2).toUShort(&ok, 16));
    } else if (!text.contains(QLatin1Char('('))) {
        value = static_cast<quint16>(text.toUShort(&ok, 0));
    }
    if (!ok) {
        ok = db.parseExpression(text, m_protocol, &value);
    }
    if (!ok) {
        m_advancedHint->setStyleSheet(QStringLiteral("color: %1;").arg(Theme::red().name()));
        m_advancedHint->setText(QStringLiteral("Could not parse “%1”. Examples: MO(1), "
                                               "LT(2, KC_SPC), MT(MOD_LSFT, KC_ESC), "
                                               "LCTL(KC_C), 0x5221.").arg(text));
        m_advancedHint->show();
        return;
    }
    m_advancedHint->hide();
    m_advancedHint->clear();
    setCurrent(value);
    emit keycodeActivated(value);
}

int KeycodePicker::computeColumns() const
{
    if (!m_scroll) {
        return 16;
    }
    const int available = m_scroll->viewport()->width() - 4; // grid contents margins
    const int spacing = 4;
    const int target = 58;
    const int columns = (available + spacing) / (target + spacing);
    return qBound(10, columns, 22);
}

int KeycodePicker::keycapSize() const
{
    if (!m_scroll || !m_grid || m_columns <= 0) {
        return 0;
    }
    const int spacing = m_grid->horizontalSpacing();
    const int available = m_scroll->viewport()->width() - 4; // grid contents margins
    int cell = (available - spacing * (m_columns - 1)) / m_columns;
    return qMax(28, cell);
}

void KeycodePicker::updateKeycapSizes()
{
    const int cell = keycapSize();
    if (cell <= 0) {
        return;
    }
    for (QPushButton *button : m_buttons) {
        if (button) {
            styleKeycap(button, cell);
        }
    }
}

bool KeycodePicker::eventFilter(QObject *watched, QEvent *event)
{
    if (m_scroll && watched == m_scroll->viewport() && event->type() == QEvent::Resize) {
        const int columns = computeColumns();
        if (columns != m_columns && !m_rebuilding) {
            m_rebuilding = true;
            rebuildGrid();
            m_rebuilding = false;
        } else {
            updateKeycapSizes();
        }
    }
    return QWidget::eventFilter(watched, event);
}

void KeycodePicker::updateHighlight()
{
    for (QPushButton *button : m_buttons) {
        if (!button) {
            continue;
        }
        const QVariant property = button->property("keycode");
        button->setChecked(m_current != 0xFFFF && property.isValid() &&
                           property.toInt() == m_current);
    }
}


