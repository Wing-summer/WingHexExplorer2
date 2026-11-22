/*==============================================================================
** Copyright (C) 2026-2029 WingSummer
**
** This program is free software: you can redistribute it and/or modify it under
** the terms of the GNU Affero General Public License as published by the Free
** Software Foundation, version 3.
**
** This program is distributed in the hope that it will be useful, but WITHOUT
** ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
** FOR A PARTICULAR PURPOSE. See the GNU Affero General Public License for more
** details.
**
** You should have received a copy of the GNU Affero General Public License
** along with this program. If not, see <https://www.gnu.org/licenses/>.
** =============================================================================
*/

#ifndef SCRIPTPLUGINPACKAGE_H
#define SCRIPTPLUGINPACKAGE_H

#include <memory>
#include <optional>

#include <QByteArrayView>
#include <QHash>
#include <QJsonObject>
#include <QSet>

#include "class/file/memoryfilesystem.h"

enum class ScriptPluginError { None, Package, Initialization, Resource };

struct ScriptPluginResult {
    ScriptPluginError error = ScriptPluginError::None;
    QString message;
    QString path;

    inline operator bool() const { return error == ScriptPluginError::None; }
};

struct ScriptProject;

class ScriptPluginPackage final {
public:
    enum class Kind { Plugin, Device, Script };
    static constexpr qint64 MaxArchiveSize = 64 * 1024 * 1024;
    static bool hasZipSignature(QByteArrayView header);

public:
    ScriptPluginResult load(const QString &path);
    ScriptPluginResult loadProject(const ScriptProject &project);

    inline QString sourceRoot() const { return m_sourceRoot; }

    Kind kind() const;
    QJsonObject manifest() const;

    inline const QJsonObject &metadata() const { return m_index.metadata; }

    inline bool isModule(const QString &path) const {
        return m_index.modules.contains(path);
    }

    inline const QSet<QString> &resources() const { return m_index.resources; }

    QString entryPath() const;
    ScriptPluginResult resourcePath(const QString &relative) const;

    inline QString rootPath() const {
        return m_files ? m_files->rootPath() : QString();
    }

    std::optional<QByteArray> readResource(const QString &relative) const;

private:
    struct Index {
        QJsonObject metadata;
        QSet<QString> modules;
        QSet<QString> resources;
    };

    static ScriptPluginResult readIndex(const QHash<QString, QByteArray> &files,
                                        Kind kind, const QString &path,
                                        Index &index);
    ScriptPluginResult install(QHash<QString, QByteArray> files, Index index,
                               const QString &path);

    QString m_sourceRoot;
    std::unique_ptr<MemoryFileSystem> m_files;
    Index m_index;
};
#endif // SCRIPTPLUGINPACKAGE_H
