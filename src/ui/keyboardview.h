// QQVia - native VIA-compatible keyboard configurator
// Copyright (C) 2026 QQVia contributors
// SPDX-License-Identifier: MIT

#pragma once

#include "core/definition.h"

#include <QMap>
#include <QSet>
#include <QStringList>
#include <QVector>
#include <QWidget>

class KeyboardView : public QWidget
{
    Q_OBJECT

public:
    explicit KeyboardView(QWidget *parent = nullptr);

    void setDefinition(const Definition &definition);
    void setLayerData(const QVector<quint16> &keys, int layer, int protocol);
    void setOptions(const QMap<int, int> &options);
    void setNames(const QStringList &customNames, const QStringList &macroNames);
    void setEncoderValues(const QMap<int, QPair<quint16, quint16>> &encoders);

    void setTesterMode(bool enabled);
    bool isTesterMode() const { return m_testerMode; }
    void setPressedCells(const QSet<int> &cells);
    void clearPressedCells();

    void selectMatrixKey(int row, int col);
    void selectEncoder(int index, int direction);
    bool hasSelection() const { return m_hasSelection; }
    int selectedRow() const { return m_selectedRow; }
    int selectedCol() const { return m_selectedCol; }
    int selectedEncoder() const { return m_selectedEncoder; }
    int selectedEncoderDirection() const { return m_selectedEncoderDirection; }

    QString selectedKeycode() const;

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

signals:
    void keyActivated(int row, int col, int encoder, int direction);
    void selectionChanged(int row, int col, int encoder, int direction);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void focusInEvent(QFocusEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;

private:
    struct Hit {
        LayoutKey key;
        int visibleIndex = -1;
    };

    void rebuild();
    QTransform layoutTransform() const;
    const LayoutKey *keyAt(const QPointF &widgetPos, int *direction = nullptr) const;
    int indexOfMatrixKey(int row, int col) const;
    int indexOfEncoder(int index) const;
    quint16 keycodeFor(const LayoutKey &key) const;
    QString labelFor(const LayoutKey &key) const;
    void activateKey(const LayoutKey &key, int direction);
    void navigate(int dx, int dy);
    void clampSelection();

    Definition m_definition;
    QVector<LayoutKey> m_visible;
    QVector<quint16> m_keys;
    QMap<int, int> m_options;
    QStringList m_customNames;
    QStringList m_macroNames;
    QMap<int, QPair<quint16, quint16>> m_encoders;
    QSet<int> m_pressed;
    QSet<int> m_latched;
    int m_protocol = 13;
    int m_layer = 0;
    bool m_testerMode = false;

    bool m_hasSelection = false;
    int m_selectedRow = -1;
    int m_selectedCol = -1;
    int m_selectedEncoder = -1;
    int m_selectedEncoderDirection = 0;
    int m_navIndex = -1;

    int m_hoverIndex = -1;
    int m_hoverDirection = -1;
    bool m_focused = false;
};
