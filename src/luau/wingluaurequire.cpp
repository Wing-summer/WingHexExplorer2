/*==============================================================================
 ** Copyright (C) 2026-2029 WingSummer
 **
 ** This program is free software: you can redistribute it and/or modify it
 ** under the terms of the GNU Affero General Public License as published by the
 ** Free Software Foundation, version 3.
 **
 ** This program is distributed in the hope that it will be useful, but WITHOUT
 ** ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 ** FITNESS FOR A PARTICULAR PURPOSE. See the GNU Affero General Public License
 ** for more details.
 **
 ** You should have received a copy of the GNU Affero General Public License
 ** along with this program. If not, see <https://www.gnu.org/licenses/>.
 ** =============================================================================
 */

#include "wingluaurequire.h"

#include <cstring>
#include <string>
#include <utility>

#include <QCryptographicHash>
#include <QDebug>
#include <qlatin1stringview.h>
#include <qnamespace.h>

#include "lua.h"
#include "lualib.h"

#include "Luau/Common.h"

#include "class/file/fileutilities.h"
#include "luauconfigfiles.h"
#include "runtime/scriptrepository.h"

LUAU_FASTFLAG(LuauCyclicRequireShortCircuit)

namespace {

void freezeModule(lua_State *L, int index, QSet<const void *> &seen) {
    if (!lua_istable(L, index)) {
        return;
    }
    const auto identity = lua_topointer(L, index);
    if (seen.contains(identity)) {
        return;
    }
    seen.insert(identity);
    index = lua_absindex(L, index);
    lua_pushnil(L);
    while (lua_next(L, index)) {
        freezeModule(L, -1, seen);
        lua_pop(L, 1);
    }
    lua_setreadonly(L, index, true);
}

} // namespace

std::shared_ptr<Luau::RequireSuggester> WingLuauRequire::createPathSuggester(
    const QStringList &builtinModules, const QString &userModuleRoot,
    const QString &systemModuleRoot, ResolutionSession *resolver) {
    return LuauModuleResolver::createPathSuggester(
        builtinModules, userModuleRoot, systemModuleRoot, resolver);
}

WingLuauRequire::WingLuauRequire() {}

bool WingLuauRequire::initRequire(lua_State *L, Options options) {
    if (!L) {
        return false;
    }

    m_builtinLoaders.clear();
    m_builtinModules.clear();
    m_builtinNamespaces.clear();
    m_knownChunks.clear();
    m_state = L;
    m_options = std::move(options);
    m_options.systemRoot = normalizeRoot(m_options.systemRoot);
    m_options.userRoot = normalizeRoot(m_options.userRoot);
    m_options.readRoot = normalizeRoot(m_options.readRoot);
    return true;
}

void WingLuauRequire::installRequire() {
    if (!m_state) {
        return;
    }

    const int top = lua_gettop(m_state);

    // Keep the native Luau require as the first upvalue of the adapter.
    luarequire_pushrequire(m_state, &WingLuauRequire::configInit, this);
    lua_pushlightuserdata(m_state, this);
    lua_pushboolean(m_state, false);
    lua_pushcclosurek(m_state, &WingLuauRequire::cbRequireDispatch, "require",
                      3, &WingLuauRequire::cbRequireContinuation);
    lua_setglobal(m_state, "require");

    LUAU_ASSERT(lua_gettop(m_state) == top);
}

void WingLuauRequire::installProxyRequire(const char *globalName) {
    if (!m_state || !globalName || !*globalName) {
        return;
    }

    const int top = lua_gettop(m_state);
    luarequire_pushproxyrequire(m_state, &WingLuauRequire::configInit, this);
    lua_pushlightuserdata(m_state, this);
    lua_pushboolean(m_state, true);
    lua_pushcclosurek(m_state, &WingLuauRequire::cbRequireDispatch,
                      "proxyrequire", 3,
                      &WingLuauRequire::cbRequireContinuation);
    lua_setglobal(m_state, globalName);
    LUAU_ASSERT(lua_gettop(m_state) == top);
}

bool WingLuauRequire::registerBuiltinValue(const QString &moduleName,
                                           int valueIndex) {
    if (!m_state) {
        qCritical("lua_State is null");
        return false;
    }

    const auto normalized = normalizeBuiltinName(moduleName);
    if (normalized.isEmpty()) {
        qCritical("invalid builtin module name");
        return false;
    }

    const int top = lua_gettop(m_state);
    const int absoluteValueIndex = lua_absindex(m_state, valueIndex);
    if (absoluteValueIndex <= 0 || absoluteValueIndex > top) {
        qCritical("invalid Lua value index");
        return false;
    }

    if (m_options.readonlyBuiltins) {
        QSet<const void *> seen;
        freezeModule(m_state, absoluteValueIndex, seen);
    }
    auto normalizedName = normalized.toUtf8();
    auto normalizedNameData = normalizedName.constData();

    lua_pushcfunction(m_state, luarequire_registermodule,
                      "luarequire_registermodule");
    lua_pushfstring(m_state, "@b/%s", normalizedNameData);
    lua_pushvalue(m_state, absoluteValueIndex);

    const int status = lua_pcall(m_state, 2, 0, 0);
    if (status != LUA_OK) {
        const char *message = lua_tostring(m_state, -1);
        if (message) {
            qCritical("%s", message);
        } else {
            qCritical("register builtin failed");
        }
        lua_settop(m_state, top);
        return false;
    }

    // Keep a private registry copy as well. Luau's registered-module table
    // is intentionally an internal implementation detail, while this table
    // lets the host loader serve the builtin when @<name> resolves through
    // the normal alias fallback without colliding with another package source.
    lua_getfield(m_state, LUA_REGISTRYINDEX, builtinRegistryKey());
    if (lua_isnil(m_state, -1)) {
        lua_pop(m_state, 1);
        lua_newtable(m_state);
        lua_pushvalue(m_state, -1);
        lua_setfield(m_state, LUA_REGISTRYINDEX, builtinRegistryKey());
    }

    lua_pushvalue(m_state, absoluteValueIndex);
    lua_setfield(m_state, -2, normalizedNameData);
    lua_pop(m_state, 1);

    m_builtinModules.insert(normalized);

    const auto parts = normalized.split('/', Qt::SkipEmptyParts);
    QString prefix;
    for (const auto &part : parts) {
        prefix = prefix.isEmpty() ? part : prefix + QStringLiteral("/") + part;
        m_builtinNamespaces.insert(prefix);
    }

    lua_settop(m_state, top);
    return true;
}

bool WingLuauRequire::registerBuiltinLoader(
    const QString &moduleName, std::function<int(lua_State *)> loader) {
    const auto normalized = normalizeBuiltinName(moduleName);
    if (!m_state || normalized.isEmpty() || !loader ||
        m_builtinModules.contains(normalized)) {
        return false;
    }
    auto entry = std::make_shared<BuiltinLoader>();
    entry->load = std::move(loader);
    m_builtinLoaders.insert(normalized, std::move(entry));
    m_builtinModules.insert(normalized);
    QString prefix;
    for (auto &part : normalized.split('/', Qt::SkipEmptyParts)) {
        prefix = prefix.isEmpty() ? part : prefix + '/' + part;
        m_builtinNamespaces.insert(prefix);
    }
    return true;
}

