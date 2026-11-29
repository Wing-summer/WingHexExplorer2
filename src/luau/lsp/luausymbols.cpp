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

#include <algorithm>
#include <utility>

#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include "Luau/ToString.h"
#include "Luau/TypePack.h"
#include "Luau/TypeUtils.h"

#include "qtluau/module_catalog.hpp"

#include "luaulanguageserver.h"
#include "typehelpers.h"

static void collectSymbolProperties(Luau::TypeId type,
                                    Luau::TableType::Props &properties,
                                    QSet<Luau::TypeId> &visited) {
    type = Luau::follow(type);
    if (visited.contains(type)) {
        return;
    }
    visited.insert(type);
    if (auto table = Luau::get<Luau::TableType>(type)) {
        properties.insert(table->props.begin(), table->props.end());
    } else if (auto external = Luau::get<Luau::ExternType>(type)) {
        properties.insert(external->props.begin(), external->props.end());
        if (external->parent) {
            collectSymbolProperties(*external->parent, properties, visited);
        }
    } else if (auto meta = Luau::get<Luau::MetatableType>(type)) {
        collectSymbolProperties(meta->table, properties, visited);
        auto index =
            LuauLsp::lookupProp(Luau::follow(meta->metatable), "__index");
        if (!index.empty() && index.front().property.readTy) {
            collectSymbolProperties(*index.front().property.readTy, properties,
                                    visited);
        }
    }
}

static Luau::TypeId symbolInstanceType(Luau::TypeId type) {
    type = Luau::follow(type);
    auto instance = [](Luau::TypeId candidate) -> std::optional<Luau::TypeId> {
        if (auto function =
                Luau::get<Luau::FunctionType>(Luau::follow(candidate))) {
            if (auto result = Luau::first(function->retTypes)) {
                if (Luau::get<Luau::ExternType>(Luau::follow(*result))) {
                    return Luau::follow(*result);
                }
            }
        }
        return std::nullopt;
    };
    if (auto result = instance(type)) {
        return *result;
    }
    if (auto overloads = Luau::get<Luau::IntersectionType>(type)) {
        for (auto part : overloads->parts) {
            if (auto result = instance(part)) {
                return *result;
            }
        }
    }
    return type;
}

static Luau::TypeId symbolClassInstanceType(Luau::TypeId type) {
    type = Luau::follow(type);
    if (Luau::get<Luau::TableType>(type) ||
        Luau::get<Luau::MetatableType>(type)) {
        const auto properties = LuauLsp::lookupProp(type, "new");
        if (!properties.empty() && properties.front().property.readTy) {
            const auto constructor = *properties.front().property.readTy;
            const auto instance = symbolInstanceType(constructor);
            if (instance != Luau::follow(constructor)) {
                return instance;
            }
        }
    }
    return symbolInstanceType(type);
}

QString
LuauLanguageServer::symbolTypeAnnotation(Luau::TypeId type,
                                         LuauLsp::TypeDisplayOptions &options) {
    type = Luau::follow(type);
    if (options.typeNameOverride) {
        if (auto name = options.typeNameOverride(type)) {
            return QString::fromStdString(*name);
        }
    }
    if (auto table = Luau::get<Luau::TableType>(type)) {
        if (table->name) {
            return QString::fromStdString(*table->name);
        }
        return table->props.empty() && !table->indexer
                   ? QStringLiteral("{}")
                   : QStringLiteral("{ ... }");
    }
    if (Luau::get<Luau::MetatableType>(type)) {
        return QStringLiteral("{ ... }");
    }
    return QString::fromStdString(LuauLsp::displayType(type, options));
}

static QString symbolFunctionSignature(const QString &name,
                                       const Luau::FunctionType &function,
                                       LuauLsp::TypeDisplayOptions &options) {
    auto signature = QString::fromStdString(
        LuauLsp::displayNamedFunction(name.toStdString(), function, options));
    signature.replace(QLatin1String("_: "), QLatin1String());
    return signature;
}

