// QQVia - native VIA-compatible keyboard configurator
// Copyright (C) 2026 QQVia contributors
// SPDX-License-Identifier: MIT

#include "core/keycodes.h"
#include "ui/mainwindow.h"
#include "ui/theme.h"

#include <QApplication>
#include <QDir>
#include <QEventLoop>
#include <QFileInfo>
#include <QIcon>
#include <QPixmap>
#include <QTextStream>
#include <QTimer>
#include <QWidget>

namespace {

bool environmentFlag(const char *name, bool fallback)
{
    const QByteArray value = qgetenv(name).trimmed().toLower();
    if (value.isEmpty()) {
        return fallback;
    }
    if (value == "1" || value == "true" || value == "yes" || value == "on") {
        return true;
    }
    if (value == "0" || value == "false" || value == "no" || value == "off") {
        return false;
    }
    return fallback;
}

bool wantsSystemTheme(const QStringList &arguments)
{
#ifdef QQVIA_SYSTEM_THEME_DEFAULT
    bool enabled = true;
#else
    bool enabled = false;
#endif
    enabled = environmentFlag("QQVIA_SYSTEM_THEME", enabled);
    if (arguments.contains(QStringLiteral("--system-theme"))) {
        enabled = true;
    }
    if (arguments.contains(QStringLiteral("--no-system-theme"))) {
        enabled = false;
    }
    return enabled;
}

QString executableDirectory()
{
    const QString target = QFileInfo(QStringLiteral("/proc/self/exe")).symLinkTarget();
    if (!target.isEmpty()) {
        return QFileInfo(target).absolutePath();
    }
    return QDir::currentPath();
}

QStringList systemPluginDirectories()
{
    QStringList dirs;
    const QString qtdir = qEnvironmentVariable("QTDIR");
    if (!qtdir.isEmpty()) {
        dirs << QDir::cleanPath(qtdir + QStringLiteral("/plugins"));
    }
    const QStringList candidates = {
        QStringLiteral("/usr/lib/qt6/plugins"),
        QStringLiteral("/usr/lib64/qt6/plugins"),
        QStringLiteral("/usr/lib/x86_64-linux-gnu/qt6/plugins"),
        QStringLiteral("/usr/lib/aarch64-linux-gnu/qt6/plugins"),
        QStringLiteral("/usr/lib/arm-linux-gnueabihf/qt6/plugins"),
        QStringLiteral("/usr/lib/riscv64-linux-gnu/qt6/plugins"),
        QStringLiteral("/usr/local/lib/qt6/plugins"),
        QStringLiteral("/usr/lib/qt/plugins"),
    };
    for (const QString &dir : candidates) {
        if (QFileInfo::exists(dir) && !dirs.contains(dir)) {
            dirs << dir;
        }
    }
    return dirs;
}

bool hasPlugin(const QStringList &dirs, const QStringList &relativePaths)
{
    for (const QString &dir : dirs) {
        for (const QString &relative : relativePaths) {
            if (QFileInfo::exists(dir + QLatin1Char('/') + relative)) {
                return true;
            }
        }
    }
    return false;
}

void configureSystemTheme()
{
    QStringList pluginPaths;
    const QString bundled = QDir::cleanPath(executableDirectory() + QStringLiteral("/../plugins"));
    if (QFileInfo::exists(bundled)) {
        pluginPaths << bundled;
    }

    const QByteArray current = qgetenv("QT_PLUGIN_PATH");
    for (const QByteArray &entry : current.split(':')) {
        if (entry.isEmpty()) {
            continue;
        }
        const QString dir = QFileInfo(QString::fromLocal8Bit(entry)).absoluteFilePath();
        if (!pluginPaths.contains(dir)) {
            pluginPaths << dir;
        }
    }

    const QStringList systemDirs = systemPluginDirectories();
    for (const QString &dir : systemDirs) {
        if (!pluginPaths.contains(dir)) {
            pluginPaths << dir;
        }
    }
    if (!pluginPaths.isEmpty()) {
        qputenv("QT_PLUGIN_PATH", pluginPaths.join(QLatin1Char(':')).toLocal8Bit());
    }

    const QString desktop = qEnvironmentVariable("XDG_CURRENT_DESKTOP").toLower();
    const QStringList kdePlugins = {
        QStringLiteral("platformthemes/KDEPlasmaPlatformTheme6.so"),
        QStringLiteral("platformthemes/libkdeplatformtheme.so"),
    };
    const QStringList gtkPlugins = {QStringLiteral("platformthemes/libqgtk3.so")};
    const QStringList qt6ctPlugins = {QStringLiteral("platformthemes/libqt6ct.so")};

    const bool hasKde = hasPlugin(systemDirs, kdePlugins);
    const bool hasGtk = hasPlugin(systemDirs, gtkPlugins);
    const bool hasQt6ct = hasPlugin(systemDirs, qt6ctPlugins);

    // Respect an explicitly requested theme when a matching plugin is
    // available. qt5ct is accepted by the Qt 6 version of qt6ct, so an
    // environment configured for Qt 5 applications still works here.
    const QString requested = qEnvironmentVariable("QT_QPA_PLATFORMTHEME").trimmed().toLower();
    if (!requested.isEmpty()) {
        bool available = true;
        if (requested == QStringLiteral("qt5ct") || requested == QStringLiteral("qt6ct")) {
            available = hasQt6ct;
        } else if (requested == QStringLiteral("gtk3")) {
            available = hasGtk;
        } else if (requested == QStringLiteral("kde")) {
            available = hasKde;
        }
        if (available) {
            return;
        }
    }

    QString platformTheme;
    if (desktop.contains(QStringLiteral("kde")) && hasKde) {
        platformTheme = QStringLiteral("kde");
    } else if ((desktop.contains(QStringLiteral("gnome")) || desktop.contains(QStringLiteral("unity")) ||
                desktop.contains(QStringLiteral("xfce")) || desktop.contains(QStringLiteral("cinnamon")) ||
                desktop.contains(QStringLiteral("mate")) || desktop.contains(QStringLiteral("budgie")) ||
                desktop.contains(QStringLiteral("pantheon"))) &&
               hasGtk) {
        platformTheme = QStringLiteral("gtk3");
    } else if (hasQt6ct) {
        platformTheme = QStringLiteral("qt6ct");
    } else if (hasGtk) {
        platformTheme = QStringLiteral("gtk3");
    } else if (hasKde) {
        platformTheme = QStringLiteral("kde");
    }
    if (!platformTheme.isEmpty()) {
        qputenv("QT_QPA_PLATFORMTHEME", platformTheme.toLocal8Bit());
    }
}

QString argumentValue(const QStringList &arguments, const QString &name)
{
    const int index = arguments.indexOf(name);
    if (index >= 0 && index + 1 < arguments.size()) {
        return arguments.at(index + 1);
    }
    for (const QString &argument : arguments) {
        if (argument.startsWith(name + QLatin1Char('='))) {
            return argument.mid(name.size() + 1);
        }
    }
    return {};
}

void printUsage()
{
    QTextStream out(stdout);
    out << "QQVia " << QQVIA_VERSION << " — native VIA-compatible keyboard configurator\n\n"
        << "Usage: qqvia [options]\n\n"
        << "Options:\n"
        << "  --demo                 Use the built-in demo keyboard\n"
        << "  --definition <file>    Load a VIA definition file for the current keyboard\n"
        << "  --self-test            Run the UI self-test and exit\n"
        << "  --screenshot <file>    Render a screenshot and exit\n"
        << "  --page <name>          Page for --screenshot: keymap, layout, macros,\n"
        << "                         lighting, tester, settings\n"
        << "  --layer <n>            Layer for --screenshot\n"
        << "  --select <row,col>     Select a key for --screenshot\n"
        << "  --size <width>x<height> Window size for --screenshot (default 1440x900)\n"
#ifdef QQVIA_SYSTEM_THEME_DEFAULT
        << "  --system-theme         Use the system Qt theme (default)\n"
        << "  --no-system-theme      Use the built-in dark theme\n"
#else
        << "  --system-theme         Use the system Qt theme instead of the built-in dark theme\n"
        << "  --no-system-theme      Force the built-in dark theme\n"
#endif
        << "  --help, --version\n\n"
        << "Environment:\n"
        << "  QQVIA_SYSTEM_THEME=1   Same as --system-theme (0 forces the dark theme)\n"
        << "  QQVIA_SYSTEM_THEME_DEFAULT\n"
        << "                         Build-time default for the theme mode\n";
}

} // namespace