int WingLuauRequire::cbBuiltinLoad(lua_State *L) {
    auto *entry =
        static_cast<BuiltinLoader *>(lua_touserdata(L, lua_upvalueindex(1)));
    try {
        return entry->load(L);
    } catch (const std::exception &error) {
        lua_pushstring(L, error.what());
    }
    lua_error(L);
}

void WingLuauRequire::clearRequireCache() {
    if (!m_state) {
        return;
    }

    lua_pushcfunction(m_state, luarequire_clearcache, "luarequire_clearcache");
    lua_call(m_state, 0, 0);
}

void WingLuauRequire::clearRequireCacheEntry(const char *cacheKey) {
    if (!m_state || qstrlen(cacheKey) == 0) {
        return;
    }

    lua_pushcfunction(m_state, luarequire_clearcacheentry,
                      "luarequire_clearcacheentry");
    lua_pushstring(m_state, cacheKey);
    lua_call(m_state, 1, 0);
}

const WingLuauRequire::Options &WingLuauRequire::options() const {
    return m_options;
}

QString WingLuauRequire::callerChunkname(lua_State *L) {
    if (!L) {
        return {};
    }

    lua_Debug ar;
    int level = 1;
    do {
        if (!lua_getinfo(L, level++, "s", &ar)) {
            return {};
        }
    } while (ar.what[0] == 'C');

    return ar.source ? QString::fromUtf8(ar.source) : QString();
}

QString WingLuauRequire::normalizeRoot(const QString &input) {
    auto path = FileUtilities::normalizedPath(input);
#ifdef Q_OS_WIN
    path = path.toLower();
#endif
    return path;
}

QString WingLuauRequire::normalizeExistingPath(const QString &input) {
    return normalizeRoot(input);
}

QString WingLuauRequire::joinPath(const QString &base, const QString &name) {
    return QDir::cleanPath(FileUtilities::filePath(base, name));
}

bool WingLuauRequire::pathEqualOrBelow(const QString &path,
                                       const QString &root) {
    return FileUtilities::containsPath(root, path);
}

bool WingLuauRequire::canReadPath(const QString &path) const {
    return m_options.readRoot.isEmpty() ||
           pathEqualOrBelow(path, m_options.readRoot) ||
           (!m_options.systemRoot.isEmpty() &&
            pathEqualOrBelow(path, m_options.systemRoot)) ||
           (!m_options.userRoot.isEmpty() &&
            pathEqualOrBelow(path, m_options.userRoot));
}

QString WingLuauRequire::relativePath(const QString &root,
                                      const QString &path) {
    QString relative = FileUtilities::relativeFilePath(root, path);
    relative = QDir::cleanPath(QDir::fromNativeSeparators(relative));
    if (relative == QLatin1String(".")) {
        relative.clear();
    }
    return relative;
}

bool WingLuauRequire::isFileModuleCandidate(const QFileInfo &info) {
    return info.exists() && info.isFile();
}

WingLuauRequire::FileModuleResolution
WingLuauRequire::resolveFileModule(const QString &basePath,
                                   const QString &requestedPath) {
    if (basePath.isEmpty() || requestedPath.isEmpty()) {
        return {};
    }

    const auto targetPath = joinPath(basePath, requestedPath);
    const QFileInfo targetInfo(targetPath);
    if (!targetInfo.suffix().isEmpty()) {
        if (isFileModuleCandidate(targetInfo)) {
            return {FileModuleResolution::Kind::File,
                    normalizeExistingPath(targetPath)};
        }
        // Compiled projects replace source extensions while retaining the
        // module layout. Preserve explicit source imports after compilation.
        if (!targetInfo.exists() &&
            scriptChunkFormat(targetPath) == ScriptChunkFormat::Source) {
            QStringList compiledCandidates;
            for (auto &candidate :
                 scriptFileCandidates(stripScriptFileSuffix(targetPath))) {
                if (scriptChunkFormat(candidate) ==
                        ScriptChunkFormat::Bytecode &&
                    isFileModuleCandidate(QFileInfo(candidate))) {
                    compiledCandidates.append(candidate);
                }
            }
            if (compiledCandidates.size() > 1) {
                return {FileModuleResolution::Kind::Ambiguous, {}};
            }
            if (compiledCandidates.size() == 1) {
                return {FileModuleResolution::Kind::File,
                        normalizeExistingPath(compiledCandidates.first())};
            }
        }
        if (targetInfo.exists() && targetInfo.isDir()) {
            QString initPath;
            const auto initStatus = directoryInitStatus(targetPath, &initPath);
            if (initStatus == InitStatus::Ambiguous) {
                return {FileModuleResolution::Kind::Ambiguous, {}};
            }
            if (initStatus == InitStatus::Present) {
                return {FileModuleResolution::Kind::ModuleDirectory, initPath};
            }
            return {FileModuleResolution::Kind::NamespaceDirectory,
                    normalizeExistingPath(targetPath)};
        }
        return {};
    }

    QStringList candidates;
    for (auto &candidate : scriptFileCandidates(targetPath)) {
        if (isFileModuleCandidate(QFileInfo(candidate))) {
            candidates.append(candidate);
        }
    }
    const bool hasDirectory = targetInfo.exists() && targetInfo.isDir();
    if (candidates.size() + int(hasDirectory) > 1) {
        return {FileModuleResolution::Kind::Ambiguous, {}};
    }
    if (!candidates.isEmpty()) {
        return {FileModuleResolution::Kind::File,
                normalizeExistingPath(candidates.first())};
    }
    if (!hasDirectory) {
        return {};
    }

    QString initPath;
    const auto initStatus = directoryInitStatus(targetPath, &initPath);
    if (initStatus == InitStatus::Ambiguous) {
        return {FileModuleResolution::Kind::Ambiguous, {}};
    }
    if (initStatus == InitStatus::Present) {
        return {FileModuleResolution::Kind::ModuleDirectory, initPath};
    }

    return {FileModuleResolution::Kind::NamespaceDirectory,
            normalizeExistingPath(targetPath)};
}

WingLuauRequire::FileModuleResolution
WingLuauRequire::resolveModule(const QString &contextPath,
                               const QString &requested, const Options &options,
                               const QSet<QString> &builtinModules,
                               const QStringList &configRoots) {
    return ResolutionSession(options, builtinModules, configRoots)
        .resolve(contextPath, requested);
}

bool WingLuauRequire::isSafeModulePath(const QString &input) {
    if (input.isEmpty()) {
        return false;
    }

    QString path = QDir::fromNativeSeparators(input);
    while (path.startsWith('/')) {
        path.remove(0, 1);
    }

    if (path.isEmpty() || path == QLatin1String(".")) {
        return false;
    }

    const auto parts = path.split('/', Qt::KeepEmptyParts);
    for (const auto &part : parts) {
        if (part.isEmpty() || part == QLatin1String(".") ||
            part == QLatin1String("..")) {
            return false;
        }
    }

    return true;
}

QString WingLuauRequire::normalizeBuiltinName(const QString &input) {
    QString normalized = QDir::fromNativeSeparators(input).trimmed();
    while (normalized.startsWith('/')) {
        normalized.remove(0, 1);
    }

    // Builtins have one canonical public namespace: @b/<module>. Do not
    // silently reinterpret another @-prefixed name as a builtin.
    if (normalized.startsWith('@')) {
        if (!normalized.startsWith(QLatin1String("@b/"), Qt::CaseInsensitive)) {
            return {};
        }
        normalized.remove(0, 3);
    }

    normalized = QDir::cleanPath(normalized);
    while (normalized.startsWith(QLatin1String("./"))) {
        normalized.remove(0, 2);
    }
    if (!isSafeModulePath(normalized)) {
        return {};
    }
    normalized = normalized.toLower();
    return normalized;
}

