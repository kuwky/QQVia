// QQVia - native VIA-compatible keyboard configurator
// Copyright (C) 2026 QQVia contributors
// SPDX-License-Identifier: MIT

#include "definitionstore.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>
#include <QStandardPaths>
#include <QRegularExpression>
#include <algorithm>

QString formatVidPid(quint16 vendorId, quint16 productId)
{
    return QStringLiteral("%1:%2")
        .arg(vendorId, 4, 16, QLatin1Char('0'))
        .arg(productId, 4, 16, QLatin1Char('0'))
        .toUpper();
}

DefinitionStore &DefinitionStore::instance()
{
    static DefinitionStore store;
    return store;
}

QStringList DefinitionStore::searchRoots()
{
    QStringList roots;
    const QByteArray env = qgetenv("QQVIA_DATA_DIR");
    if (!env.isEmpty()) {
        roots.append(QString::fromLocal8Bit(env) + QStringLiteral("/definitions"));
    }
    const QString appDir = QCoreApplication::applicationDirPath();
    roots << appDir + QStringLiteral("/definitions")
          << appDir + QStringLiteral("/../share/qqvia/definitions")
          << appDir + QStringLiteral("/../definitions")
          << QDir::currentPath() + QStringLiteral("/definitions");
#ifdef QQVIA_SOURCE_DIR
    roots << QStringLiteral(QQVIA_SOURCE_DIR) + QStringLiteral("/definitions");
#endif
    QStringList existing;
    QSet<QString> seen;
    for (const QString &root : roots) {
        const QString canonical = QFileInfo(root).canonicalFilePath();
        const QString key = canonical.isEmpty() ? QDir::cleanPath(root) : canonical;
        if (seen.contains(key)) {
            continue;
        }
        seen.insert(key);
        if (QFileInfo(key + QStringLiteral("/index.json")).isFile()) {
            existing.append(key);
        }
    }
    return existing;
}

QString DefinitionStore::userDir() const
{
    const QString base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return base + QStringLiteral("/definitions");
}

bool DefinitionStore::load(QString *error)
{
    m_builtinMenus = loadBuiltinMenus();
    m_entries.clear();
    const QStringList roots = searchRoots();
    if (roots.isEmpty()) {
        if (error) {
            *error = QStringLiteral("No keyboard definition index found. Expected a definitions/index.json "
                                    "next to the application or in the source tree.");
        }
        return false;
    }
    m_root = roots.first();
    for (const QString &root : roots) {
        QFile file(root + QStringLiteral("/index.json"));
        if (!file.open(QIODevice::ReadOnly)) {
            continue;
        }
        const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
        const QJsonArray definitions = doc.object().value(QLatin1String("definitions")).toArray();
        for (const QJsonValue &value : definitions) {
            const QJsonObject obj = value.toObject();
            DefinitionEntry entry;
            entry.name = obj.value(QLatin1String("name")).toString();
            entry.vendorId = static_cast<quint16>(obj.value(QLatin1String("vid")).toInt());
            entry.productId = static_cast<quint16>(obj.value(QLatin1String("pid")).toInt());
            entry.path = obj.value(QLatin1String("path")).toString();
            if (entry.path.isEmpty()) {
                continue;
            }
            if (!QFileInfo(entry.path).isAbsolute()) {
                entry.path = root + QLatin1Char('/') + entry.path;
            }
            entry.user = false;
            m_entries.append(entry);
        }
        if (!m_entries.isEmpty()) {
            break;
        }
    }
    scanUserDefinitions();
    m_loaded = true;
    if (error) {
        error->clear();
    }
    return true;
}

