// QQVia - native VIA-compatible keyboard configurator
// Copyright (C) 2026 QQVia contributors
// SPDX-License-Identifier: MIT

#include "mainwindow.h"

#include "keyboardview.h"
#include "keycodepicker.h"
#include "theme.h"
#include "uicommon.h"

#include "core/definitionstore.h"
#include "core/demo.h"
#include "core/hid.h"
#include "core/keycodes.h"
#include "core/macros.h"

#include <QAction>
#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QClipboard>
#include <QColorDialog>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QDockWidget>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStatusBar>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

namespace {

constexpr const char *kPageNames[] = {"keymap", "layout", "macros", "lighting", "tester", "settings"};
constexpr const char *kPageTitles[] = {"Keymap", "Layout", "Macros", "Lighting & Custom", "Tester", "Settings"};

QString pageNameForIndex(int index)
{
    if (index < 0 || index >= 6) {
        return QStringLiteral("keymap");
    }
    return QLatin1String(kPageNames[index]);
}

QFrame *newCard(QWidget *parent = nullptr)
{
    auto *card = new QFrame(parent);
    card->setObjectName(QStringLiteral("Card"));
    return card;
}

QLabel *newTitle(const QString &text, QWidget *parent = nullptr)
{
    auto *label = new QLabel(text, parent);
    label->setObjectName(QStringLiteral("pageTitle"));
    return label;
}

QLabel *newSubtitle(const QString &text, QWidget *parent = nullptr)
{
    auto *label = new QLabel(text, parent);
    label->setObjectName(QStringLiteral("pageSubtitle"));
    label->setWordWrap(true);
    return label;
}

QLabel *newSectionTitle(const QString &text, QWidget *parent = nullptr)
{
    auto *label = new QLabel(text, parent);
    label->setObjectName(QStringLiteral("sectionTitle"));
    return label;
}

QLabel *newHint(const QString &text, QWidget *parent = nullptr)
{
    auto *label = new QLabel(text, parent);
    label->setObjectName(QStringLiteral("hint"));
    label->setWordWrap(true);
    return label;
}

void clearLayout(QLayout *layout)
{
    while (QLayoutItem *item = layout->takeAt(0)) {
        if (QWidget *widget = item->widget()) {
            delete widget;
        } else if (QLayout *child = item->layout()) {
            clearLayout(child);
            delete child;
        }
        delete item;
    }
}

void applyPill(QLabel *label, const QString &text, bool good)
{
    if (!label) {
        return;
    }
    label->setText(text);
    label->setObjectName(good ? QStringLiteral("goodPill") : QStringLiteral("badPill"));
    label->style()->unpolish(label);
    label->style()->polish(label);
    label->update();
}

QString sanitizedFilename(const QString &name)
{
    QString base = name.toLower();
    base.replace(QRegularExpression(QStringLiteral("[^a-z0-9]+")), QStringLiteral("_"));
    base = base.trimmed();
    while (base.startsWith(QLatin1Char('_')) || base.endsWith(QLatin1Char('_'))) {
        base.remove(0, 1);
        if (base.endsWith(QLatin1Char('_'))) {
            base.chop(1);
        }
    }
    if (base.isEmpty()) {
        base = QStringLiteral("keyboard");
    }
    return base + QStringLiteral(".layout.json");
}

QByteArray byteString(int value, int width)
{
    QByteArray out;
    for (int i = width - 1; i >= 0; --i) {
        out.append(static_cast<char>((value >> (i * 8)) & 0xFF));
    }
    return out;
}

QString decodeLabelText(const QByteArray &value)
{
    const int terminator = value.indexOf('\0');
    const QByteArray bytes = terminator < 0 ? value : value.left(terminator);
    return QString::fromUtf8(bytes).trimmed();
}

void paintColorButton(QPushButton *button, int hue, int saturation)
{
    if (!button) {
        return;
    }
    const int h = qBound(0, qRound(hue * 359.0 / 255.0), 359);
    const QColor color = QColor::fromHsv(h, qBound(0, saturation, 255), 235);
    button->setStyleSheet(QStringLiteral("QPushButton { background: %1; border: 1px solid %2; "
                                         "border-radius: 6px; min-width: 56px; min-height: 26px; }")
                              .arg(color.name(), Theme::borderStrong().name()));
    button->setToolTip(QStringLiteral("Hue %1, saturation %2 (%3)").arg(hue).arg(saturation).arg(color.name()));
}

} // namespace

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    buildUi();
    buildActions();

    m_testerTimer = new QTimer(this);
    m_testerTimer->setInterval(60);
    connect(m_testerTimer, &QTimer::timeout, this, &MainWindow::onTesterTick);

    m_customSaveTimer = new QTimer(this);
    m_customSaveTimer->setSingleShot(true);
    m_customSaveTimer->setInterval(350);
    connect(m_customSaveTimer, &QTimer::timeout, this, &MainWindow::onCustomSaveTimeout);

    Via::setLogHandler([this](const QString &line) { appendLog(line); });
}

MainWindow::~MainWindow()
{
    Via::setLogHandler(nullptr);
}

void MainWindow::buildUi()
{
    setWindowTitle(QStringLiteral("QQVia"));
    resize(1380, 900);
    setMinimumSize(1080, 700);

    auto *central = new QWidget(this);
    auto *root = new QHBoxLayout(central);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // ── Sidebar ────────────────────────────────────────────────────────────
    auto *sidebar = new QFrame(central);
    sidebar->setObjectName(QStringLiteral("Sidebar"));
    sidebar->setFixedWidth(204);
    auto *sv = new QVBoxLayout(sidebar);
    sv->setContentsMargins(12, 14, 12, 12);
    sv->setSpacing(7);

    auto *brand = new QLabel(QStringLiteral("QQVia"), sidebar);
    brand->setStyleSheet(QStringLiteral("font-size: 18pt; font-weight: 700;"));
    sv->addWidget(brand);

    m_deviceCombo = new QComboBox(sidebar);
    m_deviceCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_deviceCombo->setMinimumContentsLength(12);
    m_deviceCombo->view()->setMinimumWidth(320);
    m_deviceCombo->setToolTip(QStringLiteral("Select a connected VIA keyboard, or the built-in demo."));
    sv->addWidget(m_deviceCombo);

    auto *deviceRow = new QHBoxLayout;
    deviceRow->setSpacing(6);
    m_connectionPill = new QLabel(QStringLiteral("Disconnected"), sidebar);
    m_connectionPill->setObjectName(QStringLiteral("badPill"));
    m_connectionPill->setAlignment(Qt::AlignCenter);
    deviceRow->addWidget(m_connectionPill, 1);
    auto *rescan = new QPushButton(QStringLiteral("Rescan"), sidebar);
    rescan->setObjectName(QStringLiteral("ghost"));
    rescan->setToolTip(QStringLiteral("Rescan hidraw devices (F5)"));
    deviceRow->addWidget(rescan);
    sv->addLayout(deviceRow);
    connect(rescan, &QPushButton::clicked, this, &MainWindow::onRescanDevices);

    m_nav = new QListWidget(sidebar);
    m_nav->setObjectName(QStringLiteral("Nav"));
    m_nav->setFocusPolicy(Qt::StrongFocus);
    m_nav->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    for (int i = 0; i < 6; ++i) {
        auto *item = new QListWidgetItem(QLatin1String(kPageTitles[i]), m_nav);
        item->setData(Qt::UserRole, i);
    }
    sv->addWidget(m_nav, 1);

    auto *version = new QLabel(QStringLiteral("QQVia %1").arg(QStringLiteral(QQVIA_VERSION)),
                               sidebar);
    version->setObjectName(QStringLiteral("tiny"));
    version->setWordWrap(true);
    sv->addWidget(version);

    root->addWidget(sidebar);

    // ── Main column ───────────────────────────────────────────────────────
    auto *main = new QWidget(central);
    auto *mv = new QVBoxLayout(main);
    mv->setContentsMargins(0, 0, 0, 0);
    mv->setSpacing(0);

    auto *topBar = new QFrame(main);
    topBar->setObjectName(QStringLiteral("TopBar"));
    topBar->setFixedHeight(52);
    auto *th = new QHBoxLayout(topBar);
    th->setContentsMargins(16, 6, 16, 6);
    th->setSpacing(8);

    auto *deviceLabels = new QVBoxLayout;
    deviceLabels->setSpacing(0);
    m_topDeviceName = new QLabel(QStringLiteral("No keyboard"), topBar);
    m_topDeviceName->setObjectName(QStringLiteral("deviceName"));
    m_topDeviceDetail = new QLabel(QStringLiteral("Connect a VIA keyboard to begin"), topBar);
    m_topDeviceDetail->setObjectName(QStringLiteral("tiny"));
    deviceLabels->addWidget(m_topDeviceName);
    deviceLabels->addWidget(m_topDeviceDetail);
    th->addLayout(deviceLabels);
    th->addStretch();

    auto addTopButton = [this, topBar, th](const QString &text, const QString &tip,
                                           void (MainWindow::*slot)()) {
        auto *button = new QPushButton(text, topBar);
        button->setObjectName(QStringLiteral("ghost"));
        button->setToolTip(tip);
        connect(button, &QPushButton::clicked, this, slot);
        th->addWidget(button);
        return button;
    };
    addTopButton(QStringLiteral("Save layout"), QStringLiteral("Save the keymap, macros and encoders (Ctrl+S)"),
                 &MainWindow::onSaveLayout);
    addTopButton(QStringLiteral("Load layout"), QStringLiteral("Load a .layout.json file (Ctrl+O)"),
                 &MainWindow::onLoadLayout);

    mv->addWidget(topBar);

    m_pages = new QStackedWidget(main);
    m_pages->addWidget(buildKeymapPage());
    m_pages->addWidget(buildLayoutPage());
    m_pages->addWidget(buildMacrosPage());
    m_pages->addWidget(buildLightingPage());
    m_pages->addWidget(buildTesterPage());
    m_pages->addWidget(buildSettingsPage());
    mv->addWidget(m_pages, 1);

    root->addWidget(main, 1);
    setCentralWidget(central);

    m_statusDevice = new QLabel(QStringLiteral("No device"), this);
    statusBar()->addPermanentWidget(m_statusDevice);
    statusBar()->showMessage(QStringLiteral("Ready."));

    m_logDock = new QDockWidget(QStringLiteral("Protocol frames"), this);
    m_logDock->setObjectName(QStringLiteral("ProtocolLog"));
    m_logDock->setAllowedAreas(Qt::BottomDockWidgetArea | Qt::TopDockWidgetArea);
    m_logEdit = new QPlainTextEdit(m_logDock);
    m_logEdit->setReadOnly(true);
    m_logEdit->setFont(Theme::monoFont(9));
    m_logEdit->setMaximumBlockCount(4000);
    m_logEdit->setPlaceholderText(QStringLiteral("VIA HID frames appear here. Toggle with Ctrl+L."));
    m_logDock->setWidget(m_logEdit);
    addDockWidget(Qt::BottomDockWidgetArea, m_logDock);
    m_logDock->hide();

    connect(m_nav, &QListWidget::currentRowChanged, this, [this](int row) {
        if (row >= 0 && m_pages) {
            showPageIndex(row);
        }
    });
    connect(m_deviceCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            &MainWindow::onDeviceChanged);

    m_layerGroup = new QButtonGroup(this);
    m_layerGroup->setExclusive(true);
    connect(m_layerGroup, &QButtonGroup::idClicked, this, &MainWindow::setLayer);

    showPageIndex(0);
}

void MainWindow::buildActions()
{
    QMenu *file = menuBar()->addMenu(QStringLiteral("&File"));
    auto *save = file->addAction(QStringLiteral("&Save layout…"));
    save->setShortcut(QKeySequence(QStringLiteral("Ctrl+S")));
    connect(save, &QAction::triggered, this, &MainWindow::onSaveLayout);
    auto *load = file->addAction(QStringLiteral("&Load layout…"));
    load->setShortcut(QKeySequence(QStringLiteral("Ctrl+O")));
    connect(load, &QAction::triggered, this, &MainWindow::onLoadLayout);
    file->addSeparator();
    auto *import = file->addAction(QStringLiteral("&Import keyboard definition…"));
    import->setShortcut(QKeySequence(QStringLiteral("Ctrl+I")));
    connect(import, &QAction::triggered, this, &MainWindow::onImportDefinition);
    auto *quit = file->addAction(QStringLiteral("&Quit"));
    quit->setShortcut(QKeySequence(QStringLiteral("Ctrl+Q")));
    connect(quit, &QAction::triggered, this, &QWidget::close);

    QMenu *device = menuBar()->addMenu(QStringLiteral("&Device"));
    auto *rescan = device->addAction(QStringLiteral("&Rescan devices"));
    rescan->setShortcut(QKeySequence(Qt::Key_F5));
    connect(rescan, &QAction::triggered, this, &MainWindow::onRescanDevices);
    auto *demo = device->addAction(QStringLiteral("Connect &demo keyboard"));
    connect(demo, &QAction::triggered, this, [this]() {
        QString error;
        if (!connectDemo(&error)) {
            reportError(QStringLiteral("Demo keyboard"), error);
        }
    });
    device->addSeparator();
    auto *reload = device->addAction(QStringLiteral("&Reload from keyboard"));
    reload->setShortcut(QKeySequence(QStringLiteral("Ctrl+R")));
    connect(reload, &QAction::triggered, this, &MainWindow::onReloadFromDevice);
    auto *reset = device->addAction(QStringLiteral("Reset &keymap…"));
    connect(reset, &QAction::triggered, this, &MainWindow::onResetKeymap);
    auto *eeprom = device->addAction(QStringLiteral("Reset &EEPROM…"));
    connect(eeprom, &QAction::triggered, this, &MainWindow::onEepromReset);
    auto *boot = device->addAction(QStringLiteral("Jump to &bootloader…"));
    connect(boot, &QAction::triggered, this, &MainWindow::onJumpToBootloader);

    QMenu *view = menuBar()->addMenu(QStringLiteral("&View"));
    for (int i = 0; i < 6; ++i) {
        auto *action = view->addAction(QLatin1String(kPageTitles[i]));
        action->setShortcut(QKeySequence(QStringLiteral("Ctrl+%1").arg(i + 1)));
        const QString name = QLatin1String(kPageNames[i]);
        connect(action, &QAction::triggered, this, [this, name]() { showPage(name); });
    }
    view->addSeparator();
    auto *logAction = view->addAction(QStringLiteral("Protocol &frame log"));
    logAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+L")));
    logAction->setCheckable(true);
    connect(logAction, &QAction::toggled, this, [this](bool checked) {
        if (m_logDock) {
            m_logDock->setVisible(checked);
        }
    });
    connect(m_logDock, &QDockWidget::visibilityChanged, logAction, &QAction::setChecked);
    auto *clearLog = view->addAction(QStringLiteral("&Clear frame log"));
    connect(clearLog, &QAction::triggered, this, [this]() {
        if (m_logEdit) {
            m_logEdit->clear();
        }
    });

    if (m_keymapView) {
        m_keymapView->setFocus(Qt::OtherFocusReason);
    }
}