void LuauLanguageServer::formatSymbolDeclaration(
    LuauLanguageServer::Symbol &symbol, Luau::TypeId type,
    LuauLsp::TypeDisplayOptions options) {
    configureTypeDisplay(options);
    const auto &name = symbol.item.label;
    options.hideFunctionSelfArgument =
        symbol.item.kind == lsp::CompletionItemKind::Method;
    if (symbol.item.kind == lsp::CompletionItemKind::Function ||
        symbol.item.kind == lsp::CompletionItemKind::Method) {
        QStringList signatures;
        if (auto function = Luau::get<Luau::FunctionType>(type)) {
            signatures.append(
                symbolFunctionSignature(name, *function, options));
        } else if (auto intersection =
                       Luau::get<Luau::IntersectionType>(type)) {
            for (auto part : intersection->parts) {
                if (auto function =
                        Luau::get<Luau::FunctionType>(Luau::follow(part))) {
                    signatures.append(
                        symbolFunctionSignature(name, *function, options));
                }
            }
        }
        if (!signatures.isEmpty()) {
            symbol.overloads = signatures;
            symbol.item.detail = signatures.first();
            if (signatures.size() > 1) {
                *symbol.item.detail += LuauLanguageServer::tr(
                    " (+%n overload(s))", nullptr, signatures.size() - 1);
            }
            symbol.fullDeclaration = signatures.join('\n');
            return;
        }
    }

    symbol.item.detail = name + ": " + symbolTypeAnnotation(type, options);
    options.maxTableLength = 1000;
    options.maxTypeLength = 2000;
    symbol.fullDeclaration =
        name + ": " +
        QString::fromStdString(LuauLsp::displayType(type, options));
}

LuauLanguageServer::Symbol LuauLanguageServer::createGlobalSymbol(
    const QString &name, Luau::TypeId type, lsp::CompletionItemKind kind,
    LuauLsp::TypeDisplayOptions &options, QSet<Luau::TypeId> &ancestors,
    int depth) {
    type = Luau::follow(type);
    Symbol symbol;
    symbol.item.label = name;
    if (kind != lsp::CompletionItemKind::Interface &&
        (Luau::get<Luau::FunctionType>(type) ||
         Luau::isOverloadedFunction(type))) {
        kind = kind == lsp::CompletionItemKind::Property
                   ? lsp::CompletionItemKind::Method
                   : lsp::CompletionItemKind::Function;
    } else if (Luau::get<Luau::ExternType>(type)) {
        kind = lsp::CompletionItemKind::Class;
    } else if ((Luau::get<Luau::TableType>(type) ||
                Luau::get<Luau::MetatableType>(type)) &&
               kind == lsp::CompletionItemKind::Variable) {
        kind = lsp::CompletionItemKind::Module;
    }
    symbol.item.kind = kind;
    formatSymbolDeclaration(symbol, type, options);
    if (auto docs = getDocumentationForType(type)) {
        symbol.item.documentation = {lsp::MarkupKind::Markdown, *docs};
    }

    // Keep recursive references visible, but do not expand them again.
    if (ancestors.contains(type) || ancestors.size() >= 32) {
        return symbol;
    }
    ancestors.insert(type);
    Luau::TableType::Props properties;
    QSet<Luau::TypeId> visited;
    collectSymbolProperties(type, properties, visited);
    symbol.hasChildren = !properties.empty();
    if (depth == 0) {
        ancestors.remove(type);
        return symbol;
    }
    symbol.children.reserve(properties.size());
    for (const auto &[propertyName, property] : properties) {
        const auto propertyType =
            property.readTy ? property.readTy : property.writeTy;
        if (propertyType) {
            symbol.children.append(createGlobalSymbol(
                QString::fromStdString(propertyName), *propertyType,
                lsp::CompletionItemKind::Property, options, ancestors,
                depth - 1));
        }
    }
    ancestors.remove(type);
    return symbol;
}

