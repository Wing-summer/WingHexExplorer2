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

#include "luaumoduleresolver.h"

#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <QDir>
#include <QFileInfo>

#include "lua.h"
#include "lualib.h"

#include "Luau/FileResolver.h"
#include "Luau/StringUtils.h"

#include "class/file/fileutilities.h"
#include "luauconfigfiles.h"
#include "runtime/scriptfile.h"
#include "runtime/scriptrepository.h"
#include "wingluaurequire.h"

namespace {

void appendRequireAlias(QStringList &aliases, const QString &alias) {
    if (!aliases.contains(alias)) {
        aliases.append(alias);
    }
}

void appendPackageAliases(QStringList &aliases, const QString &root,
                          const QString &source) {
    if (root.isEmpty()) {
        return;
    }
    appendRequireAlias(aliases, source);
    const auto packages = FileUtilities::directoryEntries(
        root, QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot);
    for (const auto &package : packages) {
        QString name;
        if (package.isDir()) {
            name = package.fileName().toLower();
        } else if (scriptChunkFormat(package.fileName()).has_value()) {
            name = package.completeBaseName().toLower();
        } else {
            continue;
        }
        appendRequireAlias(aliases, name);
        appendRequireAlias(aliases, source + QLatin1Char('/') + name);
    }
}

class WingRequirePathNode final : public Luau::RequireNode {
public:
    WingRequirePathNode(QString basePath, QString contextPath,
                        std::string pathComponent,
                        const std::vector<Luau::RequireAlias> &aliases,
                        const std::vector<std::string> &builtinModules,
                        WingLuauRequire::ResolutionSession *resolver,
                        bool isDirectory, std::string builtinPath = {},
                        bool isBuiltinNamespace = false)
        : m_basePath(std::move(basePath)),
          m_contextPath(std::move(contextPath)),
          m_pathComponent(std::move(pathComponent)), m_aliases(aliases),
          m_builtinModules(builtinModules), m_resolver(resolver),
          m_isDirectory(isDirectory), m_builtinPath(std::move(builtinPath)),
          m_isBuiltinNamespace(isBuiltinNamespace) {}

    virtual std::string getPathComponent() const override {
        return m_pathComponent;
    }

    virtual std::vector<std::string> getTags() const override {
        return m_isDirectory ? std::vector<std::string>{"Directory"}
                             : std::vector<std::string>{};
    }

    virtual std::unique_ptr<Luau::RequireNode>
    resolvePathToNode(const std::string &path) const override {
        const std::string_view pathView(path);
        if (Luau::equalsLower(path, "@b") ||
            (pathView.size() >= 3 &&
             Luau::equalsLower(pathView.substr(0, 3), "@b/"))) {
            auto builtinPath =
                pathView.size() > 3 ? pathView.substr(3) : std::string_view{};
            if (!builtinPath.empty() && builtinPath.back() == '/') {
                builtinPath.remove_suffix(1);
            }
            const auto separator = builtinPath.find_last_of('/');
            const auto label = separator == std::string_view::npos
                                   ? builtinPath
                                   : builtinPath.substr(separator + 1);
            return makeBuiltinNode(builtinPath, label);
        }
        const auto requested = QString::fromStdString(path);
        const auto resolution =
            Luau::startsWith(path, "@")
                ? (m_resolver
                       ? m_resolver->resolve(m_contextPath, requested, true)
                       : WingLuauRequire::FileModuleResolution{})
                : WingLuauRequire::resolveFileModule(m_basePath, requested);
        return nodeForResolution(path, resolution);
    }

