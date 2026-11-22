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

#ifndef SCRIPTBUILD_H
#define SCRIPTBUILD_H

#include <optional>

#include <QByteArray>
#include <QCoreApplication>
#include <QJsonObject>
#include <QMap>
#include <QSet>
#include <QString>
#include <QStringList>

#include "runtime/scriptchunk.h"

struct ScriptProject {
    QString root;
    QString entry;
    QString kind;
    QString path;
    QJsonObject metadata;
    QStringList resources;
    QStringList scripts;
    Luau::CompileOptions options;
    bool packageBytecode = false;
};

enum class ScriptBuildError {
    None,
    Project,
    Read,
    Compile,
    Write,
    Package,
    Signature
};

struct ScriptBuildResult {
    ScriptBuildError error = ScriptBuildError::None;
    QString message;

    inline explicit operator bool() const {
        return error == ScriptBuildError::None;
    }
};

struct ScriptProjectResult : ScriptBuildResult {
    ScriptProject project;
};

struct ScriptProjectFiles : ScriptBuildResult {
    QMap<QString, QByteArray> files;
    QSet<QString> modules;
    QSet<QString> resources;
    QSet<QString> configurations;
    QStringList warnings;
    QJsonObject metadata;
};

struct ScriptPackageOptions {
    std::optional<bool> bytecode;
    QString privateKey;
    bool optimizationSpecified = false;
    bool debugSpecified = false;
};

class ScriptBuild {
    Q_DECLARE_TR_FUNCTIONS(ScriptBuild)
public:
    static constexpr qsizetype MaxProjectFileSize = 1024 * 1024;

    static ScriptProjectResult openProject(const QString &path);
    static ScriptProjectResult normalizeProject(ScriptProject project);
    static ScriptBuildResult saveProject(const ScriptProject &project);
    static ScriptProjectFiles
    collect(const ScriptProject &project,
            const QMap<QString, QByteArray> &sources = {});
    static QJsonObject bundleMetadata(const ScriptProject &project,
                                      const ScriptProjectFiles &files,
                                      const QStringList &modules,
                                      const QString &entry, bool bytecode);
    static QByteArray newEntrySource(const QString &kind);
    static QString packageSuffix(const QString &kind);
    static ScriptBuildResult
    build(const QString &input, const QString &output, bool package,
          const Luau::CompileOptions &options = {},
          const ScriptPackageOptions &packageOptions = {});
};
#endif // SCRIPTBUILD_H