QWidget *MainWindow::buildKeymapPage()
{
    auto *page = new QWidget;
    auto *v = new QVBoxLayout(page);
    v->setContentsMargins(16, 12, 16, 12);
    v->setSpacing(8);

    auto *header = new QHBoxLayout;
    header->setSpacing(10);
    header->addWidget(newTitle(QStringLiteral("Keymap")));
    header->addStretch();

    m_selectionLabel = new QLabel(QStringLiteral("Select a key to change its keycode."), page);
    m_selectionLabel->setObjectName(QStringLiteral("hint"));
    m_selectionLabel->setMinimumWidth(160);
    m_selectionLabel->setMaximumWidth(420);
    header->addWidget(m_selectionLabel);

    m_clearKeyButton = new QPushButton(QStringLiteral("Clear key"), page);
    m_clearKeyButton->setObjectName(QStringLiteral("ghost"));
    m_clearKeyButton->setToolTip(QStringLiteral("Assign KC_NO to the selected key"));
    m_clearKeyButton->setEnabled(false);
    header->addWidget(m_clearKeyButton);

    m_layerHost = new QWidget(page);
    m_layerLayout = new QHBoxLayout(m_layerHost);
    m_layerLayout->setContentsMargins(0, 0, 0, 0);
    m_layerLayout->setSpacing(4);
    m_layerLayout->addStretch();
    header->addWidget(m_layerHost);
    v->addLayout(header);

    m_keymapView = new KeyboardView(page);
    m_keymapView->setToolTip(QStringLiteral("Click to select. Arrows move, Enter opens the keycode palette, "
                                            "Shift+Enter selects the clockwise encoder direction."));
    v->addWidget(m_keymapView, 4);

    m_picker = new KeycodePicker(page);
    m_picker->setMinimumHeight(220);
    v->addWidget(m_picker, 3);

    connect(m_keymapView, &KeyboardView::selectionChanged, this, &MainWindow::onKeySelected);
    connect(m_keymapView, &KeyboardView::keyActivated, this, &MainWindow::onKeyActivated);
    connect(m_picker, &KeycodePicker::keycodeActivated, this, &MainWindow::onKeycodeChosen);
    connect(m_clearKeyButton, &QPushButton::clicked, this, &MainWindow::onClearKey);

    return page;
}

QWidget *MainWindow::buildLayoutPage()
{
    auto *page = new QWidget;
    auto *v = new QVBoxLayout(page);
    v->setContentsMargins(16, 12, 16, 12);
    v->setSpacing(8);

    v->addWidget(newTitle(QStringLiteral("Layout")));
    v->addWidget(newSubtitle(QStringLiteral(
        "Choose physical layout options such as split backspace or ISO enter. Changes are written to "
        "the keyboard immediately and keys that are not present are hidden.")));

    m_layoutView = new KeyboardView(page);
    m_layoutView->setToolTip(QStringLiteral("Layout preview. Select keys on the Keymap page."));
    v->addWidget(m_layoutView, 3);

    auto *card = newCard(page);
    auto *cv = new QVBoxLayout(card);
    cv->setContentsMargins(16, 12, 16, 14);
    cv->setSpacing(8);
    cv->addWidget(newSectionTitle(QStringLiteral("Layout options"), card));

    m_layoutHint = newHint(QStringLiteral("This keyboard has no layout options."), card);
    cv->addWidget(m_layoutHint);

    auto *scroll = new QScrollArea(card);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_layoutOptionsHost = new QWidget(scroll);
    m_layoutOptionsLayout = new QVBoxLayout(m_layoutOptionsHost);
    m_layoutOptionsLayout->setContentsMargins(2, 2, 2, 2);
    m_layoutOptionsLayout->setSpacing(7);
    scroll->setWidget(m_layoutOptionsHost);
    cv->addWidget(scroll, 1);
    v->addWidget(card, 2);

    return page;
}

QWidget *MainWindow::buildMacrosPage()
{
    auto *page = new QWidget;
    auto *v = new QVBoxLayout(page);
    v->setContentsMargins(16, 12, 16, 12);
    v->setSpacing(8);

    auto *header = new QHBoxLayout;
    auto *titles = new QVBoxLayout;
    titles->setSpacing(2);
    titles->addWidget(newTitle(QStringLiteral("Macros")));
    titles->addWidget(newSubtitle(QStringLiteral(
        "Write VIA macro expressions and send them to the keyboard. Macros update on the keyboard "
        "when you press Apply.")));
    header->addLayout(titles, 1);
    m_macroStatus = new QLabel(QStringLiteral("Not connected"), page);
    m_macroStatus->setObjectName(QStringLiteral("pill"));
    header->addWidget(m_macroStatus, 0, Qt::AlignTop);
    v->addLayout(header);

    auto *body = new QHBoxLayout;
    body->setSpacing(10);

    auto *left = newCard(page);
    left->setMinimumWidth(250);
    left->setMaximumWidth(340);
    auto *lv = new QVBoxLayout(left);
    lv->setContentsMargins(12, 12, 12, 12);
    lv->setSpacing(8);
    lv->addWidget(newSectionTitle(QStringLiteral("Macro slots"), left));
    m_macroList = new QListWidget(left);
    m_macroList->setObjectName(QStringLiteral("MacroList"));
    lv->addWidget(m_macroList, 1);
    body->addWidget(left);

    auto *right = newCard(page);
    auto *rv = new QVBoxLayout(right);
    rv->setContentsMargins(14, 12, 14, 12);
    rv->setSpacing(8);
    rv->addWidget(newSectionTitle(QStringLiteral("Expression"), right));

    m_macroEditor = new QPlainTextEdit(right);
    m_macroEditor->setFont(Theme::monoFont(10));
    m_macroEditor->setPlaceholderText(QStringLiteral("{KC_H}, {KC_I}, {100}, {KC_ENT}"));
    m_macroEditor->setMinimumHeight(170);
    rv->addWidget(m_macroEditor, 1);

    auto *syntax = newHint(
        QStringLiteral("Syntax: {KC_A} taps a key, {+KC_LCTL} holds it, {-KC_LCTL} releases it, "
                       "{KC_LCTL,KC_C} is a chord, {250} waits 250 ms, and plain text is typed. "
                       "Escape braces with \\{ and \\}."),
        right);
    rv->addWidget(syntax);

    m_macroPreview = newHint(QStringLiteral("Preview: —"), right);
    m_macroPreview->setTextInteractionFlags(Qt::TextSelectableByMouse);
    rv->addWidget(m_macroPreview);

    auto *buttons = new QHBoxLayout;
    buttons->setSpacing(8);
    m_macroApply = new QPushButton(QStringLiteral("Apply to keyboard"), right);
    m_macroApply->setObjectName(QStringLiteral("accent"));
    m_macroApply->setToolTip(QStringLiteral("Write all macro slots to the keyboard (Ctrl+Enter)"));
    m_macroInsert = new QPushButton(QStringLiteral("Insert keycode…"), right);
    m_macroClear = new QPushButton(QStringLiteral("Clear"), right);
    m_macroClear->setObjectName(QStringLiteral("ghost"));
    buttons->addWidget(m_macroApply);
    buttons->addWidget(m_macroInsert);
    buttons->addStretch();
    buttons->addWidget(m_macroClear);
    rv->addLayout(buttons);

    body->addWidget(right, 1);
    v->addLayout(body, 1);

    connect(m_macroList, &QListWidget::currentRowChanged, this, &MainWindow::onMacroSelected);
    connect(m_macroEditor, &QPlainTextEdit::textChanged, this, &MainWindow::onMacroEdited);
    connect(m_macroApply, &QPushButton::clicked, this, &MainWindow::onApplyMacro);
    connect(m_macroInsert, &QPushButton::clicked, this, &MainWindow::onInsertMacroKeycode);
    connect(m_macroClear, &QPushButton::clicked, this, &MainWindow::onClearMacro);

    auto *applyShortcut = new QAction(this);
    applyShortcut->setShortcut(QKeySequence(QStringLiteral("Ctrl+Return")));
    applyShortcut->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    addAction(applyShortcut);
    connect(applyShortcut, &QAction::triggered, this, &MainWindow::onApplyMacro);

    return page;
}

QWidget *MainWindow::buildLightingPage()
{
    auto *page = new QWidget;
    auto *v = new QVBoxLayout(page);
    v->setContentsMargins(16, 12, 16, 12);
    v->setSpacing(8);

    v->addWidget(newTitle(QStringLiteral("Lighting & Custom")));
    v->addWidget(newSubtitle(QStringLiteral(
        "Controls defined by this keyboard's VIA definition. Ranges, dropdowns, toggles, colors and "
        "custom actions are written straight to the device.")));

    auto *scroll = new QScrollArea(page);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_menuHost = new QWidget(scroll);
    m_menuLayout = new QVBoxLayout(m_menuHost);
    m_menuLayout->setContentsMargins(0, 0, 0, 0);
    m_menuLayout->setSpacing(10);
    scroll->setWidget(m_menuHost);
    v->addWidget(scroll, 1);

    return page;
}

QWidget *MainWindow::buildTesterPage()
{
    auto *page = new QWidget;
    auto *v = new QVBoxLayout(page);
    v->setContentsMargins(16, 12, 16, 12);
    v->setSpacing(8);

    auto *header = new QHBoxLayout;
    auto *titles = new QVBoxLayout;
    titles->setSpacing(2);
    titles->addWidget(newTitle(QStringLiteral("Tester")));
    titles->addWidget(newSubtitle(QStringLiteral(
        "Press keys on the physical keyboard. Keys stay highlighted after release so you can "
        "check every switch. Normal typing is unaffected while testing.")));
    header->addLayout(titles, 1);
    m_testerResetButton = new QPushButton(QStringLiteral("Reset marks"), page);
    m_testerResetButton->setToolTip(QStringLiteral("Clear the keys marked as already tested"));
    m_testerResetButton->setEnabled(false);
    header->addWidget(m_testerResetButton, 0, Qt::AlignTop);
    m_testerButton = new QPushButton(QStringLiteral("Start test"), page);
    m_testerButton->setObjectName(QStringLiteral("accent"));
    m_testerButton->setCheckable(true);
    m_testerButton->setToolTip(QStringLiteral("Start or stop the switch test (F6)"));
    header->addWidget(m_testerButton, 0, Qt::AlignTop);
    v->addLayout(header);

    m_testerView = new KeyboardView(page);
    m_testerView->setTesterMode(true);
    v->addWidget(m_testerView, 1);

    auto *legend = newHint(
        QStringLiteral("Bright green = pressed now · dim green = already tested. "
                       "Use Reset marks or restart the test to clear the highlights."),
        page);
    v->addWidget(legend);

    connect(m_testerButton, &QPushButton::toggled, this, &MainWindow::onTesterToggled);
    connect(m_testerResetButton, &QPushButton::clicked, this, [this]() {
        if (m_testerView) {
            m_testerView->clearPressedCells();
        }
    });

    auto *testerAction = new QAction(this);
    testerAction->setShortcut(QKeySequence(Qt::Key_F6));
    addAction(testerAction);
    connect(testerAction, &QAction::triggered, this, [this]() {
        if (m_testerButton) {
            m_testerButton->toggle();
        }
    });

    return page;
}

