// QQVia - native VIA-compatible keyboard configurator
// Copyright (C) 2026 QQVia contributors
// SPDX-License-Identifier: MIT

#pragma once

#include "core/definition.h"
#include "core/macros.h"
#include "core/via.h"

#include <QHash>
#include <QMainWindow>
#include <QMap>
#include <QPair>
#include <QStringList>
#include <QVector>

#include <memory>

class QButtonGroup;
class QComboBox;
class QDockWidget;
class QHBoxLayout;
class QJsonObject;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QScrollArea;
class QStackedWidget;
class QTimer;
class QVBoxLayout;

class KeyboardView;
class KeycodePicker;

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

    // Connects to the first real VIA keyboard, or the demo when none is found.
    // preferDemo forces the in-process demo keyboard.
    void start(bool preferDemo = false);

    bool connectDemo(QString *error = nullptr);
    bool connectDevicePath(const QString &path, QString *error = nullptr);
    bool loadDefinitionFile(const QString &path, QString *error = nullptr);
    bool isDemo() const;
    bool hasClient() const { return m_client != nullptr; }

    // Page names: keymap, layout, macros, lighting, tester, settings.
    void showPage(const QString &name);
    void showPageIndex(int index);
    int pageIndexForName(const QString &name) const;

    void setLayer(int layer);
    int layer() const { return m_layer; }
    void selectMatrixKey(int row, int col);
    void selectEncoder(int index, int direction);

    bool saveLayoutToFile(const QString &path, QString *error = nullptr);
    bool loadLayoutFromFile(const QString &path, QString *error = nullptr);
    bool runUiSelfTest(QStringList *report);

    QString definitionPath() const { return m_definitionPath; }
    QString definitionName() const { return m_definition.name; }
    int protocol() const { return m_protocol; }
    int layerCount() const { return m_layerCount; }
    int matrixRows() const { return m_rows; }
    int matrixCols() const { return m_cols; }

    QStackedWidget *pages() const { return m_pages; }
    KeyboardView *keymapView() const { return m_keymapView; }
    KeycodePicker *keycodePicker() const { return m_picker; }

private slots:
    void onDeviceChanged(int index);
    void onRescanDevices();
    void onKeySelected(int row, int col, int encoder, int direction);
    void onKeyActivated(int row, int col, int encoder, int direction);
    void onKeycodeChosen(quint16 value);
    void onSaveLayout();
    void onLoadLayout();
    void onImportDefinition();
    void onLoadDefinitionFile();
    void onReloadDefinitions();
    void onResetKeymap();
    void onEepromReset();
    void onJumpToBootloader();
    void onReloadFromDevice();
    void onClearKey();
    void onMacroSelected(int row);
    void onMacroEdited();
    void onApplyMacro();
    void onInsertMacroKeycode();
    void onClearMacro();
    void updateMacroPreview();
    void onTesterToggled(bool enabled);
    void onTesterTick();
    void onCustomSaveTimeout();