QString WingLuauRequire::builtinChunknameFor(const QString &moduleName) {
    return QStringLiteral("@b/") + moduleName;
}

QString WingLuauRequire::externalChunkname(const Node &node) {
    const QString physical = normalizeExistingPath(node.physicalPath);
    const QByteArray digest =
        QCryptographicHash::hash(physical.toUtf8(), QCryptographicHash::Sha256)
            .toHex();
    const QString name = QFileInfo(physical).completeBaseName();
    return QStringLiteral("@x/") + QString::fromLatin1(digest) +
           (name.isEmpty() ? QString() : QStringLiteral("/") + name);
}

WingLuauRequire::Node
WingLuauRequire::makeScopeRootNode(Scope scope, const QString &physicalRoot,
                                   bool explicitSource) {
    Node node;
    node.scope = scope;
    node.kind = NodeKind::ScopeRoot;
    node.physicalPath = physicalRoot;
    node.rootPath = physicalRoot;
    node.explicitSource = explicitSource;
    return node;
}

bool WingLuauRequire::isModuleNode(const Node &node) const {
    switch (node.kind) {
    case NodeKind::Builtin:
        return m_builtinModules.contains(node.builtinPath);

    case NodeKind::ModuleFile:
    case NodeKind::ExternalFile:
        return QFileInfo(node.physicalPath).isFile();

    case NodeKind::ModuleDirectory:
    case NodeKind::ExternalDirectory:
        return directoryInitStatus(node.physicalPath) == InitStatus::Present;

    case NodeKind::ScopeRoot:
    case NodeKind::Directory:
        return false;
    }

    return false;
}

WingLuauRequire::AliasSources
WingLuauRequire::findAliasSources(const QString &alias) const {
    AliasSources result;
    if (alias.isEmpty()) {
        return result;
    }

    // A builtin namespace is considered an owner of the shorthand
    // namespace. The exact module is checked later by
    // isModuleNode()/m_builtinModules.
    result.builtin = m_builtinNamespaces.contains(alias);
    result.user = findPackageInScope(Scope::User, alias);
    result.system = findPackageInScope(Scope::System, alias);
    return result;
}

QString WingLuauRequire::sourcePrefixForNode(const Node &node) const {
    if (node.kind == NodeKind::Builtin) {
        return QStringLiteral("@b/");
    }

    if (node.scope == Scope::User) {
        return QStringLiteral("@u/");
    }

    if (node.scope == Scope::System) {
        return QStringLiteral("@s/");
    }

    return QStringLiteral("@x/");
}

WingLuauRequire::InitStatus
WingLuauRequire::directoryInitStatus(const QString &directory,
                                     QString *loadPath) {
    QStringList candidates;
    for (auto &candidate :
         scriptFileCandidates(joinPath(directory, QStringLiteral("init")))) {
        if (isFileModuleCandidate(QFileInfo(candidate))) {
            candidates.append(candidate);
        }
    }
    if (candidates.size() > 1) {
        return InitStatus::Ambiguous;
    }
    if (candidates.isEmpty()) {
        return InitStatus::None;
    }
    if (loadPath) {
        *loadPath = normalizeExistingPath(candidates.first());
    }
    return InitStatus::Present;
}

WingLuauRequire::Candidate WingLuauRequire::makeCandidateFromBase(
    const QString &base, Scope scope, const QString &rootPath,
    const QString &component, const QString &packageName,
    bool explicitSource) const {
    Candidate result;

    if (component.isEmpty() || component == QLatin1String(".") ||
        component == QLatin1String("..") || component.contains('/')) {
        return result;
    }

    const QString basePath = normalizeExistingPath(base);
    if (basePath.isEmpty()) {
        return result;
    }

    const auto resolution = resolveFileModule(basePath, component);
    using ResolutionKind = FileModuleResolution::Kind;
    if (resolution.kind == ResolutionKind::Ambiguous) {
        result.result = Candidate::Result::Ambiguous;
        return result;
    }

    if (resolution.kind == ResolutionKind::NotFound) {
        return result;
    }

    Node node;
    node.scope = scope;
    node.rootPath = rootPath;
    node.packageName = packageName;
    node.explicitSource = explicitSource;

    if (resolution.kind == ResolutionKind::File) {
        result.result = Candidate::Result::Success;
        node.kind = (scope == Scope::External) ? NodeKind::ExternalFile
                                               : NodeKind::ModuleFile;
        node.physicalPath = resolution.path;
        result.node = node;
        return result;
    }

    if (resolution.kind == ResolutionKind::ModuleDirectory ||
        resolution.kind == ResolutionKind::NamespaceDirectory) {
        result.result = Candidate::Result::Success;
        node.kind =
            resolution.kind == ResolutionKind::ModuleDirectory
                ? ((scope == Scope::External) ? NodeKind::ExternalDirectory
                                              : NodeKind::ModuleDirectory)
                : ((scope == Scope::External) ? NodeKind::ExternalDirectory
                                              : NodeKind::Directory);
        node.physicalPath = resolution.kind == ResolutionKind::ModuleDirectory
                                ? QFileInfo(resolution.path).absolutePath()
                                : resolution.path;
        result.node = node;
        return result;
    }

    return result;
}

WingLuauRequire::Candidate
WingLuauRequire::resolveChildFromSingleRoot(const QString &root, Scope scope,
                                            const QString &component,
                                            bool explicitSource) const {
    if (root.isEmpty()) {
        return {};
    }

    return makeCandidateFromBase(root, scope, root, component, component,
                                 explicitSource);
}

WingLuauRequire::Candidate
WingLuauRequire::resolveChild(const QString &component) const {
    // A module directory exposes its children, but its reserved init file
    // is not itself a child module. Keep this rule on the actual navigation
    // path, not in makeCandidateFromBase(), which also resolves package roots.
    if (m_current.kind == NodeKind::ModuleDirectory &&
        component == QLatin1String("init")) {
        return {};
    }

    switch (m_current.kind) {
    case NodeKind::ScopeRoot:
        if (m_current.scope == Scope::System) {
            return resolveChildFromSingleRoot(m_options.systemRoot,
                                              Scope::System, component,
                                              m_current.explicitSource);
        }

        if (m_current.scope == Scope::User) {
            return resolveChildFromSingleRoot(m_options.userRoot, Scope::User,
                                              component,
                                              m_current.explicitSource);
        }

        return {};

    case NodeKind::Builtin: {
        const QString child = m_current.builtinPath.isEmpty()
                                  ? component.toLower()
                                  : m_current.builtinPath +
                                        QStringLiteral("/") +
                                        component.toLower();

        // Builtins form a logical registry tree, not a filesystem root.
        // A registered module can also have registered descendants, so a
        // node may act as both a module and a namespace.
        if (!m_builtinNamespaces.contains(child)) {
            return {};
        }

        Candidate result;
        result.result = Candidate::Result::Success;
        result.node.scope = Scope::External;
        result.node.kind = NodeKind::Builtin;
        result.node.builtinPath = child;
        return result;
    }

    case NodeKind::Directory:
    case NodeKind::ModuleDirectory:
    case NodeKind::ExternalDirectory:
        return makeCandidateFromBase(
            m_current.physicalPath, m_current.scope, m_current.rootPath,
            component, m_current.packageName, m_current.explicitSource);

    case NodeKind::ModuleFile:
    case NodeKind::ExternalFile:
        return {};
    }

    return {};
}