QWidget *MainWindow::buildSettingsPage()
{
    auto *page = new QWidget;
    auto *outer = new QVBoxLayout(page);
    outer->setContentsMargins(16, 12, 16, 12);
    outer->setSpacing(8);

    outer->addWidget(newTitle(QStringLiteral("Settings")));
    outer->addWidget(newSubtitle(
        QStringLiteral("Device information, definitions, permissions and keyboard shortcuts.")));

    auto *scroll = new QScrollArea(page);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *host = new QWidget(scroll);
    auto *v = new QVBoxLayout(host);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(8);

    // Device card.
    auto *deviceCard = newCard(host);
    auto *dv = new QVBoxLayout(deviceCard);
    dv->setContentsMargins(16, 12, 16, 14);
    dv->setSpacing(8);
    dv->addWidget(newSectionTitle(QStringLiteral("Device"), deviceCard));
    auto *deviceGrid = new QGridLayout;
    deviceGrid->setHorizontalSpacing(16);
    deviceGrid->setVerticalSpacing(5);
    auto addInfoRow = [deviceGrid, deviceCard](int row, const QString &key, QLabel *&value) {
        auto *keyLabel = new QLabel(key, deviceCard);
        keyLabel->setObjectName(QStringLiteral("hint"));
        keyLabel->setMinimumWidth(110);
        value = new QLabel(QStringLiteral("—"), deviceCard);
        value->setTextInteractionFlags(Qt::TextSelectableByMouse);
        value->setWordWrap(true);
        deviceGrid->addWidget(keyLabel, row, 0, Qt::AlignTop);
        deviceGrid->addWidget(value, row, 1);
    };
    addInfoRow(0, QStringLiteral("Keyboard"), m_settingsDevice);
    addInfoRow(1, QStringLiteral("Definition"), m_settingsDefinition);
    addInfoRow(2, QStringLiteral("Firmware"), m_settingsFirmware);
    addInfoRow(3, QStringLiteral("Uptime"), m_settingsUptime);
    dv->addLayout(deviceGrid);

    auto *deviceButtons = new QHBoxLayout;
    deviceButtons->setSpacing(8);
    auto *reloadButton = new QPushButton(QStringLiteral("Reload from keyboard"), deviceCard);
    auto *resetKeymap = new QPushButton(QStringLiteral("Reset keymap…"), deviceCard);
    resetKeymap->setObjectName(QStringLiteral("danger"));
    auto *resetEeprom = new QPushButton(QStringLiteral("Reset EEPROM…"), deviceCard);
    resetEeprom->setObjectName(QStringLiteral("danger"));
    auto *bootloader = new QPushButton(QStringLiteral("Bootloader…"), deviceCard);
    deviceButtons->addWidget(reloadButton);
    deviceButtons->addWidget(resetKeymap);
    deviceButtons->addWidget(resetEeprom);
    deviceButtons->addWidget(bootloader);
    deviceButtons->addStretch();
    dv->addLayout(deviceButtons);
    connect(reloadButton, &QPushButton::clicked, this, &MainWindow::onReloadFromDevice);
    connect(resetKeymap, &QPushButton::clicked, this, &MainWindow::onResetKeymap);
    connect(resetEeprom, &QPushButton::clicked, this, &MainWindow::onEepromReset);
    connect(bootloader, &QPushButton::clicked, this, &MainWindow::onJumpToBootloader);
    v->addWidget(deviceCard);

    // Definition card.
    auto *definitionCard = newCard(host);
    auto *defv = new QVBoxLayout(definitionCard);
    defv->setContentsMargins(16, 12, 16, 14);
    defv->setSpacing(8);
    defv->addWidget(newSectionTitle(QStringLiteral("Definitions"), definitionCard));
    defv->addWidget(newHint(
        QStringLiteral("QQVia bundles 2,032 VIA 3 keyboard definitions and matches them by VID and "
                       "PID. Import a manufacturer definition if your keyboard is missing."),
        definitionCard));
    auto *defButtons = new QHBoxLayout;
    defButtons->setSpacing(8);
    auto *importButton = new QPushButton(QStringLiteral("Import definition…"), definitionCard);
    auto *reloadDefs = new QPushButton(QStringLiteral("Reload definition index"), definitionCard);
    auto *loadFile = new QPushButton(QStringLiteral("Load definition for this device…"), definitionCard);
    defButtons->addWidget(importButton);
    defButtons->addWidget(reloadDefs);
    defButtons->addWidget(loadFile);
    defButtons->addStretch();
    defv->addLayout(defButtons);
    connect(importButton, &QPushButton::clicked, this, &MainWindow::onImportDefinition);
    connect(reloadDefs, &QPushButton::clicked, this, &MainWindow::onReloadDefinitions);
    connect(loadFile, &QPushButton::clicked, this, &MainWindow::onLoadDefinitionFile);
    v->addWidget(definitionCard);

    // Permissions card.
    auto *permissionCard = newCard(host);
    auto *pv = new QVBoxLayout(permissionCard);
    pv->setContentsMargins(16, 12, 16, 14);
    pv->setSpacing(8);
    pv->addWidget(newSectionTitle(QStringLiteral("Permissions (udev)"), permissionCard));
    pv->addWidget(newHint(
        QStringLiteral("QQVia talks to /dev/hidraw* directly and needs permission to open the raw "
                       "HID interface. QQVia never runs sudo. To install a rule, create the file "
                       "below as root, then reload udev and reconnect the keyboard:"),
        permissionCard));
    auto *ruleEdit = new QPlainTextEdit(permissionCard);
    ruleEdit->setReadOnly(true);
    ruleEdit->setFont(Theme::monoFont(9));
    ruleEdit->setMaximumHeight(112);
    ruleEdit->setPlainText(QStringLiteral(
        "# /etc/udev/rules.d/50-qqvia.rules\n"
        "KERNEL==\"hidraw*\", SUBSYSTEM==\"hidraw\", TAG+=\"uaccess\"\n"
        "\n"
        "# Fallback when systemd-logind/uaccess is unavailable:\n"
        "# KERNEL==\"hidraw*\", SUBSYSTEM==\"hidraw\", MODE=\"0660\", GROUP=\"input\"\n"
        "\n"
        "# sudo udevadm control --reload-rules\n"
        "# sudo udevadm trigger\n"));
    pv->addWidget(ruleEdit);
    auto *copyRule = new QPushButton(QStringLiteral("Copy rule and commands"), permissionCard);
    pv->addWidget(copyRule, 0, Qt::AlignLeft);
    connect(copyRule, &QPushButton::clicked, this, [this, ruleEdit]() {
        QApplication::clipboard()->setText(ruleEdit->toPlainText());
        setStatus(QStringLiteral("Copied the udev rule to the clipboard."));
    });
    v->addWidget(permissionCard);

    // Shortcuts card.
    auto *shortcutCard = newCard(host);
    auto *shv = new QVBoxLayout(shortcutCard);
    shv->setContentsMargins(16, 12, 16, 14);
    shv->setSpacing(6);
    shv->addWidget(newSectionTitle(QStringLiteral("Keyboard shortcuts"), shortcutCard));
    auto *shortcutGrid = new QGridLayout;
    shortcutGrid->setHorizontalSpacing(20);
    shortcutGrid->setVerticalSpacing(4);
    struct Shortcut {
        const char *keys;
        const char *action;
    };
    const Shortcut shortcuts[] = {
        {"Ctrl+1 … Ctrl+6", "Switch between pages"},
        {"Ctrl+K", "Focus the keycode search"},
        {"[ / ]", "Previous / next keymap layer"},
        {"Arrow keys", "Move between keys"},
        {"Enter / Space", "Activate the focused key"},
        {"Shift+Enter", "Select the clockwise direction of an encoder"},
        {"Ctrl+S / Ctrl+O", "Save / load a layout file"},
        {"Ctrl+R", "Read everything back from the keyboard"},
        {"Ctrl+L", "Show or hide the protocol frame log"},
        {"Ctrl+Enter", "Apply the current macro"},
        {"F5 / F6", "Rescan devices / toggle the tester"},
    };
    int shortcutRow = 0;
    for (const Shortcut &shortcut : shortcuts) {
        auto *keys = new QLabel(QString::fromUtf8(shortcut.keys), shortcutCard);
        keys->setFont(Theme::monoFont(9));
        keys->setStyleSheet(QStringLiteral("color: %1;").arg(Theme::accent().name()));
        auto *action = new QLabel(QString::fromUtf8(shortcut.action), shortcutCard);
        shortcutGrid->addWidget(keys, shortcutRow, 0);
        shortcutGrid->addWidget(action, shortcutRow, 1);
        ++shortcutRow;
    }
    shortcutGrid->setColumnStretch(1, 1);
    shv->addLayout(shortcutGrid);
    v->addWidget(shortcutCard);

    v->addStretch(1);
    scroll->setWidget(host);
    outer->addWidget(scroll, 1);
    return page;
}

// ── Devices and connection ─────────────────────────────────────────────────

void MainWindow::start(bool preferDemo)
{
    QString error;
    ensureDefinitionStore(&error);
    refreshDevices();

    int demoIndex = -1;
    int realIndex = -1;
    for (int i = 0; i < m_devices.size(); ++i) {
        if (m_devices.at(i).demo) {
            demoIndex = i;
        } else if (realIndex < 0) {
            realIndex = i;
        }
    }
    const int target = preferDemo ? demoIndex : (realIndex >= 0 ? realIndex : demoIndex);
    if (target < 0) {
        setStatus(QStringLiteral("No keyboard found. Connect a VIA keyboard or use the demo."));
        updateHeader();
        return;
    }
    {
        const QSignalBlocker blocker(m_deviceCombo);
        m_deviceCombo->setCurrentIndex(target);
    }
    m_autoConnect = false;
    QString connectError;
    if (!connectSelectedDevice(&connectError)) {
        setStatus(connectError);
    }
}

bool MainWindow::connectDemo(QString *error)
{
    refreshDevices();
    int demoIndex = -1;
    for (int i = 0; i < m_devices.size(); ++i) {
        if (m_devices.at(i).demo) {
            demoIndex = i;
            break;
        }
    }
    if (demoIndex < 0) {
        if (error) {
            *error = QStringLiteral("The demo transport is unavailable.");
        }
        return false;
    }
    {
        const QSignalBlocker blocker(m_deviceCombo);
        m_deviceCombo->setCurrentIndex(demoIndex);
    }
    m_autoConnect = false;
    return connectSelectedDevice(error);
}

bool MainWindow::connectDevicePath(const QString &path, QString *error)
{
    refreshDevices();
    for (int i = 0; i < m_devices.size(); ++i) {
        if (!m_devices.at(i).demo && m_devices.at(i).path == path) {
            {
                const QSignalBlocker blocker(m_deviceCombo);
                m_deviceCombo->setCurrentIndex(i);
            }
            m_autoConnect = false;
            return connectSelectedDevice(error);
        }
    }
    if (error) {
        *error = QStringLiteral("Device %1 is no longer connected.").arg(path);
    }
    return false;
}

bool MainWindow::connectSelectedDevice(QString *error)
{
    const int index = m_deviceCombo ? m_deviceCombo->currentIndex() : -1;
    if (index < 0 || index >= m_devices.size()) {
        if (error) {
            *error = QStringLiteral("No device is selected.");
        }
        return false;
    }
    const DeviceEntry entry = m_devices.at(index);

    if (m_client) {
        m_client->disconnect();
        m_client.reset();
    }
    m_definition = Definition();
    m_definitionPath.clear();
    m_definitionLabel.clear();
    m_definitionError.clear();
    m_keymap.clear();
    m_encoderValues.clear();
    m_options.clear();
    m_macros.clear();
    m_customValues.clear();
    m_showIfValues.clear();
    m_showIfWidgets.clear();
    m_layer = 0;
    m_layerCount = 0;
    m_rows = 0;
    m_cols = 0;
    m_encoderCount = 0;
    m_hasSelection = false;
    m_selRow = m_selCol = m_selEncoder = m_selDirection = -1;

    if (entry.demo) {
        m_client = std::make_unique<Via::Client>(std::make_unique<DemoTransport>());
    } else {
        m_client = std::make_unique<Via::Client>(std::make_unique<Hid::HidTransport>(entry.info));
    }

    QString connectError;
    if (!m_client->connect(&connectError)) {
        m_client.reset();
        updateHeader();
        updateSettingsPage();
        if (m_picker) {
            m_picker->setContext(Definition(), 13, 0);
        }
        if (error) {
            *error = QStringLiteral("Could not connect to %1: %2").arg(entry.name, connectError);
        }
        return false;
    }

    m_protocol = m_client->state().protocol;
    m_layerCount = m_client->state().layerCount;

    QString definitionError;
    if (!loadDefinitionForDevice(&definitionError)) {
        m_definitionError = definitionError;
        setStatus(definitionError);
    }
    loadStateFromDevice();
    updateHeader();
    updateSettingsPage();

    if (error) {
        error->clear();
    }
    return true;
}

void MainWindow::refreshDevices()
{
    QString previousPath;
    bool previousDemo = false;
    if (m_deviceCombo && m_deviceCombo->currentIndex() >= 0 &&
        m_deviceCombo->currentIndex() < m_devices.size()) {
        previousPath = m_devices.at(m_deviceCombo->currentIndex()).path;
        previousDemo = m_devices.at(m_deviceCombo->currentIndex()).demo;
    }

    m_devices.clear();

    DemoTransport demo;
    const DeviceDescriptor demoDescriptor = demo.descriptor();
    DeviceEntry demoEntry;
    demoEntry.demo = true;
    demoEntry.path = QStringLiteral("demo");
    demoEntry.name = demoDescriptor.name;
    demoEntry.vendorId = demoDescriptor.vendorId;
    demoEntry.productId = demoDescriptor.productId;
    m_devices.append(demoEntry);

    for (const HidDeviceInfo &info : Hid::enumerate()) {
        if (!info.rawHid) {
            continue;
        }
        DeviceEntry entry;
        entry.path = info.path;
        entry.name = info.name.isEmpty() ? info.path : info.name;
        entry.vendorId = info.vendorId;
        entry.productId = info.productId;
        entry.demo = false;
        entry.info = info;
        m_devices.append(entry);
    }

    const QSignalBlocker blocker(m_deviceCombo);
    m_deviceCombo->clear();
    int restore = -1;
    for (int i = 0; i < m_devices.size(); ++i) {
        const DeviceEntry &entry = m_devices.at(i);
        const QString text = entry.name;
        m_deviceCombo->addItem(text, i);
        const QString tip = entry.demo
            ? QStringLiteral("Built-in demo keyboard")
            : QStringLiteral("%1 · %2").arg(entry.path, formatVidPid(entry.vendorId, entry.productId));
        m_deviceCombo->setItemData(i, tip, Qt::ToolTipRole);
        if ((previousDemo && entry.demo) || (!previousPath.isEmpty() && !entry.demo && entry.path == previousPath)) {
            restore = i;
        }
    }
    if (restore < 0) {
        restore = m_devices.size() > 1 ? 1 : 0;
    }
    m_deviceCombo->setCurrentIndex(restore);
}

void MainWindow::onDeviceChanged(int index)
{
    if (m_autoConnect || index < 0) {
        return;
    }
    QString error;
    if (!connectSelectedDevice(&error)) {
        setStatus(error);
    }
}

void MainWindow::onRescanDevices()
{
    const QString previous = m_client && !isDemo() ? m_client->descriptor().path : QString();
    refreshDevices();
    QString error;
    if (!previous.isEmpty()) {
        bool found = false;
        for (int i = 0; i < m_devices.size(); ++i) {
            if (m_devices.at(i).path == previous) {
                const QSignalBlocker blocker(m_deviceCombo);
                m_deviceCombo->setCurrentIndex(i);
                found = true;
                break;
            }
        }
        if (!found) {
            setStatus(QStringLiteral("The previous keyboard is no longer connected."));
        }
    }
    if (!connectSelectedDevice(&error)) {
        setStatus(error);
    } else {
        setStatus(QStringLiteral("Device list refreshed."));
    }
}

void MainWindow::disconnectDevice()
{
    if (m_client) {
        m_client->disconnect();
        m_client.reset();
    }
    updateHeader();
}

bool MainWindow::isDemo() const
{
    return m_client && m_client->descriptor().demo;
}

void MainWindow::ensureDefinitionStore(QString *error)
{
    DefinitionStore &store = DefinitionStore::instance();
    if (!store.isLoaded()) {
        QString storeError;
        if (!store.load(&storeError)) {
            if (error) {
                *error = storeError;
            }
            return;
        }
    }
    if (error) {
        error->clear();
    }
}

bool MainWindow::loadDefinitionForDevice(QString *error)
{
    DefinitionStore &store = DefinitionStore::instance();
    QString storeError;
    ensureDefinitionStore(&storeError);
    const QJsonObject menus = store.isLoaded() ? store.builtinMenus() : loadBuiltinMenus();

    Definition definition;
    QString path;
    QString label;
    if (isDemo()) {
        QString parseError;
        definition = Definition::fromFile(QStringLiteral(":/data/demo.json"), menus, &parseError);
#ifdef QQVIA_SOURCE_DIR
        if (!definition.valid) {
            definition = Definition::fromFile(QString::fromUtf8(QQVIA_SOURCE_DIR) +
                                                   QStringLiteral("/data/demo.json"),
                                               menus, &parseError);
        }
#endif
        if (!definition.valid) {
            if (error) {
                *error = QStringLiteral("The bundled demo definition could not be loaded: %1")
                             .arg(parseError);
            }
            return false;
        }
        path = QStringLiteral(":/data/demo.json");
        label = QStringLiteral("Bundled demo definition");
    } else {
        if (!store.isLoaded()) {
            if (error) {
                *error = QStringLiteral("The keyboard definition index is unavailable: %1").arg(storeError);
            }
            return false;
        }
        const DeviceDescriptor descriptor = m_client->descriptor();
        const QVector<DefinitionEntry> matches =
            store.matches(descriptor.vendorId, descriptor.productId);
        if (matches.isEmpty()) {
            if (error) {
                *error = QStringLiteral("No VIA definition found for %1 (%2). Use Settings → "
                                        "Import definition to add one.")
                             .arg(descriptor.name,
                                  formatVidPid(descriptor.vendorId, descriptor.productId));
            }
            return false;
        }
        const DefinitionEntry *chosen = &matches.first();
        for (const DefinitionEntry &entry : matches) {
            if (entry.path == m_definitionPath) {
                chosen = &entry;
                break;
            }
        }
        QString parseError;
        definition = store.load(*chosen, &parseError);
        if (!definition.valid) {
            if (error) {
                *error = QStringLiteral("Could not load %1: %2").arg(chosen->name, parseError);
            }
            return false;
        }
        path = chosen->path;
        label = chosen->user ? QStringLiteral("%1 (imported)").arg(definition.name)
                             : QStringLiteral("%1 (bundled)").arg(definition.name);
    }

    m_definition = definition;
    m_definitionPath = path;
    m_definitionLabel = label;
    m_definitionError.clear();
    m_rows = definition.rows;
    m_cols = definition.cols;
    m_encoderCount = encoderCountFromDefinition();
    if (error) {
        error->clear();
    }
    return true;
}