int main(int argc, char *argv[])
{
    QStringList arguments;
    arguments.reserve(argc);
    for (int i = 0; i < argc; ++i) {
        arguments.append(QString::fromLocal8Bit(argv[i]));
    }

    // These two options do not need a display or a Qt platform plugin.
    if (arguments.contains(QStringLiteral("--help")) || arguments.contains(QStringLiteral("-h"))) {
        printUsage();
        return 0;
    }
    if (arguments.contains(QStringLiteral("--version"))) {
        QTextStream(stdout) << "QQVia " << QQVIA_VERSION << "\n";
        return 0;
    }

    // QQVia does not use any XDG desktop portal service. Disabling the portal
    // integration before QApplication is created prevents Qt from registering a
    // portal app ID over DBus, which otherwise prints "App info not found"
    // warnings on Wayland and pulls in an avoidable runtime dependency.
    qputenv("QT_NO_XDG_DESKTOP_PORTAL", "1");

    const bool screenshot = arguments.contains(QStringLiteral("--screenshot")) ||
                            arguments.contains(QStringLiteral("-screenshot"));
    if (screenshot && qEnvironmentVariableIsEmpty("DISPLAY") &&
        qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY")) {
        qputenv("QT_QPA_PLATFORM", "offscreen");
    }

    const bool systemTheme = wantsSystemTheme(arguments);
    if (systemTheme) {
        configureSystemTheme();
    }

    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("QQVia"));
    QApplication::setApplicationDisplayName(QStringLiteral("QQVia"));
    QApplication::setApplicationVersion(QStringLiteral(QQVIA_VERSION));
    QApplication::setOrganizationName(QStringLiteral("QQVia"));
    QApplication::setDesktopFileName(QStringLiteral("org.qqvia.QQVia"));
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/data/qqvia.png")));
    Theme::setSystemTheme(systemTheme);
    if (!systemTheme) {
        Theme::apply(&app);
    }
    KeycodeDatabase::instance().load();

    MainWindow window;
    const bool selfTest = arguments.contains(QStringLiteral("--self-test"));
    const bool preferDemo = arguments.contains(QStringLiteral("--demo")) || selfTest;
    window.start(preferDemo);

    const QString definition = argumentValue(arguments, QStringLiteral("--definition"));
    if (!definition.isEmpty()) {
        QString error;
        if (!window.loadDefinitionFile(definition, &error)) {
            QTextStream(stderr) << "QQVia: " << error << "\n";
        }
    }

    if (selfTest) {
        QStringList report;
        const bool ok = window.runUiSelfTest(&report);
        QTextStream out(stdout);
        for (const QString &line : report) {
            out << line << "\n";
        }
        out << (ok ? "UI SELF-TEST PASSED\n" : "UI SELF-TEST FAILED\n");
        return ok ? 0 : 1;
    }

    if (screenshot) {
        const QString path = argumentValue(arguments, QStringLiteral("--screenshot"));
        if (path.isEmpty()) {
            QTextStream(stderr) << "QQVia: --screenshot needs a file name.\n";
            return 2;
        }
        QString size = argumentValue(arguments, QStringLiteral("--size"));
        int width = 1440;
        int height = 900;
        if (!size.isEmpty()) {
            const QStringList parts = size.split(QLatin1Char('x'));
            if (parts.size() == 2) {
                bool okW = false;
                bool okH = false;
                const int w = parts.at(0).toInt(&okW);
                const int h = parts.at(1).toInt(&okH);
                if (okW && okH && w > 320 && h > 240) {
                    width = w;
                    height = h;
                }
            }
        }
        window.resize(width, height);

        const QString page = argumentValue(arguments, QStringLiteral("--page"));
        if (!page.isEmpty()) {
            window.showPage(page);
        }
        const QString layer = argumentValue(arguments, QStringLiteral("--layer"));
        if (!layer.isEmpty()) {
            window.setLayer(layer.toInt());
        }
        const QString selection = argumentValue(arguments, QStringLiteral("--select"));
        if (!selection.isEmpty()) {
            const QStringList parts = selection.split(QLatin1Char(','));
            if (parts.size() == 2) {
                window.selectMatrixKey(parts.at(0).toInt(), parts.at(1).toInt());
            }
        }

        window.show();
        QEventLoop loop;
        QTimer::singleShot(120, &loop, &QEventLoop::quit);
        loop.exec();
        QApplication::processEvents();
        const QPixmap pixmap = window.grab();
        const bool saved = pixmap.save(path);
        if (!saved) {
            QTextStream(stderr) << "QQVia: could not write " << path << "\n";
            return 3;
        }
        QTextStream(stdout) << "Wrote " << QFileInfo(path).absoluteFilePath() << " (" << pixmap.width()
                            << "x" << pixmap.height() << ")\n";
        return 0;
    }

    window.show();
    return app.exec();
}