QString WingLuauRequire::rootForScope(Scope scope) const {
    switch (scope) {
    case Scope::System:
        return m_options.systemRoot;
    case Scope::User:
        return m_options.userRoot;
    case Scope::External:
        break;
    }

    return {};
}

WingLuauRequire::PackageLookup
WingLuauRequire::findPackageInScope(Scope scope,
                                    const QString &packageName) const {
    const QString root = rootForScope(scope);
    if (root.isEmpty()) {
        return {};
    }

    const Candidate candidate =
        resolveChildFromSingleRoot(root, scope, packageName, false);

    return {candidate.result, candidate.node};
}

WingLuauRequire::PackageLookup
WingLuauRequire::findInstalledPackage(const QString &packageName) const {
    const PackageLookup user = findPackageInScope(Scope::User, packageName);
    const PackageLookup system = findPackageInScope(Scope::System, packageName);
    const bool hasUser = user.result == Candidate::Result::Success;
    const bool hasSystem = system.result == Candidate::Result::Success;

    if (user.result == Candidate::Result::Ambiguous ||
        system.result == Candidate::Result::Ambiguous) {
        return {Candidate::Result::Ambiguous, {}};
    }
    if (hasUser && hasSystem) {
        return {Candidate::Result::Ambiguous, {}};
    }
    if (hasUser) {
        return user;
    }
    if (hasSystem) {
        return system;
    }
    return {};
}

QString WingLuauRequire::chunknameForNode(const Node &node) const {
    if (node.kind == NodeKind::Builtin) {
        const QString logical = node.builtinPath;
        if (logical.isEmpty()) {
            return {};
        }
        return sourcePrefixForNode(node) + logical;
    }

    if (node.scope == Scope::External) {
        return externalChunkname(node);
    }
    if (node.kind == NodeKind::ScopeRoot || node.packageName.isEmpty()) {
        return {};
    }

    const QString relative = relativePath(node.rootPath, node.physicalPath);
    QStringList parts = relative.split('/', Qt::SkipEmptyParts);
    if (!parts.isEmpty()) {
        // Handle both:
        //   foo/
        // and:
        //   foo.luau
        // as package root "foo".
        const QString firstLogical = stripScriptFileSuffix(parts.front());

        if (firstLogical.compare(node.packageName, Qt::CaseInsensitive) == 0) {
            parts.removeFirst();
        }
    }

    // A file module contributes its filename without .luau/.lua.
    if (node.kind == NodeKind::ModuleFile && !parts.isEmpty()) {
        parts.last() = stripScriptFileSuffix(parts.last());
    }

    const QString rest = parts.join('/');
    const QString logical = rest.isEmpty()
                                ? node.packageName
                                : node.packageName + QStringLiteral("/") + rest;

    return sourcePrefixForNode(node) + logical;
}

QString WingLuauRequire::loadPathForNode(const Node &node) const {
    if (node.kind == NodeKind::Builtin) {
        return QStringLiteral("builtin:") + node.builtinPath;
    }

    if (node.kind == NodeKind::ModuleFile ||
        node.kind == NodeKind::ExternalFile) {
        return normalizeExistingPath(node.physicalPath);
    }

    if (node.kind == NodeKind::ModuleDirectory ||
        node.kind == NodeKind::ExternalDirectory) {
        QString loadPath;
        if (directoryInitStatus(node.physicalPath, &loadPath) ==
            InitStatus::Present) {
            return loadPath;
        }
    }

    return {};
}

QString WingLuauRequire::cacheKeyForNode(const Node &node) const {
    if (node.kind == NodeKind::Builtin) {
        return QStringLiteral("builtin:") + node.builtinPath;
    }

    const QString loadPath = loadPathForNode(node);
    if (loadPath.isEmpty()) {
        return {};
    }

    QString key = QStringLiteral("file:") + normalizeExistingPath(loadPath);
#ifdef Q_OS_WIN
    key = key.toLower();
#endif
    return key;
}

QString WingLuauRequire::configDirectory() const {
    switch (m_current.kind) {
    case NodeKind::Builtin:
        // Builtins have no filesystem location and therefore no project
        // configuration scope of their own.
        return {};
    case NodeKind::ScopeRoot:
    case NodeKind::Directory:
    case NodeKind::ModuleDirectory:
    case NodeKind::ExternalDirectory:
        return m_current.physicalPath;
    case NodeKind::ModuleFile:
    case NodeKind::ExternalFile:
        return QFileInfo(m_current.physicalPath).absolutePath();
    }

    return {};
}

WingLuauRequire::ConfigFile WingLuauRequire::configFile() const {
    const auto files = LuauConfigFiles::find(
        configDirectory(), m_configBoundary, m_options.readRoot);
    if (files.isAmbiguous()) {
        return {CONFIG_AMBIGUOUS, {}};
    }
    if (!files.jsonPath.isEmpty()) {
        return {CONFIG_PRESENT_JSON, files.jsonPath};
    }
    if (!files.luauPath.isEmpty()) {
        return {CONFIG_PRESENT_LUAU, files.luauPath};
    }
    return {};
}

std::optional<WingLuauRequire::Node>
WingLuauRequire::mapAbsolutePathToNode(Scope scope, const QString &root,
                                       const QString &physical,
                                       bool explicitSource) const {
    if (root.isEmpty() || !pathEqualOrBelow(physical, root)) {
        return std::nullopt;
    }

    const QFileInfo info(physical);
    Node node;
    node.scope = scope;
    node.rootPath = root;
    node.explicitSource = explicitSource;

    const QString relative = relativePath(root, physical);
    const QStringList parts = relative.split('/', Qt::SkipEmptyParts);
    if (parts.isEmpty()) {
        return makeScopeRootNode(scope, root, explicitSource);
    }

    if (info.isFile() && parts.size() == 1) {
        node.packageName = stripScriptFileSuffix(parts.front());
    } else {
        node.packageName = parts.front();
    }

    if (info.isDir()) {
        const InitStatus initStatus = directoryInitStatus(physical);
        if (initStatus == InitStatus::Ambiguous) {
            return std::nullopt;
        }

        node.kind = initStatus == InitStatus::Present
                        ? NodeKind::ModuleDirectory
                        : NodeKind::Directory;
        node.physicalPath = physical;
        return node;
    }

    if (!info.isFile()) {
        return std::nullopt;
    }

    const QString fileName = info.fileName();
    const QString parent = normalizeExistingPath(info.absolutePath());
    if (stripScriptFileSuffix(fileName).compare(QStringLiteral("init"),
                                                Qt::CaseInsensitive) == 0 &&
        scriptChunkFormat(fileName)) {
        node.kind = NodeKind::ModuleDirectory;
        node.physicalPath = parent;
        return node;
    }

    if (scriptChunkFormat(fileName)) {
        node.kind = NodeKind::ModuleFile;
        node.physicalPath = physical;
        return node;
    }

    return std::nullopt;
}