bool MainWindow::loadDefinitionPath(const QString &path, QString *error)
{
    DefinitionStore &store = DefinitionStore::instance();
    ensureDefinitionStore(nullptr);
    const QJsonObject menus = store.isLoaded() ? store.builtinMenus() : loadBuiltinMenus();
    QString parseError;
    const Definition definition = Definition::fromFile(path, menus, &parseError);
    if (!definition.valid) {
        if (error) {
            *error = QStringLiteral("Could not load %1: %2").arg(path, parseError);
        }
        return false;
    }
    if (m_client && !isDemo()) {
        const DeviceDescriptor descriptor = m_client->descriptor();
        if (definition.vendorId != descriptor.vendorId || definition.productId != descriptor.productId) {
            if (error) {
                *error = QStringLiteral("%1 is for %2, but the connected keyboard is %3.")
                             .arg(QFileInfo(path).fileName(),
                                  formatVidPid(definition.vendorId, definition.productId),
                                  formatVidPid(descriptor.vendorId, descriptor.productId));
            }
            return false;
        }
    }
    m_definition = definition;
    m_definitionPath = path;
    m_definitionLabel = QFileInfo(path).fileName();
    m_definitionError.clear();
    m_rows = definition.rows;
    m_cols = definition.cols;
    m_encoderCount = encoderCountFromDefinition();
    if (error) {
        error->clear();
    }
    return true;
}

bool MainWindow::loadDefinitionFile(const QString &path, QString *error)
{
    if (!loadDefinitionPath(path, error)) {
        return false;
    }
    loadStateFromDevice();
    return true;
}

int MainWindow::encoderCountFromDefinition() const
{
    int maximum = -1;
    auto consider = [&maximum](const LayoutKey &key) {
        if (key.encoder >= 0) {
            maximum = qMax(maximum, key.encoder);
        }
    };
    for (const LayoutKey &key : m_definition.layout.keys) {
        consider(key);
    }
    for (auto it = m_definition.layout.optionKeys.cbegin();
         it != m_definition.layout.optionKeys.cend(); ++it) {
        for (auto option = it.value().cbegin(); option != it.value().cend(); ++option) {
            for (const LayoutKey &key : option.value()) {
                consider(key);
            }
        }
    }
    return maximum + 1;
}

void MainWindow::loadStateFromDevice()
{
    if (!m_client) {
        return;
    }
    m_loading = true;

    if (m_definition.valid) {
        m_layerCount = qMax(1, m_client->state().layerCount);
        QString readError;
        QVector<QVector<quint16>> keymap;
        if (m_client->readKeymap(m_rows, m_cols, m_layerCount, &keymap, &readError)) {
            m_keymap = keymap;
        } else {
            m_keymap.clear();
            for (int layer = 0; layer < m_layerCount; ++layer) {
                QVector<quint16> zeros(m_rows * m_cols, 0);
                m_keymap.append(zeros);
            }
            setStatus(QStringLiteral("Could not read the keymap: %1").arg(readError));
        }
        for (QVector<quint16> &layer : m_keymap) {
            if (layer.size() < m_rows * m_cols) {
                layer.resize(m_rows * m_cols);
            }
        }

        readEncoders();

        if (!m_definition.layoutLabels.isEmpty()) {
            quint32 packed = 0;
            QString optionsError;
            if (m_client->readLayoutOptions(&packed, &optionsError)) {
                m_options = UiCommon::unpackLayoutOptions(m_definition, packed);
            } else {
                m_options.clear();
                setStatus(QStringLiteral("Could not read layout options: %1").arg(optionsError));
            }
        } else {
            m_options.clear();
        }

        QString macroError;
        if (!readMacrosFromDevice(&macroError)) {
            setStatus(QStringLiteral("Could not read macros: %1").arg(macroError));
        }
    } else {
        m_keymap.clear();
        m_encoderValues.clear();
        m_macros.clear();
        m_options.clear();
        m_layerCount = 0;
    }

    m_layer = qBound(0, m_layer, qMax(0, m_layerCount - 1));
    m_loading = false;
    rebuildForDefinition();
}

void MainWindow::readEncoders()
{
    m_encoderValues.clear();
    if (!m_client || m_encoderCount <= 0 || m_layerCount <= 0) {
        return;
    }
    m_encoderValues.reserve(m_layerCount);
    for (int layer = 0; layer < m_layerCount; ++layer) {
        QVector<QPair<quint16, quint16>> values;
        values.reserve(m_encoderCount);
        for (int encoder = 0; encoder < m_encoderCount; ++encoder) {
            quint16 ccw = 0;
            quint16 cw = 0;
            QString error;
            if (!m_client->readEncoder(layer, encoder, false, &ccw, &error)) {
                ccw = 0;
            }
            if (!m_client->readEncoder(layer, encoder, true, &cw, &error)) {
                cw = 0;
            }
            values.append(qMakePair(ccw, cw));
        }
        m_encoderValues.append(values);
    }
}

void MainWindow::rebuildForDefinition()
{
    m_loading = true;
    if (m_picker) {
        m_picker->setContext(m_definition, m_protocol,
                             m_client ? m_client->state().macroCount : 0);
    }
    rebuildLayerButtons();
    rebuildLayoutOptions();
    rebuildMacroList();
    rebuildMenus();
    refreshKeyViews();
    updateSelectionUi();
    updateSettingsPage();
    updateHeader();
    m_loading = false;
}

void MainWindow::updateHeader()
{
    QString name = QStringLiteral("No keyboard");
    QString detail = QStringLiteral("Connect a VIA keyboard to begin");
    if (m_client) {
        name = m_definition.valid ? m_definition.name : m_client->descriptor().name;
        detail = QStringLiteral("Protocol %1 · %2 layers")
                     .arg(Via::Client::protocolName(m_protocol))
                     .arg(m_layerCount);
        if (m_definition.valid) {
            detail += QStringLiteral(" · %1")
                          .arg(formatVidPid(m_definition.vendorId, m_definition.productId));
        } else if (!m_definitionError.isEmpty()) {
            detail = QStringLiteral("No matching definition · Protocol %1").arg(m_protocol);
        }
        if (isDemo()) {
            detail = QStringLiteral("Demo keyboard · ") + detail;
        }
    }
    if (m_topDeviceName) {
        m_topDeviceName->setText(name);
    }
    if (m_topDeviceDetail) {
        m_topDeviceDetail->setText(detail);
    }
    setWindowTitle(QStringLiteral("QQVia — %1").arg(name));

    if (m_sidebarDevice) {
        if (m_client) {
            m_sidebarDevice->setText(m_definition.valid ? m_definitionLabel : m_definitionError);
        } else {
            m_sidebarDevice->setText(QStringLiteral("No keyboard connected"));
        }
    }
    applyPill(m_connectionPill,
              m_client ? (isDemo() ? QStringLiteral("Demo") : QStringLiteral("Connected"))
                       : QStringLiteral("Disconnected"),
              m_client != nullptr);
    if (m_connectionPill) {
        m_connectionPill->setToolTip(
            m_client ? (isDemo() ? QStringLiteral("Connected to the built-in demo keyboard")
                                 : QStringLiteral("Connected to a VIA keyboard over raw HID"))
                     : QStringLiteral("No keyboard connected"));
    }
    if (m_statusDevice) {
        m_statusDevice->setText(m_client ? QStringLiteral("Protocol %1 · %2 layers · %3 encoders")
                                               .arg(m_protocol)
                                               .arg(m_layerCount)
                                               .arg(m_encoderCount)
                                         : QStringLiteral("No device"));
    }
}

void MainWindow::rebuildLayerButtons()
{
    if (!m_layerLayout) {
        return;
    }
    clearLayout(m_layerLayout);
    m_layerButtons.clear();
    if (m_layerCount <= 0) {
        if (m_layerHost) {
            m_layerHost->setVisible(false);
        }
        return;
    }
    if (m_layerHost) {
        m_layerHost->setVisible(true);
    }
    for (int layer = 0; layer < m_layerCount; ++layer) {
        auto *button = new QPushButton(QString::number(layer), m_layerHost);
        button->setObjectName(QStringLiteral("layerButton"));
        button->setCheckable(true);
        button->setToolTip(QStringLiteral("Layer %1").arg(layer));
        m_layerGroup->addButton(button, layer);
        m_layerLayout->addWidget(button);
        m_layerButtons.append(button);
    }
    m_layerLayout->addStretch(1);
    updateLayerButtons();
}

void MainWindow::updateLayerButtons()
{
    for (int i = 0; i < m_layerButtons.size(); ++i) {
        const QSignalBlocker blocker(m_layerButtons.at(i));
        m_layerButtons.at(i)->setChecked(i == m_layer);
    }
}

void MainWindow::setLayer(int layer)
{
    if (m_layerCount <= 0) {
        return;
    }
    const int clamped = qBound(0, layer, m_layerCount - 1);
    if (m_layer == clamped) {
        updateLayerButtons();
        return;
    }
    m_layer = clamped;
    updateLayerButtons();
    updateLayerData();
    updateSelectionUi();
}

void MainWindow::refreshKeyViews()
{
    const QStringList customNames = m_definition.customKeycodeNames();
    QStringList macroNames;
    const int macroCount = m_client ? m_client->state().macroCount : 0;
    for (int i = 0; i < macroCount; ++i) {
        macroNames << QStringLiteral("M%1").arg(i);
    }
    for (KeyboardView *view : {m_keymapView, m_layoutView, m_testerView}) {
        if (!view) {
            continue;
        }
        view->setDefinition(m_definition);
        view->setNames(customNames, macroNames);
        view->setOptions(m_options);
        view->setLayerData(m_keymap.value(m_layer), m_layer, m_protocol);
        view->setEncoderValues(QMap<int, QPair<quint16, quint16>>());
    }
    updateLayerData();
}

void MainWindow::updateLayerData()
{
    QMap<int, QPair<quint16, quint16>> encoders;
    if (m_layer >= 0 && m_layer < m_encoderValues.size()) {
        const QVector<QPair<quint16, quint16>> &values = m_encoderValues.at(m_layer);
        for (int i = 0; i < values.size(); ++i) {
            encoders.insert(i, values.at(i));
        }
    }
    for (KeyboardView *view : {m_keymapView, m_layoutView, m_testerView}) {
        if (!view) {
            continue;
        }
        view->setLayerData(m_keymap.value(m_layer), m_layer, m_protocol);
        view->setEncoderValues(encoders);
    }
}

void MainWindow::onKeySelected(int row, int col, int encoder, int direction)
{
    m_hasSelection = true;
    m_selRow = row;
    m_selCol = col;
    m_selEncoder = encoder;
    m_selDirection = direction;
    updateSelectionUi();
}

void MainWindow::onKeyActivated(int row, int col, int encoder, int direction)
{
    onKeySelected(row, col, encoder, direction);
    if (!m_hasSelection) {
        return;
    }
    if (m_picker) {
        m_picker->setFocus(Qt::OtherFocusReason);
    }
}

void MainWindow::selectMatrixKey(int row, int col)
{
    if (m_keymapView) {
        m_keymapView->selectMatrixKey(row, col);
        m_keymapView->setFocus(Qt::OtherFocusReason);
    }
}

void MainWindow::selectEncoder(int index, int direction)
{
    if (m_keymapView) {
        m_keymapView->selectEncoder(index, qBound(0, direction, 1));
        m_keymapView->setFocus(Qt::OtherFocusReason);
    }
}

int MainWindow::selectedIndex() const
{
    if (!m_hasSelection || m_selRow < 0 || m_selCol < 0) {
        return -1;
    }
    return m_selRow * qMax(1, m_cols) + m_selCol;
}

quint16 MainWindow::selectedValue() const
{
    if (!m_hasSelection) {
        return 0xFFFF;
    }
    if (m_selEncoder >= 0) {
        if (m_layer < 0 || m_layer >= m_encoderValues.size()) {
            return 0xFFFF;
        }
        const QVector<QPair<quint16, quint16>> &values = m_encoderValues.at(m_layer);
        if (m_selEncoder >= values.size()) {
            return 0xFFFF;
        }
        return m_selDirection == 1 ? values.at(m_selEncoder).second : values.at(m_selEncoder).first;
    }
    const int index = selectedIndex();
    if (m_layer < 0 || m_layer >= m_keymap.size()) {
        return 0xFFFF;
    }
    const QVector<quint16> &layer = m_keymap.at(m_layer);
    if (index < 0 || index >= layer.size()) {
        return 0xFFFF;
    }
    return layer.at(index);
}

void MainWindow::updateSelectionUi()
{
    // Drop selections that are not part of the visible layout.
    if (m_hasSelection && m_selEncoder < 0) {
        bool visible = false;
        for (const LayoutKey &key : m_definition.layout.visibleKeys(m_options)) {
            if (!key.isEncoder() && key.row == m_selRow && key.col == m_selCol) {
                visible = true;
                break;
            }
        }
        if (!visible) {
            m_hasSelection = false;
            m_selRow = m_selCol = -1;
        }
    }
    if (m_hasSelection && m_selEncoder >= m_encoderCount) {
        m_hasSelection = false;
        m_selEncoder = -1;
    }

    const quint16 value = selectedValue();
    if (!m_hasSelection || value == 0xFFFF) {
        if (m_picker) {
            m_picker->setCurrent(0xFFFF);
        }
        if (m_selectionLabel) {
            m_selectionLabel->setText(QStringLiteral("Select a key to change its keycode."));
        }
        if (m_clearKeyButton) {
            m_clearKeyButton->setEnabled(false);
        }
        return;
    }

    const KeycodeDatabase &db = KeycodeDatabase::instance();
    QStringList customNames = m_definition.customKeycodeNames();
    QStringList macroNames;
    const int macroCount = m_client ? m_client->state().macroCount : 0;
    for (int i = 0; i < macroCount; ++i) {
        macroNames << QStringLiteral("M%1").arg(i);
    }
    const QString label = db.label(value, m_protocol, customNames, macroNames);

    if (m_picker) {
        m_picker->setCurrent(value);
    }
    if (m_clearKeyButton) {
        m_clearKeyButton->setEnabled(true);
    }
    if (m_selectionLabel) {
        if (m_selEncoder >= 0) {
            m_selectionLabel->setText(QStringLiteral("Encoder %1 · %2 · %3")
                                          .arg(m_selEncoder)
                                          .arg(m_selDirection == 1 ? QStringLiteral("clockwise")
                                                                  : QStringLiteral("counter-clockwise"))
                                          .arg(label));
        } else {
            m_selectionLabel->setText(QStringLiteral("Row %1, column %2 · %3")
                                          .arg(m_selRow)
                                          .arg(m_selCol)
                                          .arg(label));
        }
    }
}

