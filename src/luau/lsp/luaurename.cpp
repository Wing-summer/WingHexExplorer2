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

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStringConverter>

#include "Luau/AstQuery.h"
#include "Luau/Parser.h"
#include "Luau/StringUtils.h"
#include "Luau/TypeUtils.h"

#include "class/file/fileutilities.h"
#include "luau/runtime/scriptchunk.h"
#include "luau/runtime/scriptfile.h"
#include "luaulanguageserver.h"
#include "typehelpers.h"

namespace {

using RenameError = LuauLanguageServer::RenameError;

enum class SymbolKind { Local, Member, ExportedType };

struct SymbolIdentity {
    SymbolKind kind;
    Luau::ModuleName module;
    Luau::Position declaration;

    bool operator==(const SymbolIdentity &other) const {
        return kind == other.kind && module == other.module &&
               declaration == other.declaration;
    }
};

struct Occurrence {
    QString name;
    Luau::Location location;
    std::vector<SymbolIdentity> symbols;
    const Luau::AstExpr *receiver = nullptr;
    bool quoted = false;
};

struct AstIndex : Luau::AstVisitor {
    const Luau::ModuleName &moduleName;
    const Luau::Module *module;
    const Luau::Frontend *frontend;
    QList<Occurrence> occurrences;
    QList<const Luau::AstExpr *> dynamicReceivers;
    std::unordered_map<const Luau::AstLocal *, Luau::ModuleName> imports;
    std::unordered_map<const Luau::AstLocal *, const Luau::AstExpr *>
        methodReceivers;
    std::unordered_set<const Luau::AstLocal *> reassigned;

    AstIndex(const Luau::ModuleName &moduleName, const Luau::Module *module,
             const Luau::Frontend *frontend)
        : moduleName(moduleName), module(module), frontend(frontend) {}

    void addLocal(const Luau::AstLocal *local, Luau::Location location) {
        occurrences.append(
            {QString::fromUtf8(local->name.value),
             location,
             {{SymbolKind::Local, moduleName, local->location.begin}}});
    }

    virtual bool visit(Luau::AstStatLocal *node) override {
        const auto count = std::min(node->vars.size, node->values.size);
        for (size_t i = 0; i < node->vars.size; ++i) {
            const auto *local = node->vars.data[i];
            addLocal(local, local->location);
            if (frontend && i < count) {
                const auto trace = frontend->requireTrace.find(moduleName);
                if (trace != frontend->requireTrace.end()) {
                    const auto *required =
                        trace->second.exprs.find(node->values.data[i]);
                    if (required) {
                        imports.emplace(local, required->name);
                    }
                }
            }
        }
        return true;
    }

    virtual bool visit(Luau::AstStatLocalFunction *node) override {
        addLocal(node->name, node->name->location);
        return true;
    }

    virtual bool visit(Luau::AstStatFunction *node) override {
        if (const auto *member = node->name->as<Luau::AstExprIndexName>();
            module && member && member->op == ':' && node->func->self) {
            methodReceivers.emplace(node->func->self, member->expr);
        }
        return true;
    }

    void recordAssignment(const Luau::AstExpr *target) {
        if (const auto *local = target->as<Luau::AstExprLocal>()) {
            reassigned.insert(local->local);
        }
    }

    virtual bool visit(Luau::AstStatAssign *node) override {
        for (const auto *target : node->vars) {
            recordAssignment(target);
        }
        return true;
    }

    virtual bool visit(Luau::AstStatCompoundAssign *node) override {
        recordAssignment(node->var);
        return true;
    }

    virtual bool visit(Luau::AstExprFunction *node) override {
        for (const auto *arg : node->args) {
            addLocal(arg, arg->location);
        }
        return true;
    }

    virtual bool visit(Luau::AstStatFor *node) override {
        addLocal(node->var, node->var->location);
        return true;
    }

