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

#include "luauconfigfiles.h"

#include "class/file/fileutilities.h"
#include "runtime/scriptrepository.h"

namespace {
QString configPath(const QString &directory, const QString &name,
                   const QString &repositoryRoot, const QString &readRoot) {
    const auto path = FileUtilities::filePath(directory, name);
    if (!FileUtilities::isFile(path) ||
        (!repositoryRoot.isEmpty() &&
         !FileUtilities::containsPath(repositoryRoot, path)) ||
        (!readRoot.isEmpty() && !FileUtilities::containsPath(readRoot, path))) {
        return {};
    }
    return path;
}
} // namespace

LuauConfigFiles::Selection LuauConfigFiles::find(const QString &directory,
                                                 const QString &repositoryRoot,
                                                 const QString &readRoot) {
    if (directory.isEmpty() ||
        (!repositoryRoot.isEmpty() &&
         !FileUtilities::containsPath(repositoryRoot, directory)) ||
        (!readRoot.isEmpty() &&
         !FileUtilities::containsPath(readRoot, directory))) {
        return {};
    }
    return {configPath(directory, QStringLiteral(".luaurc"), repositoryRoot,
                       readRoot),
            configPath(directory, QStringLiteral(".config.luau"),
                       repositoryRoot, readRoot)};
}

bool LuauConfigFiles::allowsDirectory(const QString &directory,
                                      const QStringList &allowedRoots,
                                      const QStringList &scriptStoreRoots) {
    if (allowedRoots.isEmpty() ||
        !ScriptRepository::rootForPath(directory, scriptStoreRoots).isEmpty()) {
        return true;
    }
    for (const auto &root : allowedRoots) {
        if (FileUtilities::containsPath(root, directory)) {
            return true;
        }
    }
    return false;
}
