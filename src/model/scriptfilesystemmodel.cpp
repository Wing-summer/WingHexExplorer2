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

#include "scriptfilesystemmodel.h"

#include <utility>

#include <QDir>
#include <QFont>

#include "class/file/fileutilities.h"
#include "class/settings/thememanager.h"
#include "luau/runtime/scriptfile.h"

ScriptFileSystemModel::ScriptFileSystemModel(QObject *parent)
    : QFileSystemModel(parent) {
    setReadOnly(true);
}

QVariant ScriptFileSystemModel::headerData(int section,
                                           Qt::Orientation orientation,
                                           int role) const {
    if (orientation == Qt::Horizontal && role == Qt::DisplayRole &&
        section == BuildStatus) {
        return tr("Build status");
    }
    return QFileSystemModel::headerData(section, orientation, role);
}

QVariant ScriptFileSystemModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid()) {
        return {};
    }
    const auto info = fileInfo(index);
    const auto path = info.absoluteFilePath();
    const bool entry = path == m_entryPath;
    if (role == Qt::ToolTipRole ||
        (role == Qt::DisplayRole && index.column() == BuildStatus)) {
        const auto reason = m_reasons.value(
            path, info.isFile() ? tr("Not included") : QString());
        if (role == Qt::ToolTipRole) {
            return reason.isEmpty() ? path : path + '\n' + reason;
        }
        return reason;
    }
    if (role == Qt::FontRole && entry) {
        QFont font;
        font.setBold(true);
        return font;
    }
    if (role != Qt::DecorationRole || index.column() != Name) {
        return QFileSystemModel::data(index, role);
    }
    return ThemeManager::instance().standardIcon(fileIcon(info));
}

ThemeManager::StandardIcon
ScriptFileSystemModel::fileIcon(const QFileInfo &info) {
    using Icon = ThemeManager::StandardIcon;
    if (info.isDir()) {
        return Icon::ScriptProjectFolder;
    }
    switch (ScriptFiles::kind(info.fileName())) {
    case ScriptFiles::Kind::Source:
    case ScriptFiles::Kind::Bytecode:
        return Icon::Luau;
    case ScriptFiles::Kind::Project:
        return Icon::ScriptProjectFolder;
    case ScriptFiles::Kind::Configuration:
    case ScriptFiles::Kind::Definition:
        return Icon::ScriptSettings;
    case ScriptFiles::Kind::PluginBundle:
        return Icon::Plugin;
    case ScriptFiles::Kind::DeviceBundle:
        return Icon::Device;
    case ScriptFiles::Kind::ScriptBundle:
        return Icon::Script;
    default:
        return Icon::File;
    }
}

void ScriptFileSystemModel::setEntryPath(const QString &path) {
    const auto previous = index(m_entryPath);
    m_entryPath =
        path.isEmpty() ? QString() : FileUtilities::canonicalFilePath(path);
    if (previous.isValid()) {
        Q_EMIT dataChanged(previous, previous, {Qt::FontRole});
    }
    const auto current = index(m_entryPath);
    if (current.isValid()) {
        Q_EMIT dataChanged(current, current, {Qt::FontRole});
    }
}

void ScriptFileSystemModel::setProjectFiles(const QString &root,
                                            const ScriptProject &project,
                                            const ScriptProjectFiles &files) {
    const auto oldReasons = std::exchange(m_reasons, {});
    const QDir projectDirectory(root);
    for (const auto &path : files.resources) {
        m_reasons.insert(projectDirectory.filePath(path), tr("Resource"));
    }
    for (const auto &path : files.configurations) {
        m_reasons.insert(projectDirectory.filePath(path), tr("Configuration"));
    }
    for (const auto &path : files.modules) {
        m_reasons.insert(projectDirectory.filePath(path),
                         project.scripts.contains(path) ? tr("Explicit script")
                                                        : tr("Dependency"));
    }
    for (const auto &directory : project.resources) {
        m_reasons.insert(projectDirectory.filePath(directory),
                         tr("Resource directory"));
    }
    for (const auto &path : files.modules) {
        for (const auto &directory : project.resources) {
            if (path.startsWith(directory + '/')) {
                m_reasons.insert(projectDirectory.filePath(path),
                                 tr("Resource/script conflict"));
                m_reasons.insert(projectDirectory.filePath(directory),
                                 tr("Resource/script conflict"));
            }
        }
    }
    const auto entryReason = files.resources.contains(project.entry)
                                 ? tr("Entry") + QStringLiteral(", ") +
                                       tr("Resource/script conflict")
                                 : tr("Entry");
    m_reasons.insert(projectDirectory.filePath(project.entry), entryReason);
    if (!files) {
        m_reasons.insert(root, files.message);
    }
    QSet<QString> changed;
    for (auto it = oldReasons.cbegin(); it != oldReasons.cend(); ++it) {
        if (m_reasons.value(it.key()) != it.value()) {
            changed.insert(it.key());
        }
    }
    for (auto it = m_reasons.cbegin(); it != m_reasons.cend(); ++it) {
        if (oldReasons.value(it.key()) != it.value()) {
            changed.insert(it.key());
        }
    }
    for (const auto &path : changed) {
        const auto item = index(path);
        if (item.isValid()) {
            Q_EMIT dataChanged(item, item.siblingAtColumn(BuildStatus),
                               {Qt::DisplayRole, Qt::ToolTipRole});
        }
    }
}