    virtual bool visit(Luau::AstStatForIn *node) override {
        for (const auto *var : node->vars) {
            addLocal(var, var->location);
        }
        return true;
    }

    virtual bool visit(Luau::AstExprLocal *node) override {
        addLocal(node->local, node->location);
        return true;
    }

    virtual bool visit(Luau::AstType *) override { return true; }

    virtual bool visit(Luau::AstTypePack *) override { return true; }

    virtual bool visit(Luau::AstStatTypeAlias *node) override {
        if (module && node->exported) {
            occurrences.append({QString::fromUtf8(node->name.value),
                                node->nameLocation,
                                {{SymbolKind::ExportedType, moduleName,
                                  node->nameLocation.begin}}});
        }
        return true;
    }

    virtual bool visit(Luau::AstTypeReference *node) override {
        if (node->prefixLocal && node->prefixLocation) {
            addLocal(node->prefixLocal, *node->prefixLocation);
        }
        if (!module) {
            return true;
        }
        const auto name = Luau::Name(node->name.value);
        if (node->prefix) {
            const auto imported = imports.find(node->prefixLocal);
            if (imported != imports.end()) {
                const auto dependency =
                    frontend->moduleResolver.getModule(imported->second);
                if (dependency &&
                    dependency->exportedTypeBindings.count(name)) {
                    const auto scope = dependency->getModuleScope();
                    const auto found = scope->typeAliasNameLocations.find(name);
                    if (found != scope->typeAliasNameLocations.end()) {
                        occurrences.append(
                            {QString::fromUtf8(name),
                             node->nameLocation,
                             {{SymbolKind::ExportedType, imported->second,
                               found->second.begin}}});
                    }
                }
            }
        } else if (module->exportedTypeBindings.count(name)) {
            const auto rootScope = module->getModuleScope();
            auto scope =
                Luau::findScopeAtPosition(*module, node->nameLocation.begin);
            while (scope) {
                if (const auto found = scope->typeAliasNameLocations.find(name);
                    found != scope->typeAliasNameLocations.end()) {
                    if (scope == rootScope) {
                        occurrences.append(
                            {QString::fromUtf8(name),
                             node->nameLocation,
                             {{SymbolKind::ExportedType, moduleName,
                               found->second.begin}}});
                    }
                    break;
                }
                if (scope->privateTypeBindings.count(name) ||
                    scope->exportedTypeBindings.count(name)) {
                    break;
                }
                scope = scope->parent;
            }
        }
        return true;
    }

    std::vector<SymbolIdentity> memberSymbols(const Luau::AstExpr *receiver,
                                              const Luau::Name &name) const {
        std::vector<SymbolIdentity> result;
        if (const auto *local = receiver->as<Luau::AstExprLocal>()) {
            const auto original = methodReceivers.find(local->local);
            if (original != methodReceivers.end()) {
                receiver = original->second;
            }
        }
        const auto *receiverType =
            module ? module->astTypes.find(receiver) : nullptr;
        if (!receiverType) {
            return result;
        }
        for (const auto &[owner, property] :
             LuauLsp::lookupProp(Luau::follow(*receiverType), name)) {
            const auto source = Luau::getDefinitionModuleName(owner);
            if (source && !source->empty() && property.location) {
                const SymbolIdentity identity{SymbolKind::Member, *source,
                                              property.location->begin};
                if (std::find(result.begin(), result.end(), identity) ==
                    result.end()) {
                    result.push_back(identity);
                }
            } else {
                // A possible receiver without a source declaration still makes
                // a union access ambiguous.
                result.push_back({SymbolKind::Member, {}, {0, 0}});
            }
        }
        return result;
    }

    void addMember(const Luau::AstExpr *receiver, const Luau::Name &name,
                   Luau::Location location, bool quoted = false) {
        auto symbols = memberSymbols(receiver, name);
        if (!symbols.empty()) {
            occurrences.append({QString::fromUtf8(name), location,
                                std::move(symbols), receiver, quoted});
        }
    }