luarequire_NavigateResult
WingLuauRequire::resetToChunkname(const char *chunkname) {
    if (!chunkname) {
        return NAVIGATE_NOT_FOUND;
    }

    const QString key = QString::fromUtf8(chunkname);

    // Treat the REPL as a script rooted at the process working directory.
    // This enables the same filesystem and package requires as file scripts.
    if (key.startsWith('=')) {
        m_current = {};
        m_current.scope = Scope::External;
        m_current.kind = NodeKind::ExternalFile;
        m_current.physicalPath = normalizeExistingPath(
            joinPath(QDir::currentPath(), QStringLiteral(".__wing_repl__")));
        return m_current.physicalPath.isEmpty() ? NAVIGATE_NOT_FOUND
                                                : NAVIGATE_SUCCESS;
    }

    // Exact known chunk names take priority.
    //
    // This is essential for hidden-source names:
    //
    //     @json
    //
    // may actually represent a User, System, or Builtin node. The exact
    // Node recorded when the chunkname was generated is authoritative.
    const auto known = m_knownChunks.constFind(key);

    if (known != m_knownChunks.constEnd()) {
        m_current = known.value();
        return isModuleNode(m_current) ? NAVIGATE_SUCCESS : NAVIGATE_NOT_FOUND;
    }

    // ScriptMachine loads file scripts with an @-prefixed filesystem path
    // (for example "@/home/user/project/main.luau"). These are not aliases:
    // restore the source node so both relative paths and alias config lookup
    // start from the requiring file's real directory.
    const QString sourcePath = key.sliced(1);
    if (QFileInfo(sourcePath).isAbsolute()) {
        const QByteArray absolutePath = sourcePath.toUtf8();
        return jumpToAbsolutePath(absolutePath.constData());
    }

    if (!key.startsWith('@')) {
        return NAVIGATE_NOT_FOUND;
    }

    const QStringList parts = key.sliced(1).split('/', Qt::SkipEmptyParts);
    if (parts.isEmpty()) {
        return NAVIGATE_NOT_FOUND;
    }

    const QString first = parts.front();

    // ------------------------------------------------------------
    // Explicit Builtin:
    //
    //     @b/json
    // ------------------------------------------------------------
    if (first.compare(QLatin1String("b"), Qt::CaseInsensitive) == 0) {
        if (parts.size() < 2) {
            return NAVIGATE_NOT_FOUND;
        }

        const QString builtinPath = parts.sliced(1).join('/').toLower();

        if (!m_builtinModules.contains(builtinPath)) {
            return NAVIGATE_NOT_FOUND;
        }

        m_current = {};
        m_current.scope = Scope::External;
        m_current.kind = NodeKind::Builtin;
        m_current.builtinPath = builtinPath;

        return NAVIGATE_SUCCESS;
    }

    // ------------------------------------------------------------
    // Explicit System/User:
    //
    //     @s/foo/bar
    //     @u/foo/bar
    // ------------------------------------------------------------
    const bool isSysPak =
        first.compare(QLatin1String("s"), Qt::CaseInsensitive) == 0;
    const bool isUsrPak =
        first.compare(QLatin1String("u"), Qt::CaseInsensitive) == 0;
    if (isSysPak || isUsrPak) {
        const Scope scope = isSysPak ? Scope::System : Scope::User;

        if (scope == Scope::System && m_options.systemRoot.isEmpty()) {
            return NAVIGATE_NOT_FOUND;
        }

        if (scope == Scope::User && m_options.userRoot.isEmpty()) {
            return NAVIGATE_NOT_FOUND;
        }

        if (parts.size() < 2) {
            return NAVIGATE_NOT_FOUND;
        }

        m_current = makeScopeRootNode(scope, {}, true);

        for (int i = 1; i < parts.size(); ++i) {
            const Candidate candidate = resolveChild(parts.at(i));

            if (candidate.result == Candidate::Result::Ambiguous) {
                return NAVIGATE_AMBIGUOUS;
            }

            if (candidate.result != Candidate::Result::Success) {
                return NAVIGATE_NOT_FOUND;
            }

            m_current = candidate.node;
        }

        return isModuleNode(m_current) ? NAVIGATE_SUCCESS : NAVIGATE_NOT_FOUND;
    }

    // ------------------------------------------------------------
    // Hidden-source shorthand, retained for compatibility with previously
    // generated chunknames:
    //
    //     @json
    //     @json/encoder
    //
    // The source can only be reconstructed safely if exactly one of
    // Builtin/User/System owns the first alias component.
    // ------------------------------------------------------------

    const AliasSources sources = findAliasSources(first);
    if (sources.ambiguous()) {
        return NAVIGATE_AMBIGUOUS;
    }

    if (sources.count() != 1) {
        return NAVIGATE_NOT_FOUND;
    }

    // Builtin shorthand:
    //
    //     @json
    //     @json/encoder
    //
    // uses the full logical builtin path. Unlike filesystem modules,
    // the complete builtin path must be registered.
    if (sources.builtin) {
        const QString builtinPath = parts.join('/').toLower();
        if (!m_builtinModules.contains(builtinPath)) {
            return NAVIGATE_NOT_FOUND;
        }

        m_current = {};
        m_current.scope = Scope::External;
        m_current.kind = NodeKind::Builtin;
        m_current.builtinPath = builtinPath;

        return NAVIGATE_SUCCESS;
    }

    // User/System shorthand.
    m_current = sources.hasUser() ? sources.user.node : sources.system.node;

    for (int i = 1; i < parts.size(); ++i) {
        const Candidate candidate = resolveChild(parts.at(i));

        if (candidate.result == Candidate::Result::Ambiguous) {
            return NAVIGATE_AMBIGUOUS;
        }

        if (candidate.result != Candidate::Result::Success) {
            return NAVIGATE_NOT_FOUND;
        }

        m_current = candidate.node;
    }

    // A shorthand chunkname must resolve to an actual module, never merely
    // to a directory/namespace.
    return isModuleNode(m_current) ? NAVIGATE_SUCCESS : NAVIGATE_NOT_FOUND;
}

luarequire_NavigateResult
WingLuauRequire::jumpToAbsolutePath(const char *path) {
    if (!path) {
        return NAVIGATE_NOT_FOUND;
    }

    const auto physical = normalizeExistingPath(QString::fromUtf8(path));
    if (physical.isEmpty()) {
        return NAVIGATE_NOT_FOUND;
    }

    std::optional<Node> systemNode;
    std::optional<Node> userNode;

    if (!m_options.systemRoot.isEmpty()) {
        systemNode = mapAbsolutePathToNode(Scope::System, m_options.systemRoot,
                                           physical, false);
    }

    if (!m_options.userRoot.isEmpty()) {
        userNode = mapAbsolutePathToNode(Scope::User, m_options.userRoot,
                                         physical, false);
    }

    // A deliberately overlapping systemRoot/userRoot is ambiguous for an
    // absolute alias target. Do not silently choose one scope.
    if (systemNode && userNode) {
        return NAVIGATE_AMBIGUOUS;
    }

    if (systemNode) {
        m_current = *systemNode;
        return NAVIGATE_SUCCESS;
    }

    if (userNode) {
        m_current = *userNode;
        return NAVIGATE_SUCCESS;
    }

    QFileInfo info(physical);
    if (info.isFile()) {
        auto filename = info.fileName();
        if (!scriptChunkFormat(filename)) {
            return NAVIGATE_NOT_FOUND;
        }

        m_current = {};
        m_current.scope = Scope::External;
        m_current.kind = NodeKind::ExternalFile;
        m_current.physicalPath = physical;
        return NAVIGATE_SUCCESS;
    }

    if (info.isDir()) {
        const InitStatus initStatus = directoryInitStatus(physical);
        if (initStatus == InitStatus::Ambiguous) {
            return NAVIGATE_AMBIGUOUS;
        }

        m_current = {};
        m_current.scope = Scope::External;
        m_current.kind = NodeKind::ExternalDirectory;
        m_current.physicalPath = physical;
        return NAVIGATE_SUCCESS;
    }

    return NAVIGATE_NOT_FOUND;
}