namespace {
LuauLanguageServer::Symbol catalogSymbol(const QJsonObject &object) {
    LuauLanguageServer::Symbol symbol;
    symbol.id = object.value(QStringLiteral("id")).toString();
    using Category = LuauLanguageServer::SymbolCategory;
    static const QHash<QString, Category> categories = {
        {QStringLiteral("standard"), Category::Standard},
        {QStringLiteral("document"), Category::Document},
        {QStringLiteral("logging"), Category::Logging},
        {QStringLiteral("values"), Category::Values},
        {QStringLiteral("data"), Category::Data},
        {QStringLiteral("services"), Category::Services},
        {QStringLiteral("network"), Category::Network},
        {QStringLiteral("qt"), Category::Qt},
        {QStringLiteral("ffi"), Category::Ffi},
        {QStringLiteral("plugins"), Category::Plugins},
    };
    symbol.category = categories.value(
        object.value(QStringLiteral("category")).toString(), Category::Data);
    symbol.moduleRoot = object.value(QStringLiteral("module_root")).toBool();
    symbol.membersFile = object.value(QStringLiteral("members")).toString();
    symbol.requiresImport = object.value(QStringLiteral("require")).toBool();
    symbol.importPath = object.value(QStringLiteral("import_path")).toString();
    if (symbol.requiresImport && symbol.importPath.isEmpty()) {
        symbol.importPath =
            QLatin1Char('@') + object.value(QStringLiteral("label")).toString();
    }
    symbol.hasChildren = !symbol.membersFile.isEmpty();
    symbol.item.label = object.value(QStringLiteral("label")).toString();
    symbol.item.detail = object.value(QStringLiteral("detail")).toString();
    symbol.fullDeclaration =
        object.value(QStringLiteral("declaration")).toString();
    const auto overloads = object.value(QStringLiteral("overloads")).toArray();
    for (const auto &signature : overloads) {
        symbol.overloads.append(signature.toString());
    }
    const auto kind = object.value(QStringLiteral("kind")).toString();
    static const QHash<QString, lsp::CompletionItemKind> kindMap = {
        {QStringLiteral("interface"), lsp::CompletionItemKind::Interface},
        {QStringLiteral("constant"), lsp::CompletionItemKind::Constant},
        {QStringLiteral("property"), lsp::CompletionItemKind::Property},
        {QStringLiteral("class"), lsp::CompletionItemKind::Class},
        {QStringLiteral("module"), lsp::CompletionItemKind::Module},
    };
    symbol.item.kind = kindMap.value(kind, lsp::CompletionItemKind::Function);
    return symbol;
}

QJsonObject readSymbolPage(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        qWarning("Cannot read symbol catalog: %s", qPrintable(path));
        return {};
    }
    return QJsonDocument::fromJson(file.readAll()).object();
}
} // namespace

void LuauLanguageServer::configureTypeDisplay(
    LuauLsp::TypeDisplayOptions &options) const {
    options.typeNameOverride =
        [this](Luau::TypeId type) -> std::optional<std::string> {
        type = Luau::follow(type);
        const Luau::Name *name = nullptr;
        const Luau::ModuleName *module = nullptr;
        if (auto external = Luau::get<Luau::ExternType>(type)) {
            name = &external->name;
            module = &external->definitionModuleName;
        } else if (auto table = Luau::get<Luau::TableType>(type);
                   table && table->name) {
            name = &*table->name;
            module = &table->definitionModuleName;
        }
        if (name && module) {
            const auto found =
                m_typeDisplayNames.constFind(QString::fromStdString(*name));
            if (found != m_typeDisplayNames.cend() &&
                QFileInfo(QString::fromStdString(*module)).absolutePath() ==
                    QFileInfo(m_symbolCatalogFile).absolutePath()) {
                return found->toStdString();
            }
        }
        return std::nullopt;
    };
}

void LuauLanguageServer::initializeSymbolCatalog() {
    m_catalogRoots.clear();
    m_typeDisplayNames.clear();
    if (!m_symbolCatalogFile.isEmpty()) {
        const auto catalog = readSymbolPage(m_symbolCatalogFile);
        const auto displayNames =
            catalog.value(QStringLiteral("type_display_names")).toObject();
        for (auto it = displayNames.begin(); it != displayNames.end(); ++it) {
            m_typeDisplayNames.insert(it.key(), it.value().toString());
        }
        const auto roots = catalog.value(QStringLiteral("roots")).toArray();
        for (const auto &entry : roots) {
            auto symbol = catalogSymbol(entry.toObject());
            if (symbol.item.label.startsWith(QLatin1Char('_'))) {
                continue;
            }
            if (symbol.requiresImport &&
                m_builtinModuleFiles.contains(symbol.item.label)) {
                symbol.importPath = QStringLiteral("@b/") + symbol.item.label;
            }
            m_catalogRoots.append(std::move(symbol));
        }
    }
}

void LuauLanguageServer::updatePluginSymbols(
    const WingScriptBind::ScriptSymbolCatalog &plugins) {
    m_builtinRoots.reset();
    m_pluginRoots.clear();
    m_pluginPages.clear();
    QSet<QString> parents;
    for (const auto &entry : plugins) {
        parents.insert(entry.parent);
    }
    for (const auto &entry : plugins) {
        Symbol symbol;
        symbol.id = entry.id;
        symbol.source = SymbolSource::Plugin;
        symbol.category = SymbolCategory::Plugins;
        symbol.moduleRoot = entry.parent.isEmpty();
        symbol.item.label = entry.label;
        symbol.item.detail = entry.detail;
        using Kind = WingScriptBind::ScriptSymbol::Kind;
        switch (entry.kind) {
        case Kind::Module:
            symbol.item.kind = lsp::CompletionItemKind::Module;
            break;
        case Kind::Class:
            symbol.item.kind = lsp::CompletionItemKind::Class;
            break;
        case Kind::Function:
            symbol.item.kind = lsp::CompletionItemKind::Function;
            break;
        case Kind::Property:
            symbol.item.kind = lsp::CompletionItemKind::Property;
            break;
        case Kind::Constant:
            symbol.item.kind = lsp::CompletionItemKind::Constant;
            break;
        }
        symbol.hasChildren = parents.contains(entry.id);
        if (symbol.moduleRoot) {
            m_pluginRoots.append(std::move(symbol));
        } else {
            m_pluginPages[entry.parent].append(std::move(symbol));
        }
    }
}

