// QQVia - native VIA-compatible keyboard configurator
// Copyright (C) 2026 QQVia contributors
// SPDX-License-Identifier: MIT

#include "theme.h"

#include <QApplication>
#include <QFontDatabase>
#include <QPalette>
#include <QStyleFactory>

namespace {

QString color(const QColor &c)
{
    return c.name(QColor::HexRgb);
}

bool g_systemTheme = false;

} // namespace

namespace Theme {

bool systemTheme()
{
    return g_systemTheme;
}

void setSystemTheme(bool enabled)
{
    g_systemTheme = enabled;
}

QFont uiFont(int pointSize, bool bold)
{
    QFont font(QStringLiteral("DejaVu Sans"));
    if (QFontDatabase::families().contains(QStringLiteral("Inter"))) {
        font.setFamily(QStringLiteral("Inter"));
    } else if (QFontDatabase::families().contains(QStringLiteral("Noto Sans"))) {
        font.setFamily(QStringLiteral("Noto Sans"));
    }
    font.setPointSize(pointSize);
    font.setBold(bold);
    font.setHintingPreference(QFont::PreferFullHinting);
    return font;
}

QFont monoFont(int pointSize, bool bold)
{
    QFont font(QStringLiteral("DejaVu Sans Mono"));
    if (QFontDatabase::families().contains(QStringLiteral("JetBrains Mono"))) {
        font.setFamily(QStringLiteral("JetBrains Mono"));
    }
    font.setPointSize(pointSize);
    font.setBold(bold);
    font.setStyleHint(QFont::Monospace);
    return font;
}

void apply(QApplication *app)
{
    if (!app) {
        return;
    }
    app->setStyle(QStyleFactory::create(QStringLiteral("Fusion")));

    QPalette p;
    p.setColor(QPalette::Window, background());
    p.setColor(QPalette::WindowText, text());
    p.setColor(QPalette::Base, surface());
    p.setColor(QPalette::AlternateBase, surfaceAlt());
    p.setColor(QPalette::ToolTipBase, surfaceAlt());
    p.setColor(QPalette::ToolTipText, text());
    p.setColor(QPalette::Text, text());
    p.setColor(QPalette::Button, surfaceAlt());
    p.setColor(QPalette::ButtonText, text());
    p.setColor(QPalette::BrightText, red());
    p.setColor(QPalette::Link, accent());
    p.setColor(QPalette::Highlight, accentSoft());
    p.setColor(QPalette::HighlightedText, text());
    p.setColor(QPalette::PlaceholderText, textFaint());
    p.setColor(QPalette::Disabled, QPalette::Text, textFaint());
    p.setColor(QPalette::Disabled, QPalette::ButtonText, textFaint());
    p.setColor(QPalette::Disabled, QPalette::WindowText, textFaint());
    app->setPalette(p);
    app->setFont(uiFont(10));
    app->setStyleSheet(styleSheet());
}

QString styleSheet()
{
    return QStringLiteral(R"CSS(
* {
    outline: none;
}
QWidget {
    background: transparent;
    color: %TEXT%;
    font-size: 10pt;
}
QMainWindow, QDialog {
    background: %BG%;
}
QToolTip {
    background: %SURFACE2%;
    color: %TEXT%;
    border: 1px solid %BORDER2%;
    border-radius: 4px;
    padding: 4px 7px;
}
QFrame#Sidebar {
    background: #1a1b26;
    border-right: 1px solid %BORDER%;
}
QFrame#TopBar {
    background: %SURFACE%;
    border-bottom: 1px solid %BORDER%;
}
QFrame#Card {
    background: %SURFACE%;
    border: 1px solid %BORDER%;
    border-radius: 10px;
}
QFrame#Raised {
    background: %SURFACE2%;
    border: 1px solid %BORDER%;
    border-radius: 8px;
}
QFrame#Divider {
    background: %BORDER%;
    max-height: 1px;
    min-height: 1px;
}
QLabel {
    background: transparent;
}
QLabel#pageTitle {
    font-size: 18pt;
    font-weight: 600;
    color: %TEXT%;
}
QLabel#pageSubtitle {
    color: %DIM%;
}
QLabel#sectionTitle {
    font-size: 11pt;
    font-weight: 600;
    color: %TEXT%;
}
QLabel#hint {
    color: %DIM%;
}
QLabel#tiny {
    color: %FAINT%;
    font-size: 9pt;
}
QLabel#accentLabel {
    color: %ACCENT%;
    font-weight: 600;
}
QLabel#deviceName {
    font-weight: 600;
    font-size: 11pt;
}
QLabel#pill {
    background: %SURFACE2%;
    border: 1px solid %BORDER2%;
    border-radius: 9px;
    padding: 2px 9px;
    color: %DIM%;
    font-size: 9pt;
}
QLabel#goodPill {
    background: #22342a;
    border: 1px solid #3d6b4b;
    border-radius: 9px;
    padding: 2px 9px;
    color: %GREEN%;
    font-size: 9pt;
}
QLabel#badPill {
    background: #3a2331;
    border: 1px solid #6b3d4f;
    border-radius: 9px;
    padding: 2px 9px;
    color: %RED%;
    font-size: 9pt;
}

