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

#ifndef LUAUMODULERESOLVER_H
#define LUAUMODULERESOLVER_H

#include <memory>

#include <QSet>
#include <QString>
#include <QStringList>

#include "Luau/FileResolver.h"

// File/module queries have no execution hooks or caller-owned Lua state.
// Runtime options extend these same paths and configuration limits.
class LuauModuleResolver {
public:
    struct Options {
        // Package stores contain direct-child packages.
        QString systemRoot;
        QString userRoot;
        // Optional read boundary. Module reads also allow configured stores.
        QString readRoot;
        // Stores of script repositories; only config inheritance is bounded.
        QStringList scriptStoreRoots;
        qsizetype maxConfigBytes = 1024 * 1024;
    };

    struct Result {
        enum class Kind {
            NotFound,
            File,
            ModuleDirectory,
            NamespaceDirectory,
            Ambiguous,
            Builtin
        };
        Kind kind = Kind::NotFound;
        QString path;
    };

public:
    LuauModuleResolver(const Options &options,
                       const QSet<QString> &builtinModules,
                       const QStringList &configRoots = {});
    ~LuauModuleResolver();
    // Override the initial config roots. An empty root disables config reads.
    void setConfigurationRoot(const QString &root);

public:
    // Reuses the native resolver VM; each query has fresh navigation/config
    // state and never executes the destination module. Completion may inspect
    // namespace directories without making them loadable.
    Result resolve(const QString &contextPath, const QString &requested,
                   bool includeDirectories = false);

    static std::shared_ptr<Luau::RequireSuggester> createPathSuggester(
        const QStringList &builtinModules, const QString &userModuleRoot,
        const QString &systemModuleRoot, LuauModuleResolver *resolver);

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

#endif // LUAUMODULERESOLVER_H