private:
    struct DeviceEntry {
        QString path;
        QString name;
        quint16 vendorId = 0;
        quint16 productId = 0;
        bool demo = false;
        HidDeviceInfo info;
    };

    void buildUi();
    void buildActions();
    QWidget *buildKeymapPage();
    QWidget *buildLayoutPage();
    QWidget *buildMacrosPage();
    QWidget *buildLightingPage();
    QWidget *buildTesterPage();
    QWidget *buildSettingsPage();

    void refreshDevices();
    bool connectSelectedDevice(QString *error = nullptr);
    bool loadDefinitionForDevice(QString *error);
    bool loadDefinitionPath(const QString &path, QString *error);
    void disconnectDevice();
    void loadStateFromDevice();
    void readEncoders();
    bool readMacrosFromDevice(QString *error);
    bool writeMacrosToDevice(QString *error);

    void rebuildForDefinition();
    void rebuildLayerButtons();
    void rebuildLayoutOptions();
    void rebuildMacroList();
    void rebuildMenus();
    void buildMenuContent(const QJsonObject &object, QVBoxLayout *layout, int depth);
    void buildMenuControl(const QJsonObject &control, QVBoxLayout *layout);
    void registerShowIf(QWidget *widget, const QJsonObject &object);
    void updateShowIfVisibility();
    void refreshKeyViews();
    void updateLayerData();
    void updateSelectionUi();
    void updateSettingsPage();
    void updateHeader();
    void updateLayerButtons();

    void applyKeycode(quint16 value);
    quint16 selectedValue() const;
    int selectedIndex() const;
    int encoderCountFromDefinition() const;

    QByteArray customValueFor(const QJsonObject &control, const QString &id, int *channel,
                              int *valueId, int expected);
    void setCustomValue(const QString &id, int channel, int valueId, const QByteArray &value);
    int numericValue(const QByteArray &value) const;
    quint16 dialogKeycode(const QString &title, quint16 current);
    void insertMacroText(const QString &text);

    void setStatus(const QString &message);
    void reportError(const QString &title, const QString &message);
    void appendLog(const QString &line);
    void setTesterRunning(bool running);
    void scheduleCustomSave();
    void ensureDefinitionStore(QString *error);

    std::unique_ptr<Via::Client> m_client;
    Definition m_definition;
    QString m_definitionPath;
    QString m_definitionLabel;
    QString m_definitionError;

    QVector<QVector<quint16>> m_keymap;
    QVector<QVector<QPair<quint16, quint16>>> m_encoderValues;
    QMap<int, int> m_options;
    MacroList m_macros;
    QHash<quint16, QByteArray> m_customValues;
    QHash<QString, int> m_showIfValues;
    QVector<QPair<QWidget *, QString>> m_showIfWidgets;

    QVector<DeviceEntry> m_devices;
    int m_protocol = 0;
    int m_layer = 0;
    int m_layerCount = 0;
    int m_rows = 0;
    int m_cols = 0;
    int m_encoderCount = 0;
    int m_currentMacro = -1;
    bool m_loading = false;
    bool m_macroDirty = false;
    bool m_testerRunning = false;
    bool m_autoConnect = true;

    int m_selRow = -1;
    int m_selCol = -1;
    int m_selEncoder = -1;
    int m_selDirection = -1;
    bool m_hasSelection = false;

    QComboBox *m_deviceCombo = nullptr;
    QLabel *m_connectionPill = nullptr;
    QLabel *m_sidebarDevice = nullptr;
    QListWidget *m_nav = nullptr;
    QStackedWidget *m_pages = nullptr;
    QLabel *m_topDeviceName = nullptr;
    QLabel *m_topDeviceDetail = nullptr;

    QWidget *m_layerHost = nullptr;
    QHBoxLayout *m_layerLayout = nullptr;
    QButtonGroup *m_layerGroup = nullptr;
    QVector<QPushButton *> m_layerButtons;

    KeyboardView *m_keymapView = nullptr;
    KeyboardView *m_layoutView = nullptr;
    KeyboardView *m_testerView = nullptr;
    KeycodePicker *m_picker = nullptr;
    QLabel *m_selectionLabel = nullptr;
    QPushButton *m_clearKeyButton = nullptr;

    QWidget *m_layoutOptionsHost = nullptr;
    QVBoxLayout *m_layoutOptionsLayout = nullptr;
    QLabel *m_layoutHint = nullptr;

    QListWidget *m_macroList = nullptr;
    QPlainTextEdit *m_macroEditor = nullptr;
    QLabel *m_macroPreview = nullptr;
    QLabel *m_macroStatus = nullptr;
    QPushButton *m_macroApply = nullptr;
    QPushButton *m_macroInsert = nullptr;
    QPushButton *m_macroClear = nullptr;

    QWidget *m_menuHost = nullptr;
    QVBoxLayout *m_menuLayout = nullptr;
    QLabel *m_menuEmpty = nullptr;

    QPushButton *m_testerButton = nullptr;
    QPushButton *m_testerResetButton = nullptr;

    QLabel *m_settingsDevice = nullptr;
    QLabel *m_settingsDefinition = nullptr;
    QLabel *m_settingsUptime = nullptr;
    QLabel *m_settingsFirmware = nullptr;

    QPlainTextEdit *m_logEdit = nullptr;
    QDockWidget *m_logDock = nullptr;
    QTimer *m_testerTimer = nullptr;
    QTimer *m_customSaveTimer = nullptr;
    QLabel *m_statusDevice = nullptr;
};