QPushButton {
    background: %SURFACE2%;
    border: 1px solid %BORDER%;
    border-radius: 6px;
    padding: 5px 10px;
    color: %TEXT%;
}
QPushButton:hover {
    background: %RAISED%;
    border-color: %BORDER2%;
}
QPushButton:pressed {
    background: #1b1e2e;
}
QPushButton:focus {
    border-color: %ACCENT%;
}
QPushButton:disabled {
    color: %FAINT%;
    background: #1c1f2b;
}
QPushButton#accent {
    background: %ACCENT%;
    border: 1px solid %ACCENT%;
    color: #16161e;
    font-weight: 600;
}
QPushButton#accent:hover {
    background: #8fb3f9;
}
QPushButton#accent:disabled {
    background: #3c4a6b;
    border-color: #3c4a6b;
    color: #7a82a8;
}
QPushButton#danger {
    background: #3a2331;
    border: 1px solid #6b3d4f;
    color: %RED%;
}
QPushButton#danger:hover {
    background: #4a2a3b;
}
QPushButton#ghost {
    background: transparent;
    border: 1px solid transparent;
    color: %DIM%;
}
QPushButton#ghost:hover {
    color: %TEXT%;
    border-color: %BORDER%;
}
QPushButton#layerButton {
    min-width: 64px;
    padding: 5px 10px;
    border-radius: 6px;
    background: %SURFACE%;
    color: %DIM%;
}
QPushButton#layerButton:checked {
    background: %ACCENTSOFT%;
    color: %TEXT%;
    border-color: %ACCENT%;
}
QPushButton#keycap {
    background: %RAISED%;
    border: 1px solid %BORDER%;
    border-radius: 6px;
    padding: 2px 3px;
    text-align: center;
}
QPushButton#keycap:hover {
    border-color: %ACCENT%;
    background: #303650;
}
QPushButton#keycap:checked {
    background: %ACCENTSOFT%;
    border-color: %ACCENT%;
    color: #ffffff;
}

QToolButton {
    background: transparent;
    border: 1px solid transparent;
    border-radius: 6px;
    padding: 5px;
}
QToolButton:hover {
    background: %SURFACE2%;
    border-color: %BORDER%;
}
QToolButton:checked {
    background: %ACCENTSOFT%;
    border-color: %ACCENT%;
}
QToolButton#keycap {
    background: %RAISED%;
    border: 1px solid %BORDER%;
    border-radius: 5px;
    padding: 3px;
    color: %TEXT%;
    font-size: 9pt;
}
QToolButton#keycap:hover, QToolButton#keycap:focus {
    border-color: %ACCENT%;
    background: #303650;
}
QToolButton#keycap:checked {
    background: %ACCENTSOFT%;
    border-color: %ACCENT%;
}

