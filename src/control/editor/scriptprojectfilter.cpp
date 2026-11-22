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

#include "scriptprojectfilter.h"

#include "class/file/fileutilities.h"
#include "luau/runtime/scriptfile.h"

ScriptProjectFilter::ScriptProjectFilter(ScriptFileSystemModel *model,
                                         QObject *parent)
    : QSortFilterProxyModel(parent), m_files(model) {
    setSourceModel(model);
}

void ScriptProjectFilter::setInventory(const QString &root,
                                       const QSet<QString> &paths) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
    beginFilterChange();
#endif
    m_visible.clear();
    if (!root.isEmpty()) {
        includePath(root);
        for (const auto &relative : paths) {
            if (!ScriptFiles::isProject(relative)) {
                includePath(FileUtilities::filePath(root, relative));
            }
        }
    }
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
    endFilterChange(Direction::Rows);
#else
    invalidateFilter();
#endif
}

bool ScriptProjectFilter::filterAcceptsRow(int row,
                                           const QModelIndex &parent) const {
    return m_visible.contains(m_files->filePath(
        m_files->index(row, ScriptFileSystemModel::Name, parent)));
}

bool ScriptProjectFilter::filterAcceptsColumn(int column,
                                              const QModelIndex &) const {
    return column == ScriptFileSystemModel::Name ||
           column == ScriptFileSystemModel::BuildStatus;
}

void ScriptProjectFilter::includePath(QString path) {
    while (!path.isEmpty() && !m_visible.contains(path)) {
        m_visible.insert(path);
        const auto parent = FileUtilities::absoluteParentPath(path);
        if (parent == path) {
            break;
        }
        path = parent;
    }
}