int WingLuauRequire::cbRequireDispatch(lua_State *L) {
    auto *self = static_cast<WingLuauRequire *>(
        lua_tolightuserdata(L, lua_upvalueindex(2)));
    const bool isProxyRequire = lua_toboolean(L, lua_upvalueindex(3));

    if (!self || !L) {
        luaL_error(L, "invalid WingLuauRequire context");
    }

    lua_settop(L, isProxyRequire ? 2 : 1);

    const char *rawPath = luaL_checkstring(L, 1);
    const QString requested =
        QDir::fromNativeSeparators(QString::fromUtf8(rawPath));
    const QString requirerChunkname =
        isProxyRequire ? QString::fromUtf8(luaL_checkstring(L, 2))
                       : callerChunkname(L);
    const bool relativePath = requested.startsWith(QLatin1String("./")) ||
                              requested.startsWith(QLatin1String("../"));
    if (relativePath && requirerChunkname.startsWith('=')) {
        luaL_error(L, "relative require paths are not supported from the REPL");
    }

    // Pass the path and proxy chunkname unchanged to Luau.Require. In
    // particular, @package paths go through configured aliases and the host
    // fallback; only @b/ paths use Luau's registered-module fast path.
    lua_pushvalue(L, lua_upvalueindex(1));
    lua_insert(L, 1);
    return lua_callyieldable(L, isProxyRequire ? 2 : 1, 1);
}

// The native require continuation caches a module result when its loader
// resumes. This adapter must also be yieldable so task scheduling can suspend
// module execution without losing the caller's require frame.
int WingLuauRequire::cbRequireContinuation(lua_State *L, int status) {
    if (status != LUA_OK) {
        lua_error(L);
    }
    return 1;
}

bool WingLuauRequire::cbIsRequireAllowed(lua_State *, void *ctx,
                                         const char *requirerChunkname) {
    auto *self = static_cast<WingLuauRequire *>(ctx);
    if (!self || !requirerChunkname) {
        return false;
    }

    const QString source = QString::fromUtf8(requirerChunkname);
    return source.startsWith('@') || source.startsWith('=');
}

luarequire_NavigateResult
WingLuauRequire::cbReset(lua_State *L, void *ctx,
                         const char *requirerChunkname) {
    auto *self = static_cast<WingLuauRequire *>(ctx);
    if (!self) {
        return NAVIGATE_NOT_FOUND;
    }
    const auto result = self->resetToChunkname(requirerChunkname);
    self->m_configBoundary =
        result == NAVIGATE_SUCCESS
            ? ScriptRepository::rootForPath(self->configDirectory(),
                                            self->m_options.scriptStoreRoots)
            : QString();
    if (self->m_options.configurationRoot) {
        self->m_configBoundary = self->m_options.configurationRoot(L);
    }
    return result;
}

luarequire_NavigateResult WingLuauRequire::cbJumpToAlias(lua_State *, void *ctx,
                                                         const char *path) {
    auto *self = static_cast<WingLuauRequire *>(ctx);
    return self ? self->jumpToAbsolutePath(path) : NAVIGATE_NOT_FOUND;
}

luarequire_NavigateResult
WingLuauRequire::cbToAliasOverride(lua_State *, void *ctx,
                                   const char *aliasUnprefixed) {
    auto *self = static_cast<WingLuauRequire *>(ctx);
    if (!self || !aliasUnprefixed) {
        return NAVIGATE_NOT_FOUND;
    }

    const QString alias = QString::fromUtf8(aliasUnprefixed);

    // @s and @u are reserved host aliases and intentionally override
    // project configuration aliases.
    if (alias.compare(QLatin1String("s"), Qt::CaseInsensitive) == 0) {
        if (self->m_options.systemRoot.isEmpty()) {
            return NAVIGATE_NOT_FOUND;
        }
        self->m_current = makeScopeRootNode(Scope::System, {}, true);
        return NAVIGATE_SUCCESS;
    }

    if (alias.compare(QLatin1String("u"), Qt::CaseInsensitive) == 0) {
        if (self->m_options.userRoot.isEmpty()) {
            return NAVIGATE_NOT_FOUND;
        }
        self->m_current = makeScopeRootNode(Scope::User, {}, true);
        return NAVIGATE_SUCCESS;
    }

    // Registered @b/<module> values are returned by Luau's fast path. If a
    // builtin path is missing, navigate from the builtin namespace so Luau
    // reports the missing child component instead of an invalid @b alias.
    if (alias.compare(QLatin1String("b"), Qt::CaseInsensitive) == 0) {
        self->m_current = {};
        self->m_current.scope = Scope::External;
        self->m_current.kind = NodeKind::Builtin;
        return NAVIGATE_SUCCESS;
    }

    return NAVIGATE_NOT_FOUND;
}

luarequire_NavigateResult
WingLuauRequire::cbToAliasFallback(lua_State *, void *ctx,
                                   const char *aliasUnprefixed) {
    auto *self = static_cast<WingLuauRequire *>(ctx);

    if (!self || !aliasUnprefixed) {
        return NAVIGATE_NOT_FOUND;
    }

    const QString packageName = QString::fromUtf8(aliasUnprefixed);

    if (!isSafeModulePath(packageName) || packageName.contains('/')) {
        return NAVIGATE_NOT_FOUND;
    }

    // @b is reserved for explicitly registered builtins and must never
    // fall through to a package named "b". @s and @u are handled by
    // to_alias_override().
    if (packageName.compare(QLatin1String("b"), Qt::CaseInsensitive) == 0 ||
        packageName.compare(QLatin1String("s"), Qt::CaseInsensitive) == 0 ||
        packageName.compare(QLatin1String("u"), Qt::CaseInsensitive) == 0) {
        return NAVIGATE_NOT_FOUND;
    }

    // Installed-package shorthand is deliberately the final fallback so
    // .luaurc / .config.luau aliases keep precedence.
    //
    // At this point project configuration did not resolve the alias.
    // Compare every Host source using the same shared logic used by
    // chunknameForNode() and resetToChunkname().
    const AliasSources sources = self->findAliasSources(packageName);
    if (sources.ambiguous()) {
        return NAVIGATE_AMBIGUOUS;
    }

    switch (sources.count()) {
    case 0:
        return NAVIGATE_NOT_FOUND;
    case 1:
        break;
    default:
        return NAVIGATE_AMBIGUOUS;
    }

    if (sources.builtin) {
        // Builtin shorthand is a logical registry node, not a filesystem root.
        self->m_current = {};
        self->m_current.scope = Scope::External;
        self->m_current.kind = NodeKind::Builtin;
        self->m_current.builtinPath = packageName;
        return NAVIGATE_SUCCESS;
    }

    self->m_current =
        sources.hasUser() ? sources.user.node : sources.system.node;

    return NAVIGATE_SUCCESS;
}