QListWidget#Nav {
    background: transparent;
    border: none;
    padding: 8px 0;
}
QListWidget#Nav::item {
    padding: 7px 12px;
    margin: 1px 8px;
    border-radius: 7px;
    color: %DIM%;
}
QListWidget#Nav::item:hover {
    background: %SURFACE%;
    color: %TEXT%;
}
QListWidget#Nav::item:selected {
    background: %ACCENTSOFT%;
    color: #ffffff;
}
QListWidget#Nav::item:selected:!active {
    background: %ACCENTSOFT%;
}
QListWidget {
    background: %SURFACE%;
    border: 1px solid %BORDER%;
    border-radius: 8px;
    padding: 4px;
    outline: none;
}
QListWidget::item {
    padding: 7px 8px;
    border-radius: 5px;
}
QListWidget::item:hover {
    background: %SURFACE2%;
}
QListWidget::item:selected {
    background: %ACCENTSOFT%;
    color: #ffffff;
}

QLineEdit, QTextEdit, QPlainTextEdit, QSpinBox, QDoubleSpinBox, QComboBox {
    background: %SURFACE%;
    border: 1px solid %BORDER%;
    border-radius: 6px;
    padding: 5px 8px;
    selection-background-color: %ACCENTSOFT%;
    selection-color: #ffffff;
}
QLineEdit:focus, QTextEdit:focus, QPlainTextEdit:focus, QSpinBox:focus,
QDoubleSpinBox:focus, QComboBox:focus {
    border-color: %ACCENT%;
}
QLineEdit:disabled, QTextEdit:disabled, QPlainTextEdit:disabled,
QSpinBox:disabled, QComboBox:disabled {
    color: %FAINT%;
    background: #1c1f2b;
}
QTextEdit, QPlainTextEdit {
    background: #191b26;
}
QComboBox {
    padding-right: 22px;
}
QComboBox::drop-down {
    border: none;
    width: 22px;
}
QComboBox QAbstractItemView {
    background: %SURFACE%;
    border: 1px solid %BORDER2%;
    border-radius: 6px;
    selection-background-color: %ACCENTSOFT%;
    selection-color: #ffffff;
    outline: none;
    padding: 4px;
}
QSpinBox::up-button, QSpinBox::down-button {
    width: 16px;
    border: none;
    background: %SURFACE2%;
}
QSpinBox::up-button:hover, QSpinBox::down-button:hover {
    background: %RAISED%;
}

QCheckBox {
    spacing: 8px;
    color: %TEXT%;
}
QCheckBox::indicator {
    width: 16px;
    height: 16px;
    border: 1px solid %BORDER2%;
    border-radius: 4px;
    background: %SURFACE%;
}
QCheckBox::indicator:hover {
    border-color: %ACCENT%;
}
QCheckBox::indicator:checked {
    background: %ACCENT%;
    border-color: %ACCENT%;
}
QRadioButton {
    spacing: 8px;
}

QSlider::groove:horizontal {
    height: 5px;
    background: #2a2e42;
    border-radius: 3px;
}
QSlider::sub-page:horizontal {
    background: %ACCENT%;
    border-radius: 3px;
}
QSlider::handle:horizontal {
    background: #e8ecff;
    width: 14px;
    margin: -5px 0;
    border-radius: 7px;
}
QSlider::handle:horizontal:hover {
    background: #ffffff;
}
QSlider::handle:horizontal:disabled {
    background: %FAINT%;
}

QTabBar::tab {
    background: %SURFACE%;
    color: %DIM%;
    border: 1px solid %BORDER%;
    padding: 6px 14px;
    border-top-left-radius: 6px;
    border-top-right-radius: 6px;
    margin-right: 2px;
}
QTabBar::tab:selected {
    background: %SURFACE2%;
    color: %TEXT%;
    border-color: %BORDER2%;
}
QTabWidget::pane {
    border: 1px solid %BORDER%;
    border-radius: 6px;
    top: -1px;
}