void LuauLanguageServer::initializeSystemSymbols(const QString &root) {
    const auto names = qtluau::publicModuleNames(root);
    QSet<QString> catalogImports;
    for (const auto &symbol : std::as_const(m_catalogRoots)) {
        if (!symbol.importPath.isEmpty()) {
            catalogImports.insert(symbol.importPath);
        }
    }
    const Luau::ModuleInfo context{};
    for (const auto &name : names) {
        const QString import = QStringLiteral("@s/") + name;
        if (catalogImports.contains(import)) {
            continue;
        }
        const auto module =
            resolveStringRequire(&context, import.toStdString(), {});
        if (!module) {
            continue;
        }
        Symbol symbol;
        symbol.id = QStringLiteral("system:") + name;
        symbol.item.label = name;
        symbol.item.kind = lsp::CompletionItemKind::Module;
        symbol.source = SymbolSource::System;
        symbol.category = SymbolCategory::Standard;
        symbol.path = {QString::fromStdString(module->name)};
        symbol.importPath = import;
        symbol.requiresImport = true;
        symbol.moduleRoot = true;
        symbol.hasChildren = true;
        m_systemRoots.append(std::move(symbol));
    }
}

QList<LuauLanguageServer::Symbol> LuauLanguageServer::builtinSymbols() {
    if (QThread::currentThread() != thread()) {
        return invokeOnServer([&] { return builtinSymbols(); });
    }
    if (!m_isReady) {
        return {};
    }
    if (m_builtinRoots) {
        return *m_builtinRoots;
    }
    QList<Symbol> result;
    QSet<QString> names;
    for (const auto &symbol : std::as_const(m_catalogRoots)) {
        names.insert(symbol.item.label);
        result.append(symbol);
    }
    result.append(m_systemRoots);
    for (const auto &root : std::as_const(m_pluginRoots)) {
        auto symbol = root;
        names.insert(symbol.item.label);
        symbol.path = {symbol.item.label};
        result.append(symbol);
    }
    const auto scope = m_frontend.globals.globalScope;
    LuauLsp::TypeDisplayOptions options;
    options.scope = scope;
    options.hideTableAliasExpansions = true;
    options.maxTableLength = 48;
    options.maxTypeLength = 200;
    QSet<Luau::TypeId> ancestors;
    for (const auto &[name, binding] : scope->bindings) {
        const auto label = QString::fromUtf8(name.c_str());
        if (names.contains(label) || label.startsWith('_')) {
            continue;
        }
        auto symbol = createGlobalSymbol(label, binding.typeId,
                                         lsp::CompletionItemKind::Variable,
                                         options, ancestors, 0);
        symbol.id = QStringLiteral("global:") + label;
        symbol.source = SymbolSource::Global;
        symbol.category = SymbolCategory::Standard;
        symbol.path = {label};
        symbol.moduleRoot = symbol.item.kind == lsp::CompletionItemKind::Module;
        result.append(std::move(symbol));
    }
    m_builtinRoots = result;
    return result;
}