luarequire_NavigateResult WingLuauRequire::cbToParent(lua_State *, void *ctx) {
    auto *self = static_cast<WingLuauRequire *>(ctx);
    if (!self) {
        return NAVIGATE_NOT_FOUND;
    }

    if (self->m_current.kind == NodeKind::ScopeRoot) {
        return NAVIGATE_NOT_FOUND;
    }

    if (self->m_current.kind == NodeKind::Builtin) {
        const int slash = self->m_current.builtinPath.lastIndexOf('/');
        if (slash < 0) {
            return NAVIGATE_NOT_FOUND;
        }

        self->m_current.builtinPath = self->m_current.builtinPath.left(slash);
        return NAVIGATE_SUCCESS;
    }

    if (self->m_current.physicalPath.isEmpty()) {
        return NAVIGATE_NOT_FOUND;
    }

    const QString parent = normalizeExistingPath(
        QFileInfo(self->m_current.physicalPath).absolutePath());
    if (parent.isEmpty() || parent == self->m_current.physicalPath) {
        return NAVIGATE_NOT_FOUND;
    }

    // Stop at a package-store boundary instead of leaking into the parent
    // directory that happens to contain the store.
    if (!self->m_current.rootPath.isEmpty() &&
        parent == self->m_current.rootPath) {
        self->m_current = makeScopeRootNode(self->m_current.scope, parent,
                                            self->m_current.explicitSource);
        return NAVIGATE_SUCCESS;
    }

    self->m_current.physicalPath = parent;
    if (self->m_current.scope == Scope::External) {
        self->m_current.kind = NodeKind::ExternalDirectory;
    } else {
        self->m_current.kind = NodeKind::Directory;
    }
    return NAVIGATE_SUCCESS;
}

luarequire_NavigateResult WingLuauRequire::cbToChild(lua_State *, void *ctx,
                                                     const char *name) {
    auto *self = static_cast<WingLuauRequire *>(ctx);
    if (!self || !name) {
        return NAVIGATE_NOT_FOUND;
    }

    const QString component = QString::fromUtf8(name);
    if (component.isEmpty() || component == QLatin1String(".")) {
        return NAVIGATE_SUCCESS;
    }

    if (component == QLatin1String("..")) {
        return WingLuauRequire::cbToParent(nullptr, ctx);
    }

    const Candidate candidate = self->resolveChild(component);
    if (candidate.result == Candidate::Result::Ambiguous) {
        return NAVIGATE_AMBIGUOUS;
    }
    if (candidate.result != Candidate::Result::Success) {
        return NAVIGATE_NOT_FOUND;
    }

    self->m_current = candidate.node;
    return NAVIGATE_SUCCESS;
}

bool WingLuauRequire::cbIsModulePresent(lua_State *, void *ctx) {
    auto *self = static_cast<WingLuauRequire *>(ctx);
    if (!self) {
        return false;
    }
    switch (self->m_current.kind) {
    case NodeKind::Builtin:
        return self->m_builtinModules.contains(self->m_current.builtinPath);
    case NodeKind::ModuleFile:
    case NodeKind::ExternalFile:
        return QFileInfo(self->m_current.physicalPath).isFile();
    case NodeKind::ModuleDirectory:
    case NodeKind::ExternalDirectory:
        return self->directoryInitStatus(self->m_current.physicalPath) ==
               InitStatus::Present;
    case NodeKind::ScopeRoot:
    case NodeKind::Directory:
        return false;
    }
    return false;
}

luarequire_WriteResult WingLuauRequire::writeString(const QString &value,
                                                    char *buffer,
                                                    size_t bufferSize,
                                                    size_t *sizeOut) {
    if (!buffer || !sizeOut) {
        return WRITE_FAILURE;
    }

    const QByteArray utf8 = value.toUtf8();
    const auto total = utf8.size();
    const size_t required = total + 1;

    if (bufferSize < required) {
        *sizeOut = required;
        return WRITE_BUFFER_TOO_SMALL;
    }

    memcpy(buffer, utf8.constData(), total);
    buffer[total] = '\0';
    *sizeOut = required;
    return WRITE_SUCCESS;
}

luarequire_WriteResult WingLuauRequire::cbGetChunkname(lua_State *, void *ctx,
                                                       char *buffer,
                                                       size_t bufferSize,
                                                       size_t *sizeOut) {
    auto *self = static_cast<WingLuauRequire *>(ctx);
    if (!self || !cbIsModulePresent(nullptr, self)) {
        return WRITE_FAILURE;
    }

    const QString chunkname = self->chunknameForNode(self->m_current);
    if (chunkname.isEmpty()) {
        return WRITE_FAILURE;
    }

    self->m_knownChunks.insert(chunkname, self->m_current);
    return writeString(chunkname, buffer, bufferSize, sizeOut);
}

luarequire_WriteResult WingLuauRequire::cbGetLoadname(lua_State *, void *ctx,
                                                      char *buffer,
                                                      size_t bufferSize,
                                                      size_t *sizeOut) {
    auto *self = static_cast<WingLuauRequire *>(ctx);
    if (!self || !cbIsModulePresent(nullptr, self)) {
        return WRITE_FAILURE;
    }

    const QString loadName = self->loadPathForNode(self->m_current);
    if (loadName.isEmpty()) {
        return WRITE_FAILURE;
    }

    return writeString(loadName, buffer, bufferSize, sizeOut);
}

luarequire_WriteResult WingLuauRequire::cbGetCacheKey(lua_State *L, void *ctx,
                                                      char *buffer,
                                                      size_t bufferSize,
                                                      size_t *sizeOut) {
    auto *self = static_cast<WingLuauRequire *>(ctx);
    if (!self || !cbIsModulePresent(nullptr, self)) {
        return WRITE_FAILURE;
    }

    QString cacheKey = self->cacheKeyForNode(self->m_current);
    if (cacheKey.isEmpty()) {
        return WRITE_FAILURE;
    }

    if (self->m_options.moduleCacheKey) {
        cacheKey = self->m_options.moduleCacheKey(L, cacheKey);
    }
    return writeString(cacheKey, buffer, bufferSize, sizeOut);
}

luarequire_ConfigStatus WingLuauRequire::cbGetConfigStatus(lua_State *L,
                                                           void *ctx) {
    auto *self = static_cast<WingLuauRequire *>(ctx);
    if (self && self->m_options.configurationRoot) {
        const auto root = self->m_options.configurationRoot(L);
        if (root.isEmpty() ||
            !FileUtilities::containsPath(root, self->configDirectory())) {
            return CONFIG_ABSENT;
        }
    }
    return self ? self->configFile().status : CONFIG_ABSENT;
}

luarequire_WriteResult WingLuauRequire::cbGetConfig(lua_State *, void *ctx,
                                                    char *buffer,
                                                    size_t bufferSize,
                                                    size_t *sizeOut) {
    auto *self = static_cast<WingLuauRequire *>(ctx);
    if (!self || !buffer || !sizeOut) {
        return WRITE_FAILURE;
    }

    const QString path = self->configFile().path;
    if (path.isEmpty()) {
        return WRITE_FAILURE;
    }

    if (!self->canReadPath(path)) {
        return WRITE_FAILURE;
    }
    const auto data = readScriptData(path, self->m_options.maxConfigBytes);
    if (!data || data.bytes.contains('\0')) {
        return WRITE_FAILURE;
    }
    const auto &contents = data.bytes;
    const size_t required = size_t(contents.size()) + 1;
    if (bufferSize < required) {
        *sizeOut = required;
        return WRITE_BUFFER_TOO_SMALL;
    }
    std::memcpy(buffer, contents.constData(), size_t(contents.size()));
    buffer[contents.size()] = '\0';
    *sizeOut = required;
    return WRITE_SUCCESS;
}