    virtual std::vector<std::unique_ptr<Luau::RequireNode>>
    getChildren() const override {
        std::vector<std::unique_ptr<Luau::RequireNode>> children;
        if (!m_isDirectory) {
            return children;
        }

        if (m_isBuiltinNamespace) {
            std::set<std::string> components;
            const auto prefixSize =
                m_builtinPath.empty() ? 0 : m_builtinPath.size() + 1;
            for (const auto &module : m_builtinModules) {
                if (module.size() < prefixSize) {
                    continue;
                }
                if (!m_builtinPath.empty() &&
                    (module[m_builtinPath.size()] != '/' ||
                     !Luau::equalsLower(std::string_view(module).substr(
                                            0, m_builtinPath.size()),
                                        m_builtinPath))) {
                    continue;
                }
                const std::string_view moduleView(module);
                const auto separator = moduleView.find('/', prefixSize);
                const auto component = moduleView.substr(
                    prefixSize, separator == std::string_view::npos
                                    ? std::string_view::npos
                                    : separator - prefixSize);
                if (!component.empty()) {
                    components.emplace(component);
                }
            }
            for (const auto &component : components) {
                const auto childPath = m_builtinPath.empty()
                                           ? component
                                           : m_builtinPath + '/' + component;
                auto child = makeBuiltinNode(childPath, component);
                if (child) {
                    children.emplace_back(std::move(child));
                }
            }
            return children;
        }

        QDir directory(m_basePath);
        directory.setFilter(QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot);
        directory.setSorting(QDir::Name);
        QSet<QString> seenComponents;
        const auto entries = directory.entryInfoList();
        for (const auto &entry : entries) {
            QString component;
            if (entry.isDir()) {
                component = entry.fileName();
            } else if (scriptChunkFormat(entry.fileName()).has_value()) {
                component = entry.completeBaseName();
                if (component.compare(QLatin1String("init"),
                                      Qt::CaseInsensitive) == 0) {
                    continue;
                }
            } else {
                continue;
            }

            if (component.isEmpty() || seenComponents.contains(component)) {
                continue;
            }
            seenComponents.insert(component);
            const auto resolution =
                WingLuauRequire::resolveFileModule(m_basePath, component);
            auto child = nodeForResolution(component.toStdString(), resolution);
            if (child) {
                children.emplace_back(std::move(child));
            }
        }
        return children;
    }

    virtual std::vector<Luau::RequireAlias>
    getAvailableAliases() const override {
        return m_aliases;
    }

private:
    std::unique_ptr<WingRequirePathNode>
    makeBuiltinNode(std::string_view builtinPath,
                    std::string_view label) const {
        bool registered = false;
        for (const auto &module : m_builtinModules) {
            if (Luau::equalsLower(module, builtinPath)) {
                registered = true;
                break;
            }
        }
        const auto prefixSize =
            builtinPath.empty() ? 0 : builtinPath.size() + 1;
        bool hasChildren = false;
        for (const auto &module : m_builtinModules) {
            if (module.size() > prefixSize &&
                (builtinPath.empty() ||
                 (module[builtinPath.size()] == '/' &&
                  Luau::equalsLower(
                      std::string_view(module).substr(0, builtinPath.size()),
                      builtinPath)))) {
                hasChildren = true;
                break;
            }
        }
        if (!registered && !hasChildren) {
            return nullptr;
        }
        return std::make_unique<WingRequirePathNode>(
            QString(), m_contextPath, std::string(label), m_aliases,
            m_builtinModules, m_resolver, hasChildren, std::string(builtinPath),
            true);
    }

    std::unique_ptr<WingRequirePathNode> nodeForResolution(
        std::string pathComponent,
        const WingLuauRequire::FileModuleResolution &resolution) const {
        using Kind = WingLuauRequire::FileModuleResolution::Kind;
        QString resolvedPath;
        bool isDirectory = false;
        switch (resolution.kind) {
        case Kind::File:
            resolvedPath = resolution.path;
            break;
        case Kind::ModuleDirectory:
            resolvedPath = FileUtilities::absoluteParentPath(resolution.path);
            isDirectory = true;
            break;
        case Kind::NamespaceDirectory:
            resolvedPath = resolution.path;
            isDirectory = true;
            break;
        case Kind::Builtin:
            return makeBuiltinNode(resolution.path.toStdString(),
                                   std::move(pathComponent));
        case Kind::NotFound:
        case Kind::Ambiguous:
            return nullptr;
        }

        return std::make_unique<WingRequirePathNode>(
            std::move(resolvedPath), m_contextPath, std::move(pathComponent),
            m_aliases, m_builtinModules, m_resolver, isDirectory);
    }