void MainWindow::onClearKey()
{
    if (!m_hasSelection) {
        return;
    }
    onKeycodeChosen(0);
}

void MainWindow::onKeycodeChosen(quint16 value)
{
    if (!m_client || !m_hasSelection) {
        setStatus(QStringLiteral("Select a key on the keyboard first."));
        return;
    }
    QString error;
    if (m_selEncoder >= 0) {
        if (m_layer < 0 || m_layer >= m_encoderValues.size() ||
            m_selEncoder >= m_encoderValues.at(m_layer).size()) {
            setStatus(QStringLiteral("That encoder is not available on this layer."));
            return;
        }
        const bool clockwise = m_selDirection == 1;
        if (!m_client->writeEncoder(m_layer, m_selEncoder, clockwise, value, &error)) {
            reportError(QStringLiteral("Encoder"), error);
            return;
        }
        QPair<quint16, quint16> &pair = m_encoderValues[m_layer][m_selEncoder];
        if (clockwise) {
            pair.second = value;
        } else {
            pair.first = value;
        }
    } else {
        const int index = selectedIndex();
        if (m_layer < 0 || m_layer >= m_keymap.size() || index < 0 ||
            index >= m_keymap.at(m_layer).size()) {
            setStatus(QStringLiteral("That key is not available on this layer."));
            return;
        }
        if (!m_client->writeKeycode(m_layer, m_selRow, m_selCol, value, &error)) {
            reportError(QStringLiteral("Keymap"), error);
            return;
        }
        m_keymap[m_layer][index] = value;
    }

    updateLayerData();
    updateSelectionUi();
    const QString label = KeycodeDatabase::instance().label(
        value, m_protocol, m_definition.customKeycodeNames(), QStringList());
    setStatus(QStringLiteral("Assigned %1.").arg(label));
}

void MainWindow::applyKeycode(quint16 value)
{
    onKeycodeChosen(value);
}

quint16 MainWindow::dialogKeycode(const QString &title, quint16 current)
{
    QDialog dialog(this);
    dialog.setWindowTitle(title);
    dialog.resize(960, 680);
    auto *layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(12, 12, 12, 12);
    auto *picker = new KeycodePicker(&dialog);
    picker->setContext(m_definition, m_protocol, m_client ? m_client->state().macroCount : 0);
    picker->setCurrent(current);
    layout->addWidget(picker, 1);
    auto *cancel = new QPushButton(QStringLiteral("Cancel"), &dialog);
    layout->addWidget(cancel, 0, Qt::AlignRight);
    connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);

    quint16 result = current;
    connect(picker, &KeycodePicker::keycodeActivated, &dialog,
            [&dialog, &result](quint16 value) {
                result = value;
                dialog.accept();
            });
    if (dialog.exec() == QDialog::Accepted) {
        return result;
    }
    return current;
}

// ── Layout options ─────────────────────────────────────────────────────────

void MainWindow::rebuildLayoutOptions()
{
    if (!m_layoutOptionsLayout) {
        return;
    }
    clearLayout(m_layoutOptionsLayout);

    const int groups = UiCommon::layoutGroupCount(m_definition);
    int rendered = 0;
    for (int group = 0; group < groups; ++group) {
        const int choices = UiCommon::layoutChoiceCount(m_definition, group);
        if (choices <= 0) {
            continue;
        }
        const QVector<QString> labels = m_definition.layoutLabels.at(group);
        auto *row = new QWidget(m_layoutOptionsHost);
        auto *h = new QHBoxLayout(row);
        h->setContentsMargins(0, 0, 0, 0);
        h->setSpacing(12);
        auto *label = new QLabel(labels.value(0), row);
        label->setMinimumWidth(190);
        label->setWordWrap(true);
        h->addWidget(label);
        auto *combo = new QComboBox(row);
        for (int choice = 0; choice < choices; ++choice) {
            combo->addItem(labels.value(choice + 1), choice);
        }
        combo->setCurrentIndex(qBound(0, m_options.value(group, 0), choices - 1));
        combo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        h->addWidget(combo, 1);
        {
            const QSignalBlocker blocker(combo);
            combo->setCurrentIndex(qBound(0, m_options.value(group, 0), choices - 1));
        }
        connect(combo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
                [this, group](int choice) {
                    if (m_loading) {
                        return;
                    }
                    m_options[group] = choice;
                    if (m_client) {
                        QString error;
                        if (!m_client->writeLayoutOptions(
                                UiCommon::packLayoutOptions(m_definition, m_options), &error)) {
                            setStatus(QStringLiteral("Could not write layout options: %1").arg(error));
                        }
                    }
                    refreshKeyViews();
                    updateSelectionUi();
                    updateSettingsPage();
                    setStatus(QStringLiteral("Layout option updated."));
                });
        m_layoutOptionsLayout->addWidget(row);
        ++rendered;
    }

    if (m_layoutHint) {
        if (rendered == 0) {
            m_layoutHint->setText(QStringLiteral("This keyboard has no layout options."));
            m_layoutHint->setVisible(true);
        } else {
            m_layoutHint->setText(QStringLiteral("%1 layout option group%2. Changes apply immediately.")
                                      .arg(rendered)
                                      .arg(rendered == 1 ? QString() : QStringLiteral("s")));
            m_layoutHint->setVisible(true);
        }
    }
    m_layoutOptionsLayout->addStretch(1);
}

// ── Macros ─────────────────────────────────────────────────────────────────

bool MainWindow::readMacrosFromDevice(QString *error)
{
    m_macros.clear();
    m_macroDirty = false;
    if (!m_client || !m_client->state().macrosSupported || m_client->state().macroCount <= 0) {
        return true;
    }
    QByteArray buffer = m_client->readMacroBuffer(error);
    if (buffer.isEmpty()) {
        if (error && !error->isEmpty()) {
            return false;
        }
        buffer = QByteArray(m_client->state().macroBufferSize, 0);
    }
    m_macros = Macros::parseBuffer(buffer, m_protocol, m_client->state().macroCount,
                                   KeycodeDatabase::instance());
    while (m_macros.size() < m_client->state().macroCount) {
        m_macros.append(MacroSequence());
    }
    if (m_macros.size() > m_client->state().macroCount) {
        m_macros.resize(m_client->state().macroCount);
    }
    return true;
}

bool MainWindow::writeMacrosToDevice(QString *error)
{
    if (!m_client) {
        if (error) {
            *error = QStringLiteral("No keyboard is connected.");
        }
        return false;
    }
    if (!m_client->state().macrosSupported) {
        if (error) {
            *error = QStringLiteral("This keyboard does not support macros.");
        }
        return false;
    }
    const QByteArray buffer = Macros::toBuffer(m_macros, m_protocol, KeycodeDatabase::instance());
    if (buffer.size() > m_client->state().macroBufferSize) {
        if (error) {
            *error = QStringLiteral("The macros need %1 bytes but the keyboard only has %2.")
                         .arg(buffer.size())
                         .arg(m_client->state().macroBufferSize);
        }
        return false;
    }
    if (!m_client->writeMacroBuffer(buffer, error)) {
        return false;
    }
    m_macroDirty = false;
    return true;
}

void MainWindow::rebuildMacroList()
{
    if (!m_macroList) {
        return;
    }
    const QSignalBlocker blocker(m_macroList);
    m_macroList->clear();
    const bool supported = m_client && m_client->state().macrosSupported &&
                           m_client->state().macroCount > 0;
    m_macroList->setEnabled(supported);
    if (m_macroEditor) {
        m_macroEditor->setEnabled(supported);
    }
    if (m_macroApply) {
        m_macroApply->setEnabled(supported);
    }
    if (m_macroInsert) {
        m_macroInsert->setEnabled(supported);
    }
    if (m_macroClear) {
        m_macroClear->setEnabled(supported);
    }

    if (!supported) {
        m_currentMacro = -1;
        m_macroList->addItem(QStringLiteral("Macros are not supported by this keyboard."));
        if (m_macroEditor) {
            const QSignalBlocker editorBlocker(m_macroEditor);
            m_macroEditor->clear();
            m_macroEditor->setPlaceholderText(QStringLiteral("No macro support."));
        }
        if (m_macroPreview) {
            m_macroPreview->setText(QStringLiteral("Preview: —"));
        }
        if (m_macroStatus) {
            m_macroStatus->setText(QStringLiteral("Macros unavailable"));
        }
        return;
    }

    if (m_macroEditor) {
        m_macroEditor->setPlaceholderText(QStringLiteral("{KC_H}, {KC_I}, {100}, {KC_ENT}"));
    }
    for (int i = 0; i < m_macros.size(); ++i) {
        const QString preview = Macros::preview(m_macros.at(i), 55);
        auto *item = new QListWidgetItem(QStringLiteral("M%1   %2").arg(i).arg(preview), m_macroList);
        item->setData(Qt::UserRole, i);
        item->setToolTip(Macros::toExpression(m_macros.at(i)));
    }
    m_currentMacro = m_macroList->count() > 0 ? 0 : -1;
    if (m_currentMacro >= 0) {
        m_macroList->setCurrentRow(0);
    }
    const bool wasLoading = m_loading;
    m_loading = false;
    onMacroSelected(m_currentMacro);
    m_loading = wasLoading;
    if (m_currentMacro < 0 && m_macroStatus) {
        m_macroStatus->setText(QStringLiteral("No macro slots"));
        m_macroStatus->setStyleSheet(QString());
    }
}

void MainWindow::updateMacroPreview()
{
    if (!m_macroPreview) {
        return;
    }
    if (m_currentMacro < 0 || m_currentMacro >= m_macros.size()) {
        m_macroPreview->setText(QStringLiteral("Preview: —"));
        return;
    }
    m_macroPreview->setText(QStringLiteral("Preview: %1")
                                .arg(Macros::preview(m_macros.at(m_currentMacro), 140)));
    if (m_macroStatus) {
        m_macroStatus->setText(QStringLiteral("Slot M%1").arg(m_currentMacro));
        m_macroStatus->setStyleSheet(QString());
    }
}

void MainWindow::onMacroSelected(int row)
{
    if (m_loading || row < 0 || row >= m_macros.size()) {
        return;
    }
    m_currentMacro = row;
    if (m_macroEditor) {
        const QSignalBlocker blocker(m_macroEditor);
        m_macroEditor->setPlainText(Macros::toExpression(m_macros.at(row)));
    }
    updateMacroPreview();
}

void MainWindow::onMacroEdited()
{
    if (m_loading || !m_macroEditor || m_currentMacro < 0 ||
        m_currentMacro >= m_macros.size()) {
        return;
    }
    const QString text = m_macroEditor->toPlainText();
    QString error;
    if (!Macros::validateExpression(text, &error)) {
        if (m_macroStatus) {
            m_macroStatus->setText(QStringLiteral("Invalid: %1").arg(error));
            m_macroStatus->setStyleSheet(QStringLiteral("color: %1;").arg(Theme::red().name()));
        }
        return;
    }
    MacroSequence sequence;
    if (!Macros::parseExpression(text, &sequence, &error)) {
        if (m_macroStatus) {
            m_macroStatus->setText(QStringLiteral("Invalid: %1").arg(error));
            m_macroStatus->setStyleSheet(QStringLiteral("color: %1;").arg(Theme::red().name()));
        }
        return;
    }
    m_macros[m_currentMacro] = sequence;
    m_macroDirty = true;
    if (m_macroList && m_currentMacro < m_macroList->count()) {
        m_macroList->item(m_currentMacro)
            ->setText(QStringLiteral("M%1   %2").arg(m_currentMacro).arg(Macros::preview(sequence, 55)));
        m_macroList->item(m_currentMacro)->setToolTip(Macros::toExpression(sequence));
    }
    if (m_macroPreview) {
        m_macroPreview->setText(QStringLiteral("Preview: %1").arg(Macros::preview(sequence, 140)));
    }
    const QByteArray buffer = Macros::toBuffer(m_macros, m_protocol, KeycodeDatabase::instance());
    const int capacity = m_client ? m_client->state().macroBufferSize : 0;
    if (m_macroStatus) {
        m_macroStatus->setText(QStringLiteral("Valid · %1 / %2 bytes").arg(buffer.size()).arg(capacity));
        m_macroStatus->setStyleSheet(QStringLiteral("color: %1;").arg(
            buffer.size() <= capacity ? Theme::green().name() : Theme::red().name()));
    }
}

void MainWindow::onApplyMacro()
{
    if (!m_client || !m_client->state().macrosSupported) {
        setStatus(QStringLiteral("This keyboard does not support macros."));
        return;
    }
    if (m_macroEditor) {
        onMacroEdited();
    }
    QString error;
    if (!writeMacrosToDevice(&error)) {
        reportError(QStringLiteral("Macros"), error);
        return;
    }
    setStatus(QStringLiteral("Wrote %1 macro slots to the keyboard.").arg(m_macros.size()));
    updateSettingsPage();
}

void MainWindow::onInsertMacroKeycode()
{
    if (!m_client || !m_client->state().macrosSupported) {
        return;
    }
    const quint16 value = dialogKeycode(QStringLiteral("Insert keycode into macro"), 0xFFFF);
    if (value == 0xFFFF) {
        return;
    }
    QString code = KeycodeDatabase::instance().codeFor(value, m_protocol);
    if (code.isEmpty()) {
        setStatus(QStringLiteral("That keycode cannot be written as a macro expression."));
        return;
    }
    insertMacroText(QStringLiteral("{%1}").arg(code));
}

void MainWindow::insertMacroText(const QString &text)
{
    if (!m_macroEditor) {
        return;
    }
    m_macroEditor->insertPlainText(text);
    m_macroEditor->setFocus(Qt::OtherFocusReason);
}

void MainWindow::onClearMacro()
{
    if (m_currentMacro < 0 || m_currentMacro >= m_macros.size()) {
        return;
    }
    m_macros[m_currentMacro].clear();
    m_macroDirty = true;
    if (m_macroEditor) {
        const QSignalBlocker blocker(m_macroEditor);
        m_macroEditor->clear();
    }
    if (m_macroList && m_currentMacro < m_macroList->count()) {
        m_macroList->item(m_currentMacro)->setText(QStringLiteral("M%1").arg(m_currentMacro));
    }
    updateMacroPreview();
    if (m_macroStatus) {
        m_macroStatus->setText(QStringLiteral("Empty"));
        m_macroStatus->setStyleSheet(QString());
    }
}

// ── Custom menus (lighting and other controls) ─────────────────────────────

