// QQVia - native VIA-compatible keyboard configurator
// Copyright (C) 2026 QQVia contributors
// SPDX-License-Identifier: MIT

#pragma once

#include "core/definition.h"

#include <QString>
#include <QWidget>

class QComboBox;
class QEvent;
class QGridLayout;
class QLabel;
class QLineEdit;
class QPushButton;
class QScrollArea;

class KeycodePicker : public QWidget
{
    Q_OBJECT

public:
    explicit KeycodePicker(QWidget *parent = nullptr);

    void setContext(const Definition &definition, int protocol, int macroCount);
    void setCurrent(quint16 value);
    quint16 currentValue() const { return m_current; }

    void focusSearch();
    void showCategory(const QString &category);

signals:
    void keycodeActivated(quint16 value);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void rebuildCategories();
    void rebuildGrid();
    void clearGrid();
    void addKeycap(const QString &text, const QString &code, const QString &title, quint16 value);
    void addHeading(const QString &text);
    void applyAdvanced();
    void updateHighlight();
    void updateKeycapSizes();
    int keycapSize() const;
    int computeColumns() const;
    void selectCategory(const QString &category);
    void resetPlacement();

    Definition m_definition;
    int m_protocol = 13;
    int m_macroCount = 0;
    quint16 m_current = 0xFFFF;
    QString m_category = QStringLiteral("group:basic");
    bool m_hasContext = false;
    bool m_rebuilding = false;
    int m_columns = 16;

    QLineEdit *m_searchEdit = nullptr;
    QComboBox *m_categories = nullptr;
    QScrollArea *m_scroll = nullptr;
    QWidget *m_gridHost = nullptr;
    QGridLayout *m_grid = nullptr;
    QLineEdit *m_advanced = nullptr;
    QLabel *m_advancedHint = nullptr;
    QPushButton *m_advancedButton = nullptr;
    QVector<QPushButton *> m_buttons;
    int m_nextRow = 0;
    int m_nextCol = 0;
    bool m_rowHasContent = false;
};