QMenuBar {
    background: %SURFACE%;
    color: %TEXT%;
}
QMenuBar::item {
    padding: 5px 10px;
    background: transparent;
}
QMenuBar::item:selected {
    background: %SURFACE2%;
    border-radius: 4px;
}
QMenu {
    background: %SURFACE%;
    border: 1px solid %BORDER2%;
    border-radius: 8px;
    padding: 6px;
}
QMenu::item {
    padding: 6px 24px 6px 12px;
    border-radius: 4px;
}
QMenu::item:selected {
    background: %ACCENTSOFT%;
}
QMenu::separator {
    height: 1px;
    background: %BORDER%;
    margin: 5px 8px;
}

QStatusBar {
    background: %SURFACE%;
    border-top: 1px solid %BORDER%;
    color: %DIM%;
}
QStatusBar QLabel {
    color: %DIM%;
    padding: 0 8px;
    font-size: 9pt;
}

QScrollArea {
    background: transparent;
    border: none;
}
QScrollBar:vertical {
    background: transparent;
    width: 10px;
    margin: 2px;
}
QScrollBar::handle:vertical {
    background: %BORDER2%;
    border-radius: 5px;
    min-height: 28px;
}
QScrollBar::handle:vertical:hover {
    background: %ACCENT%;
}
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {
    height: 0;
}
QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical {
    background: transparent;
}
QScrollBar:horizontal {
    background: transparent;
    height: 10px;
    margin: 2px;
}
QScrollBar::handle:horizontal {
    background: %BORDER2%;
    border-radius: 5px;
    min-width: 28px;
}
QScrollBar::handle:horizontal:hover {
    background: %ACCENT%;
}
QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal {
    width: 0;
}
QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal {
    background: transparent;
}

QGroupBox {
    border: 1px solid %BORDER%;
    border-radius: 8px;
    margin-top: 14px;
    padding-top: 8px;
    font-weight: 600;
}
QGroupBox::title {
    subcontrol-origin: margin;
    left: 12px;
    padding: 0 5px;
    color: %DIM%;
}

QSplitter::handle {
    background: %BORDER%;
}
QSplitter::handle:horizontal {
    width: 1px;
}
QSplitter::handle:vertical {
    height: 1px;
}

QProgressBar {
    background: %SURFACE%;
    border: 1px solid %BORDER%;
    border-radius: 4px;
    text-align: center;
    height: 8px;
}
QProgressBar::chunk {
    background: %ACCENT%;
    border-radius: 3px;
}
)CSS")
        .replace(QStringLiteral("%BG%"), color(background()))
        .replace(QStringLiteral("%SURFACE%"), color(surface()))
        .replace(QStringLiteral("%SURFACE2%"), color(surfaceAlt()))
        .replace(QStringLiteral("%RAISED%"), color(raised()))
        .replace(QStringLiteral("%BORDER%"), color(border()))
        .replace(QStringLiteral("%BORDER2%"), color(borderStrong()))
        .replace(QStringLiteral("%TEXT%"), color(text()))
        .replace(QStringLiteral("%DIM%"), color(textDim()))
        .replace(QStringLiteral("%FAINT%"), color(textFaint()))
        .replace(QStringLiteral("%ACCENT%"), color(accent()))
        .replace(QStringLiteral("%ACCENTSOFT%"), color(accentSoft()))
        .replace(QStringLiteral("%PURPLE%"), color(purple()))
        .replace(QStringLiteral("%GREEN%"), color(green()))
        .replace(QStringLiteral("%YELLOW%"), color(yellow()))
        .replace(QStringLiteral("%RED%"), color(red()))
        .replace(QStringLiteral("%CYAN%"), color(cyan()));
}

} // namespace Theme