    virtual bool visit(Luau::AstExprIndexName *node) override {
        addMember(node->expr, node->index.value, node->indexLocation);
        return true;
    }

    virtual bool visit(Luau::AstExprIndexExpr *node) override {
        if (const auto *literal =
                node->index->as<Luau::AstExprConstantString>()) {
            addMember(node->expr, {literal->value.data, literal->value.size},
                      literal->location, true);
        } else if (module) {
            dynamicReceivers.append(node->expr);
        }
        return true;
    }

    virtual bool visit(Luau::AstExprTable *node) override {
        for (const auto &item : node->items) {
            if (const auto *key =
                    item.key ? item.key->as<Luau::AstExprConstantString>()
                             : nullptr) {
                addMember(node, {key->value.data, key->value.size},
                          key->location,
                          item.kind == Luau::AstExprTable::Item::Kind::General);
            } else if (module &&
                       item.kind == Luau::AstExprTable::Item::Kind::General) {
                dynamicReceivers.append(node);
            }
        }
        return true;
    }
};

bool isRenameIdentifier(const QString &name) {
    // Contextual tokens such as 'const' depend on their grammar position.
    // Parsing an actual local declaration also validates reserved keywords.
    const auto bytes = name.toUtf8();
    if (!Luau::isIdentifier(
            std::string_view(bytes.constData(), bytes.size()))) {
        return false;
    }
    const QByteArray declaration = QByteArray("local ") + bytes + " = nil";
    Luau::Allocator allocator;
    Luau::AstNameTable names(allocator);
    return Luau::Parser::parse(declaration.constData(), declaration.size(),
                               names, allocator)
        .errors.empty();
}

std::optional<QString> readRenameSource(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text) ||
        file.size() > DefaultScriptFileSizeLimit) {
        return std::nullopt;
    }
    QStringDecoder decoder(QStringConverter::Utf8);
    const QString source = decoder(file.read(DefaultScriptFileSizeLimit + 1));
    if (decoder.hasError() || file.error() != QFileDevice::NoError ||
        !file.atEnd()) {
        return std::nullopt;
    }
    return source;
}

bool isProjectSource(const QString &root, const QStringList &resources,
                     const QString &path) {
    if (ScriptFiles::kind(path) != ScriptFiles::Kind::Source) {
        return false;
    }
    if (root.isEmpty()) {
        return true;
    }
    if (!FileUtilities::containsPath(root, path)) {
        return false;
    }
    for (const auto &resource : resources) {
        if (FileUtilities::containsPath(resource, path)) {
            return false;
        }
    }
    for (auto parent = QFileInfo(path).absolutePath(); parent != root;) {
        const QDir directory(parent);
        if (directory.dirName() == QLatin1String(".git") ||
            directory.exists(QStringLiteral(".wingluau-build"))) {
            return false;
        }
        const auto next = FileUtilities::absoluteParentPath(parent);
        if (next == parent) {
            return false;
        }
        parent = next;
    }
    return true;
}

struct RefactorSpan {
    qsizetype start;
    qsizetype end;

    bool operator==(const RefactorSpan &other) const {
        return start == other.start && end == other.end;
    }

    bool operator<(const RefactorSpan &other) const {
        return start < other.start || (start == other.start && end < other.end);
    }
};