void MainWindow::rebuildMenus()
{
    if (!m_menuLayout) {
        return;
    }
    clearLayout(m_menuLayout);
    m_showIfWidgets.clear();
    m_showIfValues.clear();

    if (m_client) {
        m_showIfValues.insert(QStringLiteral("id_firmware_version"),
                              static_cast<int>(m_client->state().firmwareVersion));
    }

    if (!m_client || m_definition.rawMenus.isEmpty()) {
        auto *empty = new QLabel(
            m_client ? QStringLiteral("This keyboard has no custom menus in its definition.")
                     : QStringLiteral("Connect a keyboard to see its custom controls."),
            m_menuHost);
        empty->setObjectName(QStringLiteral("hint"));
        empty->setAlignment(Qt::AlignCenter);
        empty->setMinimumHeight(140);
        m_menuLayout->addWidget(empty);
        m_menuLayout->addStretch(1);
        return;
    }

    for (const QJsonValue &menuValue : m_definition.rawMenus) {
        const QJsonObject menu = menuValue.toObject();
        auto *card = newCard(m_menuHost);
        auto *cv = new QVBoxLayout(card);
        cv->setContentsMargins(16, 12, 16, 14);
        cv->setSpacing(8);
        const QString label = menu.value(QLatin1String("label")).toString();
        if (!label.isEmpty()) {
            cv->addWidget(newSectionTitle(label, card));
        }
        buildMenuContent(menu, cv, 0);
        m_menuLayout->addWidget(card);
        registerShowIf(card, menu);
    }
    m_menuLayout->addStretch(1);
    updateShowIfVisibility();
}

void MainWindow::registerShowIf(QWidget *widget, const QJsonObject &object)
{
    const QString expression = object.value(QLatin1String("showIf")).toString();
    if (!expression.trimmed().isEmpty()) {
        m_showIfWidgets.append(qMakePair(widget, expression));
    }
}

void MainWindow::updateShowIfVisibility()
{
    for (const QPair<QWidget *, QString> &entry : m_showIfWidgets) {
        if (!entry.first) {
            continue;
        }
        bool ok = false;
        bool visible = UiCommon::evaluateShowIf(entry.second, m_showIfValues, &ok);
        if (!ok) {
            visible = true;
        }
        entry.first->setVisible(visible);
    }
}

void MainWindow::buildMenuContent(const QJsonObject &object, QVBoxLayout *layout, int depth)
{
    const QJsonArray content = object.value(QLatin1String("content")).toArray();
    for (const QJsonValue &value : content) {
        if (!value.isObject()) {
            continue;
        }
        const QJsonObject child = value.toObject();
        if (child.contains(QLatin1String("type"))) {
            buildMenuControl(child, layout);
            continue;
        }
        if (!child.contains(QLatin1String("content"))) {
            continue;
        }
        auto *group = new QFrame(m_menuHost);
        group->setObjectName(QStringLiteral("Raised"));
        auto *gv = new QVBoxLayout(group);
        gv->setContentsMargins(12, 10, 12, 12);
        gv->setSpacing(7);
        const QString label = child.value(QLatin1String("label")).toString();
        if (!label.isEmpty()) {
            gv->addWidget(newSectionTitle(label, group));
        }
        buildMenuContent(child, gv, depth + 1);
        layout->addWidget(group);
        registerShowIf(group, child);
    }
}

void MainWindow::buildMenuControl(const QJsonObject &control, QVBoxLayout *layout)
{
    const QString type = control.value(QLatin1String("type")).toString();
    const QString labelText = control.value(QLatin1String("label")).toString();
    const QJsonArray content = control.value(QLatin1String("content")).toArray();
    const QJsonArray options = control.value(QLatin1String("options")).toArray();

    QString id;
    int channel = -1;
    int valueId = -1;
    if (content.size() >= 3) {
        id = content.at(0).toString();
        channel = content.at(1).toInt(-1);
        valueId = content.at(2).toInt(-1);
    } else if (content.size() == 1) {
        id = content.at(0).toString();
    }

    auto *row = new QWidget(m_menuHost);
    auto *h = new QHBoxLayout(row);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(12);
    auto *label = new QLabel(labelText, row);
    label->setMinimumWidth(190);
    label->setWordWrap(true);
    h->addWidget(label);
    layout->addWidget(row);
    registerShowIf(row, control);

    auto addDetail = [h, row](QWidget *widget) {
        widget->setParent(row);
        h->addWidget(widget, 1);
    };

    const int expected = type == QLatin1String("color") || type == QLatin1String("keycode") ? 2 : 1;

    if (type == QLatin1String("label")) {
        const QString staticText = content.size() == 1 ? content.at(0).toString() : QString();
        auto *value = new QLabel(row);
        if (!staticText.isEmpty()) {
            value->setText(staticText);
        } else {
            const QByteArray bytes = customValueFor(control, id, &channel, &valueId, 20);
            value->setText(decodeLabelText(bytes));
        }
        value->setTextInteractionFlags(Qt::TextSelectableByMouse);
        value->setWordWrap(true);
        addDetail(value);
        return;
    }

    if (type == QLatin1String("range")) {
        const int minimum = options.size() > 0 ? options.at(0).toInt(0) : 0;
        const int maximum = options.size() > 1 ? options.at(1).toInt(255) : 255;
        const int width = maximum > 255 ? 2 : 1;
        const QByteArray bytes = customValueFor(control, id, &channel, &valueId, width);
        int current = width == 2 ? numericValue(bytes) : static_cast<unsigned char>(bytes.at(0));
        current = qBound(minimum, current, maximum);

        auto *host = new QWidget(row);
        auto *hh = new QHBoxLayout(host);
        hh->setContentsMargins(0, 0, 0, 0);
        hh->setSpacing(10);
        auto *valueLabel = new QLabel(QString::number(current), host);
        valueLabel->setMinimumWidth(44);
        valueLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        valueLabel->setFont(Theme::monoFont(9));

        if (maximum <= 255) {
            auto *slider = new QSlider(Qt::Horizontal, host);
            slider->setRange(minimum, maximum);
            slider->setValue(current);
            hh->addWidget(slider, 1);
            hh->addWidget(valueLabel);
            connect(slider, &QSlider::valueChanged, this,
                    [this, id, channel, valueId, valueLabel](int value) {
                        valueLabel->setText(QString::number(value));
                        setCustomValue(id, channel, valueId, QByteArray(1, static_cast<char>(value)));
                    });
        } else {
            auto *spin = new QSpinBox(host);
            spin->setRange(minimum, maximum);
            spin->setValue(current);
            hh->addWidget(spin, 1);
            hh->addWidget(valueLabel);
            connect(spin, QOverload<int>::of(&QSpinBox::valueChanged), this,
                    [this, id, channel, valueId, valueLabel](int value) {
                        valueLabel->setText(QString::number(value));
                        setCustomValue(id, channel, valueId, byteString(value, 2));
                    });
        }
        addDetail(host);
        return;
    }

    if (type == QLatin1String("dropdown")) {
        const QByteArray bytes = customValueFor(control, id, &channel, &valueId, 1);
        const int current = static_cast<unsigned char>(bytes.at(0));
        auto *combo = new QComboBox(row);
        int currentIndex = 0;
        for (int i = 0; i < options.size(); ++i) {
            const QJsonValue option = options.at(i);
            QString text;
            int numeric = i;
            if (option.isArray()) {
                const QJsonArray pair = option.toArray();
                text = pair.at(0).toString();
                if (pair.size() > 1) {
                    numeric = pair.at(1).toInt(i);
                }
            } else {
                text = option.toString();
            }
            combo->addItem(text, numeric);
            if (numeric == current) {
                currentIndex = i;
            }
        }
        {
            const QSignalBlocker blocker(combo);
            combo->setCurrentIndex(currentIndex);
        }
        connect(combo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
                [this, id, channel, valueId, combo](int index) {
                    const int numeric = combo->itemData(index).toInt();
                    const int width = numeric > 255 ? 2 : 1;
                    setCustomValue(id, channel, valueId, byteString(numeric, width));
                });
        addDetail(combo);
        return;
    }

    if (type == QLatin1String("toggle")) {
        const int offValue = options.size() > 0 ? options.at(0).toInt(0) : 0;
        const int onValue = options.size() > 1 ? options.at(1).toInt(1) : 1;
        const QByteArray bytes = customValueFor(control, id, &channel, &valueId, 1);
        auto *check = new QCheckBox(QStringLiteral("Enabled"), row);
        check->setChecked(static_cast<unsigned char>(bytes.at(0)) == onValue);
        connect(check, &QCheckBox::toggled, this,
                [this, id, channel, valueId, offValue, onValue](bool checked) {
                    const int value = checked ? onValue : offValue;
                    setCustomValue(id, channel, valueId,
                                   byteString(value, value > 255 ? 2 : 1));
                });
        addDetail(check);
        return;
    }

    if (type == QLatin1String("color")) {
        const QByteArray bytes = customValueFor(control, id, &channel, &valueId, 2);
        const int hue = static_cast<unsigned char>(bytes.at(0));
        const int saturation = static_cast<unsigned char>(bytes.at(1));
        auto *host = new QWidget(row);
        auto *hh = new QHBoxLayout(host);
        hh->setContentsMargins(0, 0, 0, 0);
        hh->setSpacing(10);
        auto *swatch = new QPushButton(host);
        swatch->setCursor(Qt::PointingHandCursor);
        paintColorButton(swatch, hue, saturation);
        auto *info = new QLabel(QStringLiteral("H %1 · S %2").arg(hue).arg(saturation), host);
        info->setObjectName(QStringLiteral("hint"));
        hh->addWidget(swatch);
        hh->addWidget(info);
        hh->addStretch(1);
        connect(swatch, &QPushButton::clicked, this, [this, id, channel, valueId, hue, saturation]() {
            QColor initial = QColor::fromHsv(qBound(0, qRound(hue * 359.0 / 255.0), 359),
                                             saturation, 235);
            const QColor color = QColorDialog::getColor(initial, this,
                                                        QStringLiteral("Choose color"));
            if (!color.isValid()) {
                return;
            }
            int newHue = color.hsvHue();
            if (newHue < 0) {
                newHue = qRound(hue * 359.0 / 255.0);
            }
            const int hueByte = qBound(0, qRound(newHue * 255.0 / 359.0), 255);
            const int satByte = color.hsvSaturation();
            setCustomValue(id, channel, valueId,
                           QByteArray{static_cast<char>(hueByte), static_cast<char>(satByte)});
            // Rebuild the control so its swatch and label reflect the new value.
            rebuildMenus();
        });
        addDetail(host);
        return;
    }

    if (type == QLatin1String("button")) {
        auto *button = new QPushButton(QStringLiteral("Click"), row);
        button->setObjectName(QStringLiteral("accent"));
        const int value = options.isEmpty() ? 1 : options.at(0).toInt(1);
        connect(button, &QPushButton::clicked, this, [this, id, channel, valueId, value, labelText]() {
            setCustomValue(id, channel, valueId, byteString(value, value > 255 ? 2 : 1));
            setStatus(QStringLiteral("Sent %1.").arg(labelText));
        });
        addDetail(button);
        return;
    }

    if (type == QLatin1String("keycode")) {
        const QByteArray bytes = customValueFor(control, id, &channel, &valueId, 2);
        const quint16 current = static_cast<quint16>(numericValue(bytes));
        auto *button = new QPushButton(
            KeycodeDatabase::instance().label(current, m_protocol), row);
        button->setObjectName(QStringLiteral("keycap"));
        connect(button, &QPushButton::clicked, this, [this, id, channel, valueId, current]() {
            const quint16 value = dialogKeycode(QStringLiteral("Choose keycode"), current);
            if (value == 0xFFFF) {
                return;
            }
            setCustomValue(id, channel, valueId, byteString(value, 2));
            setStatus(QStringLiteral("Custom keycode updated."));
            rebuildMenus();
        });
        addDetail(button);
        return;
    }

    auto *unsupported = new QLabel(QStringLiteral("Unsupported control: %1").arg(type), row);
    unsupported->setObjectName(QStringLiteral("hint"));
    addDetail(unsupported);
    Q_UNUSED(expected);
}

QByteArray MainWindow::customValueFor(const QJsonObject &control, const QString &id, int *channel,
                                      int *valueId, int expected)
{
    Q_UNUSED(control);
    expected = qBound(1, expected, 28);
    if (id == QLatin1String("id_firmware_version") && (*channel < 0 || *valueId < 0)) {
        const quint32 version = m_client ? m_client->state().firmwareVersion : 0;
        const QByteArray bytes = byteString(static_cast<int>(version), 4);
        m_showIfValues.insert(id, static_cast<int>(version));
        return bytes;
    }
    if (!m_client || *channel < 0 || *valueId < 0) {
        return QByteArray(expected, 0);
    }
    const quint16 key = static_cast<quint16>((*channel << 8) | (*valueId & 0xFF));
    QByteArray value;
    if (m_customValues.contains(key)) {
        value = m_customValues.value(key);
    } else {
        QString error;
        if (!m_client->getCustomValue(static_cast<quint8>(*channel),
                                      static_cast<quint8>(*valueId), &value, &error, expected)) {
            value = QByteArray(expected, 0);
        }
        m_customValues.insert(key, value);
    }
    if (value.size() < expected) {
        value.append(QByteArray(expected - value.size(), 0));
    }
    if (!id.isEmpty()) {
        m_showIfValues.insert(id, numericValue(value));
    }
    return value;
}

void MainWindow::setCustomValue(const QString &id, int channel, int valueId, const QByteArray &value)
{
    if (!m_client || channel < 0 || valueId < 0) {
        return;
    }
    const quint16 key = static_cast<quint16>((channel << 8) | (valueId & 0xFF));
    m_customValues.insert(key, value);
    if (!id.isEmpty()) {
        m_showIfValues.insert(id, numericValue(value));
    }
    QString error;
    if (!m_client->setCustomValue(static_cast<quint8>(channel), static_cast<quint8>(valueId),
                                  value, &error)) {
        setStatus(QStringLiteral("Could not write custom value %1: %2").arg(id, error));
        return;
    }
    scheduleCustomSave();
    updateShowIfVisibility();
}

int MainWindow::numericValue(const QByteArray &value) const
{
    int out = 0;
    const int count = qMin(4, value.size());
    for (int i = 0; i < count; ++i) {
        out = (out << 8) | static_cast<unsigned char>(value.at(i));
    }
    return out;
}

void MainWindow::scheduleCustomSave()
{
    if (m_loading || !m_customSaveTimer) {
        return;
    }
    m_customSaveTimer->start();
}

void MainWindow::onCustomSaveTimeout()
{
    if (!m_client) {
        return;
    }
    QString error;
    if (!m_client->saveCustomValues(&error)) {
        setStatus(QStringLiteral("Could not save custom values: %1").arg(error));
    }
}

// ── Tester ─────────────────────────────────────────────────────────────────

void MainWindow::onTesterToggled(bool enabled)
{
    setTesterRunning(enabled);
}

