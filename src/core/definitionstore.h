// QQVia - native VIA-compatible keyboard configurator
// Copyright (C) 2026 QQVia contributors
// SPDX-License-Identifier: MIT

#pragma once

#include "definition.h"

#include <QJsonObject>
#include <QString>
#include <QVector>

struct DefinitionEntry {
    QString name;
    quint16 vendorId = 0;
    quint16 productId = 0;
    QString path;
    bool user = false;
};

class DefinitionStore
{
public:
    static DefinitionStore &instance();

    bool load(QString *error = nullptr);
    bool isLoaded() const { return m_loaded; }

    QString rootDir() const { return m_root; }
    QString userDir() const;
    const QVector<DefinitionEntry> &entries() const { return m_entries; }
    QVector<DefinitionEntry> matches(quint16 vendorId, quint16 productId) const;
    const DefinitionEntry *entryForPath(const QString &path) const;

    Definition load(const DefinitionEntry &entry, QString *error = nullptr) const;
    Definition loadPath(const QString &path, QString *error = nullptr) const;

    // Saves a copy into the user definition directory and indexes it.
    bool importUserDefinition(const QString &path, DefinitionEntry *entry, QString *error = nullptr);

    const QJsonObject &builtinMenus() const { return m_builtinMenus; }

    static QStringList searchRoots();

private:
    DefinitionStore() = default;
    void scanUserDefinitions();

    bool m_loaded = false;
    QString m_root;
    QJsonObject m_builtinMenus;
    QVector<DefinitionEntry> m_entries;
};

QString formatVidPid(quint16 vendorId, quint16 productId);