std::optional<RefactorSpan> symbolSpan(QStringView text, qsizetype start,
                                       qsizetype end,
                                       const Occurrence &occurrence) {
    if (start < 0 || end <= start || end > text.size()) {
        return std::nullopt;
    }
    const auto token = text.sliced(start, end - start);
    if (!occurrence.quoted) {
        return token == occurrence.name
                   ? std::optional(RefactorSpan{start, end})
                   : std::nullopt;
    }
    const auto quote = token.front();
    if ((quote == QLatin1Char('\'') || quote == QLatin1Char('"')) &&
        token.size() >= 2 && token.back() == quote) {
        return RefactorSpan{start + 1, end - 1};
    }
    if (quote == QLatin1Char('[')) {
        const auto bracket = token.indexOf(QLatin1Char('['), 1);
        if (bracket >= 1 && token.size() >= 2 * (bracket + 1) &&
            token.back() == QLatin1Char(']')) {
            return RefactorSpan{start + bracket + 1, end - bracket - 1};
        }
    }
    return std::nullopt;
}

const Occurrence *occurrenceAt(const AstIndex &index, Luau::Position position) {
    const Occurrence *previous = nullptr;
    for (const auto &occurrence : index.occurrences) {
        if (occurrence.location.contains(position)) {
            return &occurrence;
        }
        if (occurrence.location.end == position) {
            previous = &occurrence;
        }
    }
    return previous;
}

} // namespace

bool LuauLanguageServer::RenameFile::hasSameOccurrences(
    const RenameFile &other) const {
    if (source != other.source || diskDigest != other.diskDigest ||
        edits.size() != other.edits.size()) {
        return false;
    }
    return std::equal(
        edits.cbegin(), edits.cend(), other.edits.cbegin(),
        [](const lsp::TextEdit &left, const lsp::TextEdit &right) {
            return left.range == right.range;
        });
}