int WingLuauRequire::cbGetLuauConfigTimeout(lua_State *, void *) {
    // Luau uses a negative duration for unlimited configuration execution.
    return -1;
}

int WingLuauRequire::cbLoad(lua_State *L, void *ctx, const char *,
                            const char *chunkname, const char *loadname) {
    auto *self = static_cast<WingLuauRequire *>(ctx);
    if (!self || !loadname || !chunkname) {
        luaL_error(L, "invalid require loader context");
    }

    const QString loadName = QString::fromUtf8(loadname);
    if (loadName.startsWith(QStringLiteral("builtin:"), Qt::CaseInsensitive)) {
        const QString builtinPath = loadName.sliced(8);
        if (!self->m_builtinModules.contains(builtinPath)) {
            luaL_error(L, "builtin module '%s' is not registered", loadname);
        }

        if (auto entry = self->m_builtinLoaders.value(builtinPath)) {
            if (entry->state == BuiltinLoader::State::Loading) {
                luaL_error(L, "Cyclic builtin initialization: %s", loadname);
            }
            if (entry->state == BuiltinLoader::State::Failed) {
                lua_pushstring(L, entry->error.toUtf8().constData());
                lua_error(L);
            }
            if (entry->state == BuiltinLoader::State::Pending) {
                entry->state = BuiltinLoader::State::Loading;
                lua_pushlightuserdata(L, entry.get());
                lua_pushcclosure(L, cbBuiltinLoad, "builtinLoader", 1);
                if (lua_pcall(L, 0, 1, 0) != LUA_OK) {
                    entry->error = QString::fromUtf8(lua_tostring(L, -1));
                    entry->state = BuiltinLoader::State::Failed;
                    lua_error(L);
                }
                if (!lua_istable(L, -1) && !lua_isfunction(L, -1)) {
                    entry->state = BuiltinLoader::State::Failed;
                    entry->error = QStringLiteral(
                        "Builtin loader must return one table or function");
                    luaL_error(L, "%s", entry->error.toUtf8().constData());
                }
                lua_State *main = lua_mainthread(L);
                lua_pushvalue(L, -1);
                if (main != L) {
                    lua_xmove(L, main, 1);
                }
                const bool registered =
                    self->registerBuiltinValue(builtinPath, -1);
                lua_pop(main, 1);
                if (!registered) {
                    entry->state = BuiltinLoader::State::Failed;
                    entry->error =
                        QStringLiteral("Cannot retain builtin loader result");
                    luaL_error(L, "%s", entry->error.toUtf8().constData());
                }
                entry->state = BuiltinLoader::State::Ready;
                return 1;
            }
        }

        lua_getfield(L, LUA_REGISTRYINDEX, builtinRegistryKey());
        lua_getfield(L, -1, builtinPath.toUtf8().constData());

        if (lua_isnil(L, -1)) {
            lua_pop(L, 2);
            luaL_error(L, "builtin module '%s' is not available", loadname);
        }

        lua_remove(L, -2);
        return 1;
    }

    // module needs to run in a new thread, isolated from the rest
    // note: we create ML on main thread so that it doesn't inherit
    // environment of L
    lua_State *gl = lua_mainthread(L);
    lua_State *ml = lua_newthread(gl);
    lua_xmove(gl, L, 1);

    // new thread needs to have the globals sandboxed
    luaL_sandboxthread(ml);

    int loadStatus = LUA_OK;

    // Physical and virtual files use the same Qt reader; policy is separate.
    {
        if (!self->canReadPath(loadName)) {
            luaL_error(L, "module path is outside the allowed root: %s",
                       loadname);
        }
        const auto file = readScriptFile(loadName);
        if (!file) {
            luaL_error(L, "%s", file.message.toUtf8().constData());
        }
        const auto &callback = self->m_options.onLuauFileLoading;
        if (callback && !callback(L, ml, loadName, file.bytes, file.format)) {
            luaL_error(L, "failed to load module '%s'", loadname);
        }
        const auto loaded = loadScriptChunk(
            ml, file.bytes, QString::fromUtf8(chunkname), file.format,
            self->m_options.compilationOptions
                ? self->m_options.compilationOptions(L)
                : Luau::CompileOptions{});
        if (!loaded) {
            lua_pushstring(ml, loaded.message.toUtf8().constData());
            loadStatus = LUA_ERRSYNTAX;
        } else {
            if (self->m_options.onChunkLoaded) {
                self->m_options.onChunkLoaded(ml);
            }
            if (self->m_options.onLuauFileLoaded) {
                self->m_options.onLuauFileLoaded(ml, loadName, file.bytes);
            }
        }
    }

    if (loadStatus != LUA_OK) {
        if (lua_isstring(ml, -1)) {
            luaL_error(L, "error loading module: %s", lua_tostring(ml, -1));
        }
        luaL_error(L, "unknown error loading module");
    }

    if (FFlag::LuauCyclicRequireShortCircuit && lua_usesexport(ml, -1) != 0) {
        luarequire_createplaceholder(L);
    }

    auto *owner = static_cast<WingLuauRequire *>(ctx);
    if (owner && owner->m_options.awaitModule &&
        owner->m_options.awaitModule(L, ml)) {
        lua_pop(L, 1);
        return -1;
    }

    const int resumeStatus = lua_resume(ml, L, 0);

    if (resumeStatus == LUA_OK) {
        if (lua_gettop(ml) != 1) {
            luaL_error(L, "module must return a single value");
        }
    } else if (resumeStatus == LUA_YIELD) {
        luaL_error(L, "module can not yield");
    } else if (!lua_isstring(ml, -1)) {
        luaL_error(L, "unknown error while running module");
    } else {
        luaL_error(L, "error while running module: %s", lua_tostring(ml, -1));
    }

    // add ML result to L stack
    lua_xmove(ml, L, 1);

    // remove ML thread from L stack
    lua_remove(L, -2);

    // added one value to L stack: module result
    return 1;
}

void WingLuauRequire::configInit(luarequire_Configuration *config) {
    if (!config) {
        return;
    }

    std::memset(config, 0, sizeof(luarequire_Configuration));
    config->is_require_allowed = &WingLuauRequire::cbIsRequireAllowed;
    config->reset = &WingLuauRequire::cbReset;
    config->jump_to_alias = &WingLuauRequire::cbJumpToAlias;
    config->to_alias_override = &WingLuauRequire::cbToAliasOverride;
    config->to_alias_fallback = &WingLuauRequire::cbToAliasFallback;
    config->to_parent = &WingLuauRequire::cbToParent;
    config->to_child = &WingLuauRequire::cbToChild;
    config->is_module_present = &WingLuauRequire::cbIsModulePresent;
    config->get_chunkname = &WingLuauRequire::cbGetChunkname;
    config->get_loadname = &WingLuauRequire::cbGetLoadname;
    config->get_cache_key = &WingLuauRequire::cbGetCacheKey;
    config->get_config_status = &WingLuauRequire::cbGetConfigStatus;
    config->get_config = &WingLuauRequire::cbGetConfig;
    config->get_luau_config_timeout = &WingLuauRequire::cbGetLuauConfigTimeout;
    config->load = &WingLuauRequire::cbLoad;
}