QList<LuauLanguageServer::Symbol>
LuauLanguageServer::symbolChildren(const Symbol &symbol) {
    if (QThread::currentThread() != thread()) {
        return invokeOnServer([&] { return symbolChildren(symbol); });
    }
    QList<Symbol> result;
    if (!symbol.membersFile.isEmpty()) {
        if (QFileInfo(symbol.membersFile).fileName() != symbol.membersFile) {
            return {};
        }
        const auto page = readSymbolPage(
            QFileInfo(m_symbolCatalogFile).dir().filePath(symbol.membersFile));
        const auto children = page.value(QStringLiteral("children")).toArray();
        for (const auto &entry : children) {
            result.append(catalogSymbol(entry.toObject()));
        }
    } else if (symbol.source == SymbolSource::Plugin) {
        result = m_pluginPages.value(symbol.id);
        if (!symbol.path.isEmpty()) {
            Symbol declaration = symbol;
            declaration.id = symbol.id + QStringLiteral("/definitions");
            declaration.source = SymbolSource::Global;
            for (auto &&child : symbolChildren(declaration)) {
                const auto existing = std::find_if(
                    result.begin(), result.end(), [&child](const Symbol &item) {
                        return item.item.label == child.item.label;
                    });
                child.source = SymbolSource::Plugin;
                if (existing != result.end()) {
                    child.id = existing->id;
                    child.hasChildren |= existing->hasChildren;
                    if (existing->item.kind == lsp::CompletionItemKind::Class) {
                        child.item.kind = existing->item.kind;
                    }
                    *existing = std::move(child);
                } else {
                    child.id = symbol.id + '/' + child.item.label;
                    result.append(std::move(child));
                }
            }
        }
        for (auto &child : result) {
            child.path = symbol.path;
            child.path.append(child.item.label);
        }
    } else if (symbol.source == SymbolSource::Global ||
               symbol.source == SymbolSource::System) {
        const auto &path = symbol.path;
        if (path.isEmpty()) {
            return {};
        }
        const auto scope = m_frontend.globals.globalScope;
        Luau::ModulePtr module;
        std::optional<Luau::TypeId> binding;
        if (symbol.source == SymbolSource::System) {
            const auto moduleName = path.front().toStdString();
            checkSimple(moduleName, nullptr);
            module = getModule(moduleName);
            if (module && module->returnType) {
                binding = Luau::first(module->returnType);
            }
        } else {
            binding =
                scope->lookup(Luau::AstName(path.front().toUtf8().constData()));
        }
        if (binding) {
            auto type = *binding;
            for (qsizetype i = 1; i < path.size(); ++i) {
                const auto name = path[i].toStdString();
                auto properties = LuauLsp::lookupProp(type, name);
                if (properties.empty()) {
                    properties = LuauLsp::lookupProp(
                        symbolClassInstanceType(type), name);
                }
                if (properties.empty() || !properties.front().property.readTy) {
                    return {};
                }
                type = *properties.front().property.readTy;
            }
            LuauLsp::TypeDisplayOptions options;
            options.scope = scope;
            options.maxTableLength = 48;
            options.maxTypeLength = 200;
            Luau::TableType::Props properties;
            QSet<Luau::TypeId> visited;
            collectSymbolProperties(type, properties, visited);
            if (symbol.item.kind == lsp::CompletionItemKind::Class) {
                collectSymbolProperties(symbolClassInstanceType(type),
                                        properties, visited);
            }
            QSet<Luau::TypeId> ancestors;
            const auto kind =
                module && symbol.item.kind != lsp::CompletionItemKind::Class
                    ? lsp::CompletionItemKind::Variable
                    : lsp::CompletionItemKind::Property;
            for (const auto &[name, property] : properties) {
                const auto propertyType =
                    property.readTy ? property.readTy : property.writeTy;
                if (!propertyType) {
                    continue;
                }
                auto child = createGlobalSymbol(QString::fromStdString(name),
                                                *propertyType, kind, options,
                                                ancestors, 0);
                child.id = symbol.id + '/' + child.item.label;
                child.source = symbol.source;
                child.category = symbol.category;
                child.path = path;
                child.path.append(child.item.label);
                result.append(std::move(child));
            }
            if (module && symbol.moduleRoot) {
                for (const auto &[name, type] : module->exportedTypeBindings) {
                    Symbol alias;
                    alias.item.label = QString::fromStdString(name);
                    alias.id =
                        symbol.id + QStringLiteral("/type:") + alias.item.label;
                    alias.item.kind = lsp::CompletionItemKind::Interface;
                    alias.item.detail =
                        QStringLiteral("type ") + alias.item.label;
                    alias.fullDeclaration =
                        *alias.item.detail + QStringLiteral(" = ") +
                        QString::fromStdString(
                            LuauLsp::displayType(type.type, options));
                    result.append(std::move(alias));
                }
            }
        }
    }
    if (symbol.category == SymbolCategory::Standard &&
        symbol.source == SymbolSource::Catalog && symbol.moduleRoot) {
        Symbol standard = symbol;
        standard.id = QStringLiteral("global:") + symbol.item.label;
        standard.membersFile.clear();
        standard.source = SymbolSource::Global;
        standard.path = {symbol.item.label};
        standard.moduleRoot = false;
        for (auto &child : symbolChildren(standard)) {
            const auto found = std::find_if(
                result.cbegin(), result.cend(), [&child](const Symbol &item) {
                    return item.item.label == child.item.label;
                });
            if (found == result.cend()) {
                result.append(child);
            }
        }
    }
    return result;
}