    QString m_basePath;
    QString m_contextPath;
    std::string m_pathComponent;
    const std::vector<Luau::RequireAlias> &m_aliases;
    const std::vector<std::string> &m_builtinModules;
    WingLuauRequire::ResolutionSession *m_resolver = nullptr;
    bool m_isDirectory = false;
    std::string m_builtinPath;
    bool m_isBuiltinNamespace = false;
};

class WingRequireSuggester final : public Luau::RequireSuggester {
public:
    WingRequireSuggester(std::vector<Luau::RequireAlias> aliases,
                         std::vector<std::string> builtinModules,
                         WingLuauRequire::ResolutionSession *resolver)
        : m_aliases(std::move(aliases)),
          m_builtinModules(std::move(builtinModules)), m_resolver(resolver) {}

private:
    virtual std::unique_ptr<Luau::RequireNode>
    getNode(const Luau::ModuleName &name) const override {
        const auto contextPath = QString::fromStdString(name);
        const QFileInfo context(contextPath);
        if (!context.isAbsolute()) {
            return nullptr;
        }
        return std::make_unique<WingRequirePathNode>(
            context.absolutePath(), contextPath, std::string(), m_aliases,
            m_builtinModules, m_resolver, true);
    }

    std::vector<Luau::RequireAlias> m_aliases;
    std::vector<std::string> m_builtinModules;
    WingLuauRequire::ResolutionSession *m_resolver = nullptr;
};

} // namespace

std::shared_ptr<Luau::RequireSuggester> LuauModuleResolver::createPathSuggester(
    const QStringList &builtinModules, const QString &userModuleRoot,
    const QString &systemModuleRoot, LuauModuleResolver *resolver) {
    QStringList requireAliases;
    if (!builtinModules.isEmpty()) {
        appendRequireAlias(requireAliases, QStringLiteral("b"));
    }
    for (const auto &module : builtinModules) {
        QString prefix;
        const auto parts = module.split(QLatin1Char('/'));
        for (const auto &part : parts) {
            prefix = prefix.isEmpty() ? part : prefix + QLatin1Char('/') + part;
            appendRequireAlias(requireAliases, prefix);
        }
    }
    appendPackageAliases(requireAliases, userModuleRoot, QStringLiteral("u"));
    appendPackageAliases(requireAliases, systemModuleRoot, QStringLiteral("s"));

    std::vector<Luau::RequireAlias> aliases;
    aliases.reserve(std::size_t(requireAliases.size()));
    for (const auto &alias : std::as_const(requireAliases)) {
        aliases.emplace_back(alias.toStdString());
    }

    std::vector<std::string> builtinModulePaths;
    builtinModulePaths.reserve(std::size_t(builtinModules.size()));
    for (const auto &module : builtinModules) {
        builtinModulePaths.emplace_back(module.toStdString());
    }
    return std::make_shared<WingRequireSuggester>(
        std::move(aliases), std::move(builtinModulePaths), resolver);
}

struct LuauModuleResolver::Impl {
    WingLuauRequire navigator;
    WingLuauRequire::ResolutionQuery query;
    std::unique_ptr<lua_State, decltype(&lua_close)> state{luaL_newstate(),
                                                           &lua_close};
};

