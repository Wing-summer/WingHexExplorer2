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

#include "scriptfile.h"

#include "class/file/fileutilities.h"

const QStringList &scriptFileSuffixes() {
    static const QStringList suffixes = {
        QStringLiteral(".luau"), QStringLiteral(".lua"),
        QStringLiteral(".luauc"), QStringLiteral(".luac")};
    return suffixes;
}

QStringList scriptFileCandidates(const QString &basePath) {
    QStringList candidates;
    for (const auto &suffix : scriptFileSuffixes()) {
        candidates.append(basePath + suffix);
    }
    return candidates;
}

QString stripScriptFileSuffix(QString path) {
    if (scriptChunkFormat(path)) {
        path.truncate(path.lastIndexOf('.'));
    }
    return path;
}

std::optional<ScriptChunkFormat> scriptChunkFormat(const QString &path) {
    if (path.endsWith(QStringLiteral(".d.luau"), Qt::CaseInsensitive)) {
        return std::nullopt;
    }
    const auto suffix = FileUtilities::suffix(path);
    for (const auto &candidate : scriptFileSuffixes()) {
        if (suffix.compare(candidate.sliced(1), Qt::CaseInsensitive) == 0) {
            return candidate.endsWith('c') ? ScriptChunkFormat::Bytecode
                                           : ScriptChunkFormat::Source;
        }
    }
    return std::nullopt;
}

bool isScriptEntryPath(const QString &path) {
    return scriptChunkFormat(path).has_value() &&
           FileUtilities::fileName(path).compare(QStringLiteral(".config.luau"),
                                                 Qt::CaseInsensitive) != 0;
}

ScriptFiles::Kind ScriptFiles::kind(const QString &path) {
    const auto name = FileUtilities::fileName(path);
    if (name.compare(QStringLiteral(".luaurc"), Qt::CaseInsensitive) == 0 ||
        name.compare(QStringLiteral(".config.luau"), Qt::CaseInsensitive) ==
            0) {
        return Kind::Configuration;
    }
    if (name.endsWith(QStringLiteral(".d.luau"), Qt::CaseInsensitive)) {
        return Kind::Definition;
    }
    if (const auto format = scriptChunkFormat(path)) {
        return *format == ScriptChunkFormat::Source ? Kind::Source
                                                    : Kind::Bytecode;
    }
    for (auto candidate : {Kind::Project, Kind::ScriptBundle,
                           Kind::PluginBundle, Kind::DeviceBundle}) {
        if (name.endsWith(suffix(candidate), Qt::CaseInsensitive)) {
            return candidate;
        }
    }
    return Kind::Unknown;
}

QString ScriptFiles::suffix(Kind kind) {
    switch (kind) {
    case Kind::Source:
        return QStringLiteral(".luau");
    case Kind::Bytecode:
        return QStringLiteral(".luauc");
    case Kind::Project:
        return QStringLiteral(".wluaproj");
    case Kind::ScriptBundle:
        return QStringLiteral(".wscr");
    case Kind::PluginBundle:
        return QStringLiteral(".wingplg");
    case Kind::DeviceBundle:
        return QStringLiteral(".wingdrv");
    default:
        return {};
    }
}

bool ScriptFiles::isProject(const QString &path) {
    return kind(path) == Kind::Project;
}

bool ScriptFiles::isBundle(const QString &path) {
    const auto type = kind(path);
    return type == Kind::ScriptBundle || type == Kind::PluginBundle ||
           type == Kind::DeviceBundle;
}

bool ScriptFiles::isEditableSource(const QString &path) {
    return scriptChunkFormat(path) == ScriptChunkFormat::Source ||
           kind(path) == Kind::Definition;
}

bool ScriptFiles::isDocument(const QString &path) {
    const auto type = kind(path);
    return isEditableSource(path) || type == Kind::Project ||
           type == Kind::ScriptBundle || type == Kind::PluginBundle ||
           type == Kind::DeviceBundle;
}

bool ScriptFiles::isRunnable(const QString &path) {
    const auto type = kind(path);
    return type == Kind::Source || type == Kind::ScriptBundle ||
           type == Kind::Project;
}