void MainWindow::setTesterRunning(bool running)
{
    m_testerRunning = running;
    if (m_testerButton) {
        const QSignalBlocker blocker(m_testerButton);
        m_testerButton->setChecked(running);
        m_testerButton->setText(running ? QStringLiteral("Stop test") : QStringLiteral("Start test"));
    }
    if (m_testerResetButton) {
        m_testerResetButton->setEnabled(running);
    }
    if (running) {
        if (m_testerView) {
            m_testerView->setTesterMode(true);
            m_testerView->clearPressedCells();
        }
        m_testerTimer->start();
        setStatus(QStringLiteral("Polling the switch matrix."));
    } else {
        m_testerTimer->stop();
        if (m_testerView) {
            m_testerView->clearPressedCells();
        }
        setStatus(QStringLiteral("Matrix test stopped."));
    }
}

void MainWindow::onTesterTick()
{
    if (!m_testerRunning || !m_client || !m_definition.valid || m_rows <= 0 || m_cols <= 0) {
        return;
    }
    const int bytesPerRow = (m_cols + 7) / 8;
    const int totalBytes = m_rows * bytesPerRow;
    QByteArray data;
    if (m_protocol >= 12) {
        const int rowsPerQuery = qMax(1, 28 / bytesPerRow);
        for (int row = 0; row < m_rows; row += rowsPerQuery) {
            QString error;
            const QByteArray chunk = m_client->readMatrixState(row, &error);
            if (chunk.isEmpty()) {
                break;
            }
            const int wanted = qMin(28, totalBytes - data.size());
            data += chunk.left(qMax(0, wanted));
        }
    } else {
        QString error;
        data = m_client->readMatrixState(0, &error);
    }

    QSet<int> pressed;
    for (int row = 0; row < m_rows; ++row) {
        for (int col = 0; col < m_cols; ++col) {
            const int byteIndex = row * bytesPerRow + (bytesPerRow - 1 - col / 8);
            const int bit = col % 8;
            if (byteIndex >= data.size()) {
                continue;
            }
            if ((static_cast<unsigned char>(data.at(byteIndex)) >> bit) & 1) {
                pressed.insert(row * 1000 + col);
            }
        }
    }
    if (m_testerView) {
        m_testerView->setPressedCells(pressed);
    }
}

// ── Save and load ──────────────────────────────────────────────────────────

bool MainWindow::saveLayoutToFile(const QString &path, QString *error)
{
    if (error) {
        error->clear();
    }
    if (!m_client || !m_definition.valid) {
        if (error) {
            *error = QStringLiteral("No keyboard with a valid definition is connected.");
        }
        return false;
    }
    if (m_keymap.size() < m_layerCount) {
        if (error) {
            *error = QStringLiteral("The keymap has not been loaded yet.");
        }
        return false;
    }

    const KeycodeDatabase &db = KeycodeDatabase::instance();
    auto codeFor = [this, &db](quint16 value) {
        QString code = db.codeFor(value, m_protocol);
        if (code.isEmpty()) {
            if (value == 0) {
                code = QStringLiteral("KC_NO");
            } else {
                code = QStringLiteral("0x%1").arg(value, 4, 16, QLatin1Char('0')).toUpper();
            }
        }
        return code;
    };

    QJsonObject root;
    root.insert(QStringLiteral("name"), m_definition.name);
    root.insert(QStringLiteral("vendorProductId"),
                static_cast<qint64>((static_cast<quint32>(m_definition.vendorId) << 16) |
                                    m_definition.productId));

    QJsonArray layers;
    for (int layer = 0; layer < m_layerCount; ++layer) {
        const QVector<quint16> &values = m_keymap.at(layer);
        if (values.size() != m_rows * m_cols) {
            if (error) {
                *error = QStringLiteral("Layer %1 has the wrong number of keys.").arg(layer);
            }
            return false;
        }
        QJsonArray array;
        for (quint16 value : values) {
            array.append(codeFor(value));
        }
        layers.append(array);
    }
    root.insert(QStringLiteral("layers"), layers);

    if (m_client->state().macrosSupported) {
        QJsonArray macros;
        for (const MacroSequence &sequence : m_macros) {
            macros.append(Macros::toExpression(sequence));
        }
        root.insert(QStringLiteral("macros"), macros);
    }

    if (m_encoderCount > 0 && !m_encoderValues.isEmpty()) {
        QJsonArray encoders;
        for (int encoder = 0; encoder < m_encoderCount; ++encoder) {
            QJsonArray layersArray;
            for (int layer = 0; layer < m_layerCount; ++layer) {
                const QPair<quint16, quint16> pair =
                    m_encoderValues.value(layer).value(encoder, qMakePair<quint16, quint16>(0, 0));
                QJsonArray pairArray;
                pairArray.append(codeFor(pair.first));
                pairArray.append(codeFor(pair.second));
                layersArray.append(pairArray);
            }
            encoders.append(layersArray);
        }
        root.insert(QStringLiteral("encoders"), encoders);
    }

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (error) {
            *error = QStringLiteral("Could not open %1 for writing: %2").arg(path, file.errorString());
        }
        return false;
    }
    const QByteArray data = QJsonDocument(root).toJson(QJsonDocument::Indented);
    if (file.write(data) != data.size() || !file.commit()) {
        if (error) {
            *error = QStringLiteral("Could not write %1: %2").arg(path, file.errorString());
        }
        return false;
    }
    return true;
}

bool MainWindow::loadLayoutFromFile(const QString &path, QString *error)
{
    if (error) {
        error->clear();
    }
    if (!m_client || !m_definition.valid) {
        if (error) {
            *error = QStringLiteral("Connect a keyboard with a valid definition first.");
        }
        return false;
    }

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error) {
            *error = QStringLiteral("Could not open %1: %2").arg(path, file.errorString());
        }
        return false;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        if (error) {
            *error = QStringLiteral("Invalid JSON in %1: %2").arg(path, parseError.errorString());
        }
        return false;
    }
    const QJsonObject root = document.object();

    const qint64 expectedVpid = static_cast<qint64>(
        (static_cast<quint32>(m_definition.vendorId) << 16) | m_definition.productId);
    qint64 savedVpid = -1;
    const QJsonValue vpidValue = root.value(QLatin1String("vendorProductId"));
    if (vpidValue.isDouble()) {
        savedVpid = static_cast<qint64>(vpidValue.toDouble());
    } else if (vpidValue.isString()) {
        bool ok = false;
        const QString text = vpidValue.toString().trimmed();
        savedVpid = text.startsWith(QLatin1String("0x"), Qt::CaseInsensitive)
                        ? text.mid(2).toLongLong(&ok, 16)
                        : text.toLongLong(&ok, 10);
        if (!ok) {
            savedVpid = -1;
        }
    }
    if (savedVpid != expectedVpid) {
        if (error) {
            *error = QStringLiteral("This layout file was created for a different keyboard (%1).")
                         .arg(root.value(QLatin1String("name")).toString(path));
        }
        return false;
    }

    const QJsonArray layers = root.value(QLatin1String("layers")).toArray();
    if (layers.size() != m_layerCount) {
        if (error) {
            *error = QStringLiteral("The file has %1 layers but this keyboard has %2.")
                         .arg(layers.size())
                         .arg(m_layerCount);
        }
        return false;
    }

    const KeycodeDatabase &db = KeycodeDatabase::instance();
    auto parseCode = [this, &db](const QString &raw, bool *ok) -> quint16 {
        const QString code = raw.trimmed();
        if (code.isEmpty()) {
            *ok = true;
            return 0;
        }
        if (code.startsWith(QLatin1String("0x"), Qt::CaseInsensitive)) {
            return static_cast<quint16>(code.mid(2).toUShort(ok, 16));
        }
        bool numeric = false;
        const uint number = code.toUInt(&numeric, 10);
        if (numeric) {
            *ok = true;
            return static_cast<quint16>(number);
        }
        quint16 value = 0;
        *ok = db.parseExpression(code, m_protocol, &value);
        return value;
    };

    QVector<QVector<quint16>> keymap;
    keymap.reserve(m_layerCount);
    int unknownCodes = 0;
    for (int layer = 0; layer < m_layerCount; ++layer) {
        const QJsonArray array = layers.at(layer).toArray();
        if (array.size() != m_rows * m_cols) {
            if (error) {
                *error = QStringLiteral("Layer %1 has %2 keys; this keyboard needs %3.")
                             .arg(layer)
                             .arg(array.size())
                             .arg(m_rows * m_cols);
            }
            return false;
        }
        QVector<quint16> values;
        values.reserve(array.size());
        for (const QJsonValue &value : array) {
            bool ok = false;
            const quint16 parsed = parseCode(value.toString(), &ok);
            if (!ok) {
                ++unknownCodes;
                values.append(0);
            } else {
                values.append(parsed);
            }
        }
        keymap.append(values);
    }

    QString writeError;
    if (!m_client->writeKeymap(keymap, m_cols, &writeError)) {
        if (error) {
            *error = QStringLiteral("Writing the keymap failed: %1").arg(writeError);
        }
        return false;
    }

    if (m_client->state().macrosSupported && root.contains(QLatin1String("macros"))) {
        const QJsonArray macros = root.value(QLatin1String("macros")).toArray();
        if (macros.size() != m_client->state().macroCount) {
            if (error) {
                *error = QStringLiteral("The file has %1 macros but this keyboard has %2.")
                             .arg(macros.size())
                             .arg(m_client->state().macroCount);
            }
            return false;
        }
        MacroList parsedMacros;
        for (int i = 0; i < macros.size(); ++i) {
            MacroSequence sequence;
            QString macroError;
            if (!Macros::parseExpression(macros.at(i).toString(), &sequence, &macroError)) {
                if (error) {
                    *error = QStringLiteral("Macro %1 is invalid: %2").arg(i).arg(macroError);
                }
                return false;
            }
            parsedMacros.append(sequence);
        }
        const QByteArray buffer = Macros::toBuffer(parsedMacros, m_protocol, db);
        if (buffer.size() > m_client->state().macroBufferSize) {
            if (error) {
                *error = QStringLiteral("The macros need %1 bytes but the keyboard has %2.")
                             .arg(buffer.size())
                             .arg(m_client->state().macroBufferSize);
            }
            return false;
        }
        if (!m_client->writeMacroBuffer(buffer, &writeError)) {
            if (error) {
                *error = QStringLiteral("Writing macros failed: %1").arg(writeError);
            }
            return false;
        }
        m_macros = parsedMacros;
    }

    if (m_encoderCount > 0 && root.contains(QLatin1String("encoders"))) {
        const QJsonArray encoders = root.value(QLatin1String("encoders")).toArray();
        if (encoders.size() != m_encoderCount) {
            if (error) {
                *error = QStringLiteral("The file has %1 encoders but this keyboard has %2.")
                             .arg(encoders.size())
                             .arg(m_encoderCount);
            }
            return false;
        }
        for (int encoder = 0; encoder < encoders.size(); ++encoder) {
            const QJsonArray layersArray = encoders.at(encoder).toArray();
            if (layersArray.size() != m_layerCount) {
                if (error) {
                    *error = QStringLiteral("Encoder %1 has %2 layers; expected %3.")
                                 .arg(encoder)
                                 .arg(layersArray.size())
                                 .arg(m_layerCount);
                }
                return false;
            }
            for (int layer = 0; layer < layersArray.size(); ++layer) {
                const QJsonArray pair = layersArray.at(layer).toArray();
                if (pair.size() != 2) {
                    if (error) {
                        *error = QStringLiteral("Encoder %1 layer %2 needs two keycodes.")
                                     .arg(encoder)
                                     .arg(layer);
                    }
                    return false;
                }
                bool okCcw = false;
                bool okCw = false;
                const quint16 ccw = parseCode(pair.at(0).toString(), &okCcw);
                const quint16 cw = parseCode(pair.at(1).toString(), &okCw);
                if (!okCcw || !okCw) {
                    ++unknownCodes;
                }
                if (!m_client->writeEncoder(layer, encoder, false, ccw, &writeError) ||
                    !m_client->writeEncoder(layer, encoder, true, cw, &writeError)) {
                    if (error) {
                        *error = QStringLiteral("Writing encoder %1 failed: %2").arg(encoder).arg(writeError);
                    }
                    return false;
                }
            }
        }
    }

    loadStateFromDevice();
    if (unknownCodes > 0) {
        setStatus(QStringLiteral("Loaded %1; %2 unknown keycodes were cleared.").arg(path).arg(unknownCodes));
    }
    return true;
}

void MainWindow::onSaveLayout()
{
    if (!m_client || !m_definition.valid) {
        setStatus(QStringLiteral("Connect a keyboard with a valid definition before saving."));
        return;
    }
    QString directory = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    if (directory.isEmpty()) {
        directory = QStandardPaths::writableLocation(QStandardPaths::HomeLocation);
    }
    const QString suggested = directory + QLatin1Char('/') + sanitizedFilename(m_definition.name);
    QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("Save layout"), suggested,
        QStringLiteral("VIA layout (*.json *.layout.json);;All files (*)"), nullptr,
        QFileDialog::DontUseNativeDialog);
    if (path.isEmpty()) {
        return;
    }
    if (!path.endsWith(QLatin1String(".json"), Qt::CaseInsensitive)) {
        path += QStringLiteral(".json");
    }
    QString error;
    if (!saveLayoutToFile(path, &error)) {
        reportError(QStringLiteral("Save layout"), error);
        return;
    }
    setStatus(QStringLiteral("Saved layout to %1.").arg(path));
}

void MainWindow::onLoadLayout()
{
    QString directory = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    if (directory.isEmpty()) {
        directory = QStandardPaths::writableLocation(QStandardPaths::HomeLocation);
    }
    // Always show the chooser first. Requiring a connected keyboard before the
    // dialog made the button appear to do nothing when no device was selected.
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("Load layout"), directory,
        QStringLiteral("VIA layout (*.json *.layout.json);;All files (*)"), nullptr,
        QFileDialog::DontUseNativeDialog);
    if (path.isEmpty()) {
        return;
    }
    if (!m_client || !m_definition.valid) {
        reportError(QStringLiteral("Load layout"),
                    QStringLiteral("Connect a keyboard with a valid definition before loading."));
        return;
    }
    QString error;
    if (!loadLayoutFromFile(path, &error)) {
        reportError(QStringLiteral("Load layout"), error);
        return;
    }
    setStatus(QStringLiteral("Loaded %1.").arg(path));
}

// ── Definition management and keyboard actions ─────────────────────────────