LuauModuleResolver::LuauModuleResolver(const Options &options,
                                       const QSet<QString> &builtinModules,
                                       const QStringList &configRoots)
    : m_impl(std::make_unique<Impl>()) {
    auto &navigator = m_impl->navigator;
    navigator.m_resolutionQuery = &m_impl->query;
    m_impl->query.roots = configRoots;
    WingLuauRequire::Options runtimeOptions;
    static_cast<Options &>(runtimeOptions) = options;
    if (!m_impl->state ||
        !navigator.initRequire(m_impl->state.get(), runtimeOptions)) {
        throw std::runtime_error("Cannot initialize module resolution session");
    }
    luaL_openlibs(m_impl->state.get());
    for (const auto &name : builtinModules) {
        const QString normalized = name.toLower();
        navigator.m_builtinModules.insert(normalized);
        QString prefix;
        for (auto &part : normalized.split('/')) {
            prefix = prefix.isEmpty() ? part : prefix + '/' + part;
            navigator.m_builtinNamespaces.insert(prefix);
        }
    }
}

LuauModuleResolver::~LuauModuleResolver() = default;

LuauModuleResolver::Result
LuauModuleResolver::resolve(const QString &contextPath,
                            const QString &requested, bool includeDirectories) {
    using Node = WingLuauRequire::Node;
    using Scope = WingLuauRequire::Scope;
    using NodeKind = WingLuauRequire::NodeKind;
    using FileModuleResolution = Result;
    if (requested.isEmpty() || requested.contains(':')) {
        return {};
    }
    const QFileInfo context(contextPath);
    const bool physicalContext = context.isAbsolute();
    if (!requested.startsWith('@')) {
        return WingLuauRequire::resolveFileModule(
            physicalContext ? context.absolutePath() : QDir::currentPath(),
            requested);
    }
    // Use the runtime's native resolver, including configuration aliases.
    // Analysis records the destination without executing the resolved module.
    auto &navigator = m_impl->navigator;
    auto &query = m_impl->query;
    auto &state = m_impl->state;
    query.resolution = {};
    query.includeDirectories = includeDirectories;
    navigator.m_knownChunks.clear();
    lua_settop(state.get(), 0);
    // Require's result cache would skip the destination-recording load
    // callback. Reuse the VM, but resolve every query against the current
    // filesystem.
    navigator.clearRequireCache();
    const QString chunk =
        physicalContext ? '@' + contextPath : QStringLiteral("=wing-analysis");
    if (physicalContext) {
        Node source;
        source.scope = Scope::External;
        source.kind = NodeKind::ExternalFile;
        source.physicalPath =
            WingLuauRequire::normalizeExistingPath(contextPath);
        if (const auto owned = navigator.mapAbsolutePathToNode(
                Scope::User, navigator.m_options.userRoot, source.physicalPath,
                false)) {
            source = *owned;
        } else if (const auto owned = navigator.mapAbsolutePathToNode(
                       Scope::System, navigator.m_options.systemRoot,
                       source.physicalPath, false)) {
            source = *owned;
        }
        navigator.m_knownChunks.insert(chunk, source);
    }
    const auto initialize = +[](luarequire_Configuration *config) {
        WingLuauRequire::configInit(config);
        config->reset = +[](lua_State *L, void *context, const char *chunk) {
            auto *navigator = static_cast<WingLuauRequire *>(context);
            const auto known =
                navigator->m_knownChunks.constFind(QString::fromUtf8(chunk));
            if (known != navigator->m_knownChunks.cend()) {
                // The requiring document may exist only in the editor buffer.
                navigator->m_current = known.value();
                navigator->m_configBoundary = ScriptRepository::rootForPath(
                    navigator->configDirectory(),
                    navigator->m_options.scriptStoreRoots);
                return NAVIGATE_SUCCESS;
            }
            return WingLuauRequire::cbReset(L, context, chunk);
        };
        config->get_config_status = +[](lua_State *L, void *context) {
            auto *navigator = static_cast<WingLuauRequire *>(context);
            auto *query = navigator->m_resolutionQuery;
            const auto directory = navigator->configDirectory();
            if (!LuauConfigFiles::allowsDirectory(
                    directory, query->roots,
                    navigator->m_options.scriptStoreRoots)) {
                return CONFIG_ABSENT;
            }
            const auto status = WingLuauRequire::cbGetConfigStatus(L, context);
            if (status == CONFIG_AMBIGUOUS) {
                query->resolution.kind = FileModuleResolution::Kind::Ambiguous;
            }
            return status;
        };
        config->to_alias_fallback =
            +[](lua_State *L, void *context, const char *alias) {
                const auto result =
                    WingLuauRequire::cbToAliasFallback(L, context, alias);
                if (result == NAVIGATE_AMBIGUOUS) {
                    static_cast<WingLuauRequire *>(context)
                        ->m_resolutionQuery->resolution.kind =
                        FileModuleResolution::Kind::Ambiguous;
                }
                return result;
            };
        config->to_child = +[](lua_State *L, void *context, const char *name) {
            const auto result = WingLuauRequire::cbToChild(L, context, name);
            if (result == NAVIGATE_AMBIGUOUS) {
                static_cast<WingLuauRequire *>(context)
                    ->m_resolutionQuery->resolution.kind =
                    FileModuleResolution::Kind::Ambiguous;
            }
            return result;
        };
        config->is_module_present = +[](lua_State *L, void *context) {
            auto *navigator = static_cast<WingLuauRequire *>(context);
            auto *query = navigator->m_resolutionQuery;
            if (!query->includeDirectories) {
                return WingLuauRequire::cbIsModulePresent(L, context);
            }

            // Completion needs the navigated node even when it cannot be
            // loaded (for example @u or an alias to a namespace directory).
            const auto &node = navigator->m_current;
            using Kind = FileModuleResolution::Kind;
            if (node.kind == NodeKind::Builtin) {
                query->resolution = {Kind::Builtin, node.builtinPath};
            } else if (node.kind == NodeKind::ModuleFile ||
                       node.kind == NodeKind::ExternalFile) {
                query->resolution = {Kind::File, node.physicalPath};
            } else if (node.kind == NodeKind::ScopeRoot) {
                query->resolution = {Kind::NamespaceDirectory,
                                     navigator->rootForScope(node.scope)};
            } else if (node.kind == NodeKind::ModuleDirectory) {
                query->resolution = {Kind::ModuleDirectory,
                                     navigator->loadPathForNode(node)};
            } else {
                query->resolution = {Kind::NamespaceDirectory,
                                     node.physicalPath};
            }
            // Stop before require tries to load or cache this query result.
            return false;
        };
        config->load = +[](lua_State *L, void *context, const char *,
                           const char *, const char *) {
            auto *navigator = static_cast<WingLuauRequire *>(context);
            auto *query = navigator->m_resolutionQuery;
            if (navigator->m_current.kind == NodeKind::Builtin) {
                query->resolution = {FileModuleResolution::Kind::Builtin,
                                     navigator->m_current.builtinPath};
            } else {
                query->resolution = {
                    FileModuleResolution::Kind::File,
                    navigator->loadPathForNode(navigator->m_current)};
            }
            lua_pushboolean(L, true);
            return 1;
        };
    };
    luarequire_pushproxyrequire(state.get(), initialize,
                                static_cast<WingLuauRequire *>(&navigator));
    const auto requestBytes = requested.toUtf8();
    const auto contextBytes = chunk.toUtf8();
    lua_pushlstring(state.get(), requestBytes.constData(), requestBytes.size());
    lua_pushlstring(state.get(), contextBytes.constData(), contextBytes.size());
    if (lua_pcall(state.get(), 2, 1, 0) != LUA_OK &&
        query.resolution.kind != FileModuleResolution::Kind::Ambiguous &&
        !includeDirectories) {
        return {};
    }
    return query.resolution;
}

void LuauModuleResolver::setConfigurationRoot(const QString &root) {
    m_impl->navigator.m_options.configurationRoot = [root](lua_State *) {
        return root;
    };
    m_impl->query.roots.clear();
}