LuauLanguageServer::RenameResult
LuauLanguageServer::rename(const RenameParams &params) {
    if (QThread::currentThread() != thread()) {
        return invokeOnServer([&] { return rename(params); });
    }
    const auto failure = [](RenameError error, const QString &file = {}) {
        return RenameResult{error, file, {}, {}, {}};
    };
    const bool preparing = params.newName.isNull();
    if (!preparing && !isRenameIdentifier(params.newName)) {
        return failure(RenameError::InvalidName);
    }

    const auto path = FileUtilities::normalizedPath(params.path);
    const auto root = FileUtilities::normalizedPath(params.projectRoot);
    QStringList resources;
    for (const auto &resource : params.resources) {
        resources.append(
            FileUtilities::normalizedPath(QDir(root).filePath(resource)));
    }
    auto protectedFiles = m_pluginDefinitionFiles;
    for (const auto &[name, definitionPath] : m_definitionsFiles) {
        protectedFiles.append(definitionPath);
    }
    for (const auto &file : std::as_const(m_builtinModuleFiles)) {
        protectedFiles.append(file);
    }
    const auto editable = [&](const QString &file) {
        return isProjectSource(root, resources, file) &&
               !protectedFiles.contains(file) &&
               !FileUtilities::containsPath(m_requireOptions.systemRoot,
                                            file) &&
               !FileUtilities::containsPath(m_requireOptions.userRoot, file);
    };
    if (path.isEmpty() || !editable(path)) {
        return failure(RenameError::OutsideScope, path);
    }

    const auto snapshot = [&](const QString &file) -> std::optional<QString> {
        if (const auto open = params.openSources.constFind(file);
            open != params.openSources.cend()) {
            return open.value();
        }
        return readRenameSource(file);
    };
    auto source = snapshot(path);
    if (!source) {
        return failure(RenameError::SourceChanged, path);
    }
    const auto moduleName = path.toStdString();
    const TextSnapshot origin(*source);
    const auto position = origin.luauPosition(params.position);
    if (!position) {
        return failure(RenameError::Unresolved, path);
    }

    // Resolve lexical bindings without depending on the rest of the project.
    Luau::Allocator allocator;
    Luau::AstNameTable names(allocator);
    const auto utf8 = source->toUtf8();
    const auto parsed =
        Luau::Parser::parse(utf8.constData(), utf8.size(), names, allocator);
    if (!parsed.root || !parsed.errors.empty()) {
        return failure(RenameError::Unresolved, path);
    }
    AstIndex lexical(moduleName, nullptr, nullptr);
    parsed.root->visit(&lexical);
    const auto *local = occurrenceAt(lexical, *position);
    const bool localRename = local != nullptr;
    if (!localRename && root.isEmpty()) {
        return failure(RenameError::Unresolved, path);
    }

    QMap<QString, QString> sources{{path, *source}};
    if (!localRename) {
        QStringList pending{root};
        while (!pending.isEmpty()) {
            const QDir directory(pending.takeLast());
            const auto entries = directory.entryInfoList(
                QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden);
            for (const auto &entry : entries) {
                if (entry.isSymLink()) {
                    continue;
                }
                const auto file =
                    FileUtilities::normalizedPath(entry.absoluteFilePath());
                if (entry.isDir()) {
                    if (isProjectSource(root, resources,
                                        QDir(file).filePath(
                                            QStringLiteral("probe.luau")))) {
                        pending.append(file);
                    }
                } else if (entry.isFile() && file != path && editable(file)) {
                    const auto text = snapshot(file);
                    if (!text) {
                        return failure(RenameError::SourceChanged, file);
                    }
                    sources.insert(file, *text);
                }
            }
        }
    }

    // A request owns its frontend, configuration and editor text. It cannot
    // replace a type graph used by completion or another open document.
    RenameReadView dependencies{params.openSources, {}};
    LuauLanguageServer analysis;
    if (!localRename) {
        analysis.m_renameReadView = &dependencies;
        analysis.m_defaultConfig = m_defaultConfig;
        analysis.m_projectRoot = root;
        analysis.m_requireOptions = m_requireOptions;
        analysis.m_definitionsFiles = m_definitionsFiles;
        analysis.m_pluginDefinitionFiles = m_pluginDefinitionFiles;
        analysis.m_builtinModuleFiles = m_builtinModuleFiles;
        QSet<QString> builtinNames;
        for (auto it = m_builtinModuleFiles.cbegin();
             it != m_builtinModuleFiles.cend(); ++it) {
            builtinNames.insert(it.key());
        }
        analysis.m_requireResolver = std::make_unique<LuauModuleResolver>(
            analysis.m_requireOptions, builtinNames, m_readAllowedCfgRoots);
        analysis.m_requireResolver->setConfigurationRoot(root);
        analysis.registerTypes();
        for (auto it = sources.cbegin(); it != sources.cend(); ++it) {
            analysis.updateDocument(QUrl::fromLocalFile(it.key()), it.value());
        }
    }

    RenameResult result{RenameError::None, {}, {}, {}, {}};
    QMap<QString, QList<RefactorSpan>> expected;
    const auto indexModule =
        [&](const QString &file,
            const QString &text) -> std::optional<AstIndex> {
        const auto name = file.toStdString();
        if (!localRename) {
            analysis.checkStrict(name, {});
            const auto *parsedModule =
                analysis.m_frontend.getSourceModule(name);
            const auto typedModule = analysis.getModule(name);
            if (!parsedModule || !parsedModule->parseErrors.empty() ||
                !typedModule || typedModule->cancelled) {
                return std::nullopt;
            }
            // ModuleName references in the index must outlive the visitor.
            AstIndex index(parsedModule->name, typedModule.get(),
                           &analysis.m_frontend);
            parsedModule->root->visit(&index);
            return index;
        }
        Luau::Allocator arena;
        Luau::AstNameTable table(arena);
        const auto bytes = text.toUtf8();
        const auto syntax =
            Luau::Parser::parse(bytes.constData(), bytes.size(), table, arena);
        if (!syntax.root || !syntax.errors.empty()) {
            return std::nullopt;
        }
        AstIndex index(moduleName, nullptr, nullptr);
        syntax.root->visit(&index);
        return index;
    };

    const auto originalIndex = indexModule(path, *source);
    const auto *selected =
        originalIndex ? occurrenceAt(*originalIndex, *position) : nullptr;
    if (!selected || selected->symbols.size() != 1) {
        return failure(
            selected ? RenameError::Conflict : RenameError::Unresolved, path);
    }
    const auto identity = selected->symbols.front();
    const auto selectedSpan =
        symbolSpan(origin.text, origin.offset(selected->location.begin),
                   origin.offset(selected->location.end), *selected);
    if (!selectedSpan) {
        return failure(RenameError::Unresolved, path);
    }
    const auto declarationPath =
        FileUtilities::normalizedPath(QString::fromStdString(identity.module));
    if (!sources.contains(declarationPath)) {
        return failure(RenameError::OutsideScope, declarationPath);
    }
    result.symbolName = selected->name;
    if (selected->name == params.newName) {
        return result;
    }
    const auto name = selected->name.toStdString();
    const auto newName = params.newName.toStdString();
    if (!preparing && identity.kind == SymbolKind::ExportedType) {
        const auto owner = analysis.getModule(identity.module);
        if (owner &&
            owner->getModuleScope()->typeAliasNameLocations.count(newName)) {
            return failure(RenameError::Conflict, declarationPath);
        }
    }

    qsizetype newAnchor = -1;
    bool seenDeclaration = false;
    for (auto it = sources.cbegin(); it != sources.cend(); ++it) {
        const auto &file = it.key();
        const TextSnapshot text(it.value());
        const auto index = indexModule(file, text.text);
        if (!index) {
            return failure(RenameError::Unresolved, file);
        }
        for (const auto *receiver : index->dynamicReceivers) {
            const auto candidates = index->memberSymbols(receiver, name);
            if (std::find(candidates.begin(), candidates.end(), identity) !=
                candidates.end()) {
                return failure(RenameError::DynamicReference, file);
            }
        }
        QList<RefactorSpan> spans;
        for (const auto &occurrence : index->occurrences) {
            if (occurrence.name != selected->name ||
                std::find(occurrence.symbols.begin(), occurrence.symbols.end(),
                          identity) == occurrence.symbols.end()) {
                continue;
            }
            if (occurrence.receiver) {
                const auto *local =
                    occurrence.receiver->as<Luau::AstExprLocal>();
                if (local && index->methodReceivers.count(local->local) &&
                    index->reassigned.count(local->local)) {
                    return failure(RenameError::DynamicReference, file);
                }
            }
            if (occurrence.symbols.size() != 1 ||
                (!preparing && occurrence.receiver &&
                 !index->memberSymbols(occurrence.receiver, newName).empty())) {
                return failure(RenameError::Conflict, file);
            }
            const auto span =
                symbolSpan(text.text, text.offset(occurrence.location.begin),
                           text.offset(occurrence.location.end), occurrence);
            if (!span) {
                return failure(RenameError::Unresolved, file);
            }
            spans.append(*span);
            if (file == declarationPath &&
                occurrence.location.begin == identity.declaration) {
                seenDeclaration = true;
            }
        }

        const auto hash = QCryptographicHash::hash(text.text.toUtf8(),
                                                   QCryptographicHash::Sha256);
        result.inputs.insert(file, hash);
        if (spans.isEmpty()) {
            continue;
        }
        std::sort(spans.begin(), spans.end());
        spans.erase(std::unique(spans.begin(), spans.end()), spans.end());
        const auto makePosition = [&text](qsizetype offset) {
            const auto line = std::upper_bound(text.lineStarts.cbegin(),
                                               text.lineStarts.cend(), offset) -
                              text.lineStarts.cbegin() - 1;
            return lsp::Position{uint(line),
                                 uint(offset - text.lineStarts.at(line))};
        };
        auto &edits = result.files[file];
        edits.source = text.text;
        if (const auto disk =
                FileUtilities::readData(file, DefaultScriptFileSizeLimit)) {
            edits.diskDigest = QCryptographicHash::hash(
                disk.bytes, QCryptographicHash::Sha256);
        }
        qsizetype shift = 0;
        for (const auto &span : std::as_const(spans)) {
            if (file == path && span == *selectedSpan) {
                newAnchor = span.start + shift;
            }
            edits.edits.append(
                {{makePosition(span.start), makePosition(span.end)},
                 params.newName});
            expected[file].append({span.start + shift,
                                   span.start + shift + params.newName.size()});
            shift += params.newName.size() - (span.end - span.start);
        }
    }
    if (!seenDeclaration || newAnchor < 0) {
        return failure(RenameError::Unresolved, declarationPath);
    }
    const auto includeDependencies = [&] {
        for (auto it = dependencies.dependencies.cbegin();
             it != dependencies.dependencies.cend(); ++it) {
            if (!result.inputs.contains(it.key())) {
                result.inputs.insert(
                    it.key(), it.value() ? QCryptographicHash::hash(
                                               it.value()->toUtf8(),
                                               QCryptographicHash::Sha256)
                                         : QByteArray{});
            }
        }
    };
    if (preparing) {
        includeDependencies();
        return result;
    }

    // Re-resolve the edited snapshots and compare the exact binding's uses.
    // A captured reference adds an unexpected use or removes an expected one.
    auto updated = sources;
    for (auto it = result.files.cbegin(); it != result.files.cend(); ++it) {
        auto &text = updated[it.key()];
        const TextSnapshot before(text);
        for (auto edit = it->edits.crbegin(); edit != it->edits.crend();
             ++edit) {
            const auto start = before.lineStarts.at(edit->range.start.line) +
                               edit->range.start.character;
            const auto end = before.lineStarts.at(edit->range.end.line) +
                             edit->range.end.character;
            text.replace(start, end - start, edit->newText);
        }
        if (!localRename) {
            analysis.updateDocument(QUrl::fromLocalFile(it.key()), text);
        }
    }
    const TextSnapshot updatedOrigin(updated.value(path));
    const auto anchorLine =
        std::upper_bound(updatedOrigin.lineStarts.cbegin(),
                         updatedOrigin.lineStarts.cend(), newAnchor) -
        updatedOrigin.lineStarts.cbegin() - 1;
    const auto anchorPosition = updatedOrigin.luauPosition(
        {uint(anchorLine),
         uint(newAnchor - updatedOrigin.lineStarts.at(anchorLine))});
    const auto renamedIndex = indexModule(path, updatedOrigin.text);
    const auto *renamed = renamedIndex && anchorPosition
                              ? occurrenceAt(*renamedIndex, *anchorPosition)
                              : nullptr;
    if (!renamed || renamed->name != params.newName ||
        renamed->symbols.size() != 1) {
        return failure(RenameError::Conflict, path);
    }
    const auto &renamedIdentity = renamed->symbols.front();
    for (auto it = updated.cbegin(); it != updated.cend(); ++it) {
        const TextSnapshot text(it.value());
        const auto index = indexModule(it.key(), text.text);
        if (!index) {
            return failure(RenameError::Conflict, it.key());
        }
        QList<RefactorSpan> actual;
        for (const auto &occurrence : index->occurrences) {
            if (occurrence.name == params.newName &&
                occurrence.symbols.size() == 1 &&
                occurrence.symbols.front() == renamedIdentity) {
                const auto span = symbolSpan(
                    text.text, text.offset(occurrence.location.begin),
                    text.offset(occurrence.location.end), occurrence);
                if (!span) {
                    return failure(RenameError::Conflict, it.key());
                }
                actual.append(*span);
            }
        }
        std::sort(actual.begin(), actual.end());
        actual.erase(std::unique(actual.begin(), actual.end()), actual.end());
        if (actual != expected.value(it.key())) {
            return failure(RenameError::Conflict, it.key());
        }
    }
    includeDependencies();
    return result;
}