void MainWindow::onImportDefinition()
{
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("Import a VIA keyboard definition"),
        QStandardPaths::writableLocation(QStandardPaths::HomeLocation),
        QStringLiteral("VIA definition (*.json);;All files (*)"), nullptr,
        QFileDialog::DontUseNativeDialog);
    if (path.isEmpty()) {
        return;
    }
    DefinitionStore &store = DefinitionStore::instance();
    DefinitionEntry entry;
    QString error;
    if (!store.importUserDefinition(path, &entry, &error)) {
        reportError(QStringLiteral("Import definition"), error);
        return;
    }
    setStatus(QStringLiteral("Imported %1 into %2.").arg(entry.name, store.userDir()));
    if (m_client && !isDemo()) {
        const DeviceDescriptor descriptor = m_client->descriptor();
        if (descriptor.vendorId == entry.vendorId && descriptor.productId == entry.productId) {
            if (loadDefinitionPath(entry.path, &error)) {
                loadStateFromDevice();
                setStatus(QStringLiteral("Using imported definition %1.").arg(entry.name));
            }
        }
    }
}

void MainWindow::onLoadDefinitionFile()
{
    if (!m_client) {
        setStatus(QStringLiteral("Connect a keyboard first."));
        return;
    }
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("Load a definition for this keyboard"),
        QStandardPaths::writableLocation(QStandardPaths::HomeLocation),
        QStringLiteral("VIA definition (*.json);;All files (*)"), nullptr,
        QFileDialog::DontUseNativeDialog);
    if (path.isEmpty()) {
        return;
    }
    QString error;
    if (!loadDefinitionPath(path, &error)) {
        reportError(QStringLiteral("Definition"), error);
        return;
    }
    loadStateFromDevice();
    setStatus(QStringLiteral("Loaded definition %1.").arg(QFileInfo(path).fileName()));
}

void MainWindow::onReloadDefinitions()
{
    DefinitionStore &store = DefinitionStore::instance();
    QString error;
    if (!store.load(&error)) {
        reportError(QStringLiteral("Definitions"), error);
        return;
    }
    QString definitionError;
    if (m_client && (!m_definition.valid || !isDemo())) {
        if (loadDefinitionForDevice(&definitionError)) {
            loadStateFromDevice();
        } else {
            m_definitionError = definitionError;
            updateHeader();
        }
    }
    setStatus(QStringLiteral("Loaded %1 keyboard definitions.").arg(store.entries().size()));
}

void MainWindow::onResetKeymap()
{
    if (!m_client) {
        setStatus(QStringLiteral("No keyboard is connected."));
        return;
    }
    if (QMessageBox::question(this, QStringLiteral("Reset keymap"),
                              QStringLiteral("Reset every layer of the keymap to the keyboard's "
                                             "built-in default? This cannot be undone."),
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
        return;
    }
    QString error;
    if (!m_client->resetKeymap(&error)) {
        reportError(QStringLiteral("Reset keymap"), error);
        return;
    }
    loadStateFromDevice();
    setStatus(QStringLiteral("The keymap was reset to the firmware default."));
}

void MainWindow::onEepromReset()
{
    if (!m_client) {
        setStatus(QStringLiteral("No keyboard is connected."));
        return;
    }
    if (QMessageBox::warning(
            this, QStringLiteral("Reset EEPROM"),
            QStringLiteral("Reset the keyboard's entire EEPROM, including the keymap, macros, "
                           "layout options and custom values?\n\nThis cannot be undone."),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
        return;
    }
    QString error;
    if (!m_client->eepromReset(&error)) {
        reportError(QStringLiteral("Reset EEPROM"), error);
        return;
    }
    loadStateFromDevice();
    setStatus(QStringLiteral("EEPROM reset requested. The keyboard may restart."));
}

void MainWindow::onJumpToBootloader()
{
    if (!m_client) {
        setStatus(QStringLiteral("No keyboard is connected."));
        return;
    }
    if (!m_client->transport()->supportsBootloader()) {
        setStatus(QStringLiteral("This transport does not support bootloader jumps."));
        return;
    }
    if (QMessageBox::warning(this, QStringLiteral("Jump to bootloader"),
                             QStringLiteral("Put the keyboard into bootloader mode? It will stop "
                                            "responding until you finish flashing firmware."),
                             QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
        return;
    }
    QString error;
    if (!m_client->jumpToBootloader(&error)) {
        reportError(QStringLiteral("Bootloader"), error);
        return;
    }
    setStatus(QStringLiteral("The keyboard is entering bootloader mode."));
    disconnectDevice();
}

void MainWindow::onReloadFromDevice()
{
    if (!m_client) {
        setStatus(QStringLiteral("No keyboard is connected."));
        return;
    }
    const QString previous = m_statusDevice ? m_statusDevice->text() : QString();
    loadStateFromDevice();
    updateHeader();
    updateSettingsPage();
    setStatus(QStringLiteral("Reloaded the keymap, macros and custom values from the keyboard."));
    Q_UNUSED(previous);
}

// ── Settings, status and pages ─────────────────────────────────────────────

void MainWindow::updateSettingsPage()
{
    if (!m_settingsDevice) {
        return;
    }
    if (!m_client) {
        m_settingsDevice->setText(QStringLiteral("Not connected"));
        m_settingsDefinition->setText(m_definitionError.isEmpty()
                                          ? QStringLiteral("No definition loaded")
                                          : m_definitionError);
        m_settingsFirmware->setText(QStringLiteral("—"));
        m_settingsUptime->setText(QStringLiteral("—"));
        return;
    }
    const DeviceDescriptor descriptor = m_client->descriptor();
    QString device = descriptor.name;
    device += QStringLiteral("\n%1").arg(formatVidPid(descriptor.vendorId, descriptor.productId));
    device += QStringLiteral("\n%1").arg(descriptor.demo ? QStringLiteral("Built-in demo transport")
                                                          : descriptor.path);
    m_settingsDevice->setText(device);

    if (m_definition.valid) {
        QString definition = m_definition.name;
        definition += QStringLiteral("\n%1").arg(m_definitionPath);
        definition += QStringLiteral("\n%1 · %2 × %3 matrix")
                          .arg(m_definitionLabel)
                          .arg(m_rows)
                          .arg(m_cols);
        m_settingsDefinition->setText(definition);
    } else {
        m_settingsDefinition->setText(m_definitionError.isEmpty()
                                          ? QStringLiteral("No definition loaded")
                                          : m_definitionError);
    }

    const Via::DeviceState &state = m_client->state();
    m_settingsFirmware->setText(QStringLiteral("%1 · keycodes 0x%2 · protocol %3")
                                    .arg(UiCommon::formatFirmwareVersion(
                                             static_cast<quint32>(state.firmwareVersion)),
                                         QString::number(state.keycodesVersion, 16)
                                             .rightJustified(2, QLatin1Char('0'))
                                             .toUpper(),
                                         Via::Client::protocolName(m_protocol)));
    quint32 uptime = 0;
    QString uptimeError;
    if (m_client->readUptime(&uptime, &uptimeError)) {
        m_settingsUptime->setText(UiCommon::formatUptime(uptime));
    } else {
        m_settingsUptime->setText(QStringLiteral("Unavailable"));
    }
}

void MainWindow::setStatus(const QString &message)
{
    if (statusBar()) {
        statusBar()->showMessage(message, 9000);
    }
}

void MainWindow::reportError(const QString &title, const QString &message)
{
    setStatus(QStringLiteral("%1: %2").arg(title, message));
    if (isVisible()) {
        QMessageBox::warning(this, title, message);
    }
}

void MainWindow::appendLog(const QString &line)
{
    if (!m_logEdit) {
        return;
    }
    m_logEdit->appendPlainText(line);
}

int MainWindow::pageIndexForName(const QString &name) const
{
    for (int i = 0; i < 6; ++i) {
        if (name.compare(QLatin1String(kPageNames[i]), Qt::CaseInsensitive) == 0) {
            return i;
        }
    }
    return 0;
}

void MainWindow::showPage(const QString &name)
{
    showPageIndex(pageIndexForName(name));
}

void MainWindow::showPageIndex(int index)
{
    if (!m_pages) {
        return;
    }
    index = qBound(0, index, m_pages->count() - 1);
    if (m_pages->currentIndex() != index) {
        m_pages->setCurrentIndex(index);
    }
    if (m_nav && m_nav->currentRow() != index) {
        const QSignalBlocker blocker(m_nav);
        m_nav->setCurrentRow(index);
    }
    if (index != 4 && m_testerRunning) {
        setTesterRunning(false);
    }
}

// ── UI self-test ───────────────────────────────────────────────────────────

bool MainWindow::runUiSelfTest(QStringList *report)
{
    QStringList lines;
    bool ok = true;
    auto check = [&lines, &ok](bool condition, const QString &message) {
        lines.append(QStringLiteral("%1  %2").arg(condition ? QStringLiteral("PASS")
                                                            : QStringLiteral("FAIL"),
                                                  message));
        if (!condition) {
            ok = false;
        }
    };

    check(m_client != nullptr, QStringLiteral("demo client is connected"));
    check(isDemo(), QStringLiteral("demo transport is selected"));
    check(m_definition.valid, QStringLiteral("demo definition is valid"));
    check(m_rows == DemoTransport::Rows && m_cols == DemoTransport::Cols,
          QStringLiteral("demo matrix is %1 × %2").arg(DemoTransport::Rows).arg(DemoTransport::Cols));
    check(m_layerCount == DemoTransport::Layers,
          QStringLiteral("demo reports %1 layers").arg(DemoTransport::Layers));
    check(m_keymap.size() == m_layerCount, QStringLiteral("all layers were read"));
    check(m_pages && m_pages->count() == 6, QStringLiteral("six pages were built"));
    check(m_layerButtons.size() == m_layerCount, QStringLiteral("layer buttons were built"));
    check(!qApp->windowIcon().isNull(), QStringLiteral("application icon loads"));
    check(m_macroStatus && m_macroStatus->text() != QStringLiteral("Not connected"),
          QStringLiteral("macro slot status is initialized"));

    for (int i = 0; i < 6; ++i) {
        showPage(QLatin1String(kPageNames[i]));
        check(m_pages->currentIndex() == i,
              QStringLiteral("page “%1” switches").arg(QLatin1String(kPageNames[i])));
    }

    setLayer(1);
    check(m_layer == 1, QStringLiteral("layer switch works"));
    setLayer(0);

    if (m_rows > 0 && m_cols > 0) {
        selectMatrixKey(0, 0);
        check(m_hasSelection, QStringLiteral("matrix selection works"));
        const quint16 original = selectedValue();
        const quint16 replacement =
            KeycodeDatabase::instance().valueFor(QStringLiteral("KC_F13"), m_protocol);
        onKeycodeChosen(replacement);
        quint16 readBack = 0;
        QString readError;
        const bool readOk = m_client->readKeycode(0, 0, 0, &readBack, &readError);
        check(readOk && readBack == replacement,
              QStringLiteral("keycode was written to the keyboard"));
        onKeycodeChosen(original);

        const QString tempPath = QDir::tempPath() + QStringLiteral("/qqvia-ui-selftest.layout.json");
        QString saveError;
        check(saveLayoutToFile(tempPath, &saveError),
              QStringLiteral("layout saved: %1").arg(saveError));
        onKeycodeChosen(replacement);
        QString loadError;
        check(loadLayoutFromFile(tempPath, &loadError),
              QStringLiteral("layout loaded: %1").arg(loadError));
        readBack = 0;
        const bool restored = m_client->readKeycode(0, 0, 0, &readBack, &readError);
        check(restored && readBack == original,
              QStringLiteral("load restored the original keycode"));
        QFile::remove(tempPath);
    }

    if (m_client && m_client->state().macrosSupported) {
        check(!m_macros.isEmpty(), QStringLiteral("macro slots were parsed"));
        MacroSequence sequence;
        QString macroError;
        check(Macros::parseExpression(QStringLiteral("{KC_K}{KC_L}{KC_A}{KC_V}{KC_I}{KC_E}{KC_R}"),
                                      &sequence, &macroError),
              QStringLiteral("macro expression parses: %1").arg(macroError));
        if (!m_macros.isEmpty()) {
            MacroSequence original = m_macros.first();
            m_macros[0] = sequence;
            QString writeError;
            check(writeMacrosToDevice(&writeError),
                  QStringLiteral("macros were written: %1").arg(writeError));
            QString readMacroError;
            check(readMacrosFromDevice(&readMacroError),
                  QStringLiteral("macros were read back: %1").arg(readMacroError));
            check(!m_macros.isEmpty() && Macros::toExpression(m_macros.first()) ==
                                             Macros::toExpression(sequence),
                  QStringLiteral("macro round trip matches"));
            m_macros[0] = original;
            writeMacrosToDevice(nullptr);
        }
    }

    if (m_definition.layoutLabels.size() > 0) {
        const int choices = UiCommon::layoutChoiceCount(m_definition, 0);
        if (choices > 1) {
            const int previous = m_options.value(0);
            const int next = (previous + 1) % choices;
            m_options[0] = next;
            QString optionError;
            const bool written = m_client->writeLayoutOptions(
                UiCommon::packLayoutOptions(m_definition, m_options), &optionError);
            quint32 packed = 0;
            const bool read = written && m_client->readLayoutOptions(&packed, &optionError);
            const int observed = read ? UiCommon::unpackLayoutOptions(m_definition, packed).value(0) : -1;
            check(written && read && observed == next,
                  QStringLiteral("layout option round trip works"));
            m_options[0] = previous;
            m_client->writeLayoutOptions(UiCommon::packLayoutOptions(m_definition, m_options), nullptr);
            refreshKeyViews();
        }
    }

    if (m_client) {
        QByteArray custom;
        QString customError;
        const bool got = m_client->getCustomValue(0, 1, &custom, &customError, 1);
        check(got && !custom.isEmpty(), QStringLiteral("custom value read works"));
        if (got && !custom.isEmpty()) {
            const QByteArray original = custom;
            const QByteArray probe(1, static_cast<char>(77));
            const bool set = m_client->setCustomValue(0, 1, probe, &customError);
            QByteArray readValue;
            const bool read = set && m_client->getCustomValue(0, 1, &readValue, &customError, 1);
            check(read && readValue == probe, QStringLiteral("custom value round trip works"));
            m_client->setCustomValue(0, 1, original, nullptr);
        }
    }

    check(!m_definition.rawMenus.isEmpty() && m_menuHost &&
              !m_menuHost->findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly).isEmpty(),
          QStringLiteral("custom menu controls were built"));

    // Regression check: Load layout must present a chooser instead of silently
    // returning. Only run this offscreen so a developer self-test never flashes
    // a dialog on the desktop.
    if (QGuiApplication::platformName() == QLatin1String("offscreen")) {
        bool dialogSeen = false;
        QTimer::singleShot(0, this, [&dialogSeen]() {
            const QWidgetList windows = QApplication::topLevelWidgets();
            for (QWidget *widget : windows) {
                if (auto *dialog = qobject_cast<QFileDialog *>(widget)) {
                    dialogSeen = true;
                    dialog->reject();
                }
            }
        });
        onLoadLayout();
        check(dialogSeen, QStringLiteral("Load layout opens a file dialog"));
    }

    // Leave the application in the pristine demo state.
    DemoTransport::resetDemoState();
    m_layer = 0;
    QString reconnectError;
    connectDemo(&reconnectError);
    if (report) {
        report->append(lines);
    }
    return ok;
}



