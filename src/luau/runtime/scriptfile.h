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

#ifndef SCRIPTFILE_H
#define SCRIPTFILE_H

#include <optional>

#include <QString>
#include <QStringList>

enum class ScriptChunkFormat { Source, Bytecode };

// Candidate order is shared by module resolution, package entries and filters.
const QStringList &scriptFileSuffixes();
QStringList scriptFileCandidates(const QString &basePath);
QString stripScriptFileSuffix(QString path);
std::optional<ScriptChunkFormat> scriptChunkFormat(const QString &path);
bool isScriptEntryPath(const QString &path);

class ScriptFiles {
public:
    enum class Kind {
        Unknown,
        Source,
        Bytecode,
        Project,
        ScriptBundle,
        PluginBundle,
        DeviceBundle,
        Configuration,
        Definition
    };

public:
    static Kind kind(const QString &path);
    static QString suffix(Kind kind);
    static bool isProject(const QString &path);
    static bool isBundle(const QString &path);
    static bool isEditableSource(const QString &path);
    static bool isDocument(const QString &path);
    static bool isRunnable(const QString &path);
};

#endif // SCRIPTFILE_H