void DefinitionStore::scanUserDefinitions()
{
    const QString dir = userDir();
    QDir d(dir);
    if (!d.exists()) {
        return;
    }
    const QStringList files = d.entryList(QStringList() << QStringLiteral("*.json"), QDir::Files, QDir::Name);
    for (const QString &file : files) {
        if (file == QLatin1String("index.json")) {
            continue;
        }
        const QString path = d.absoluteFilePath(file);
        QString parseError;
        const Definition def = Definition::fromFile(path, m_builtinMenus, &parseError);
        if (!def.valid) {
            continue;
        }
        DefinitionEntry entry;
        entry.name = def.name;
        entry.vendorId = def.vendorId;
        entry.productId = def.productId;
        entry.path = path;
        entry.user = true;
        m_entries.append(entry);
    }
}

QVector<DefinitionEntry> DefinitionStore::matches(quint16 vendorId, quint16 productId) const
{
    QVector<DefinitionEntry> out;
    for (const DefinitionEntry &entry : m_entries) {
        if (entry.vendorId == vendorId && entry.productId == productId) {
            out.append(entry);
        }
    }
    // Prefer VIA 3 definitions over legacy duplicates.
    std::stable_sort(out.begin(), out.end(), [](const DefinitionEntry &a, const DefinitionEntry &b) {
        const bool aV3 = a.path.contains(QStringLiteral("/v3/"));
        const bool bV3 = b.path.contains(QStringLiteral("/v3/"));
        if (aV3 != bV3) {
            return aV3;
        }
        return a.user && !b.user;
    });
    return out;
}

const DefinitionEntry *DefinitionStore::entryForPath(const QString &path) const
{
    const QString canonical = QFileInfo(path).canonicalFilePath();
    for (const DefinitionEntry &entry : m_entries) {
        if (entry.path == path || (!canonical.isEmpty() && QFileInfo(entry.path).canonicalFilePath() == canonical)) {
            return &entry;
        }
    }
    return nullptr;
}

Definition DefinitionStore::load(const DefinitionEntry &entry, QString *error) const
{
    return Definition::fromFile(entry.path, m_builtinMenus, error);
}

Definition DefinitionStore::loadPath(const QString &path, QString *error) const
{
    return Definition::fromFile(path, m_builtinMenus, error);
}

bool DefinitionStore::importUserDefinition(const QString &path, DefinitionEntry *entry, QString *error)
{
    QString localError;
    const Definition def = Definition::fromFile(path, m_builtinMenus, &localError);
    if (!def.valid) {
        if (error) {
            *error = QStringLiteral("Not a valid VIA definition: %1").arg(localError);
        }
        return false;
    }
    const QString dir = userDir();
    if (!QDir().mkpath(dir)) {
        if (error) {
            *error = QStringLiteral("Cannot create %1").arg(dir);
        }
        return false;
    }
    QString base = def.name.toLower();
    base.replace(QRegularExpression(QStringLiteral("[^a-z0-9]+")), QStringLiteral("-"));
    base = base.trimmed();
    if (base.isEmpty()) {
        base = QStringLiteral("keyboard");
    }
    const QString target = QStringLiteral("%1/%2-%3.json")
                               .arg(dir, base, formatVidPid(def.vendorId, def.productId).replace(QLatin1Char(':'), QLatin1Char('-')));
    if (QFileInfo(target).exists() && QFileInfo(target).canonicalFilePath() != QFileInfo(path).canonicalFilePath()) {
        if (!QFile::remove(target)) {
            if (error) {
                *error = QStringLiteral("Cannot replace %1").arg(target);
            }
            return false;
        }
    }
    if (QFileInfo(path).canonicalFilePath() != QFileInfo(target).canonicalFilePath()) {
        if (!QFile::copy(path, target)) {
            if (error) {
                *error = QStringLiteral("Cannot copy the definition to %1").arg(target);
            }
            return false;
        }
    }
    DefinitionEntry added;
    added.name = def.name;
    added.vendorId = def.vendorId;
    added.productId = def.productId;
    added.path = target;
    added.user = true;
    m_entries.append(added);
    if (entry) {
        *entry = added;
    }
    if (error) {
        error->clear();
    }
    return true;
}
