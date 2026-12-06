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

#ifndef LUAULANGUAGESERVER_H
#define LUAULANGUAGESERVER_H

#include <functional>
#include <memory>
#include <optional>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>

#include <QByteArray>
#include <QFuture>
#include <QHash>
#include <QMap>
#include <QMutex>
#include <QSet>
#include <QStringList>
#include <QStringView>
#include <QTextDocument>
#include <QThread>

#include "Luau/Autocomplete.h"
#include "Luau/Documentation.h"
#include "Luau/Frontend.h"
#include "Luau/ToString.h"
#include "Luau/TypeCheckLimits.h"

#include "class/util/requestgeneration.h"
#include "lsp.h"
#include "luau/luaumoduleresolver.h"
#include "luau/scriptsymbol.h"
#include "semantictokensvisitor.h"
#include "typedisplay.h"

class LuauLanguageServer : public QObject,
                           Luau::FileResolver,
                           Luau::ConfigResolver {
    Q_OBJECT

    using LSPCancellationToken =
        std::shared_ptr<Luau::FrontendCancellationToken>;

public:
    struct InitializationOptions {
        Luau::Mode defaultMode = Luau::Mode::Nonstrict;
        QStringList readCfgRoots;
        QStringList scriptStoreRoots;
        QHash<QString, QString> definitionsFiles;
        QHash<QString, QString> builtinModuleFiles;
        QString symbolCatalogFile;
        QString symbolDefinitionDirectory;
        QStringList pluginDefinitionFiles;
        QString userModuleRoot;
        QString systemModuleRoot;
        QStringList systemModuleNames;
        WingScriptBind::ScriptSymbolCatalog pluginSymbols;
    };

    explicit LuauLanguageServer();
    virtual ~LuauLanguageServer() override;
    static LuauLanguageServer &instance();

public:
    void onOpenDocument(const lsp::DocumentUri &uri, QTextDocument *document);
    void onCloseDocument(const lsp::DocumentUri &uri);
    void onUpdateDocument(const lsp::DocumentUri &uri, QTextDocument *document);
    void postDocumentAnalysis(const lsp::DocumentUri &uri, QString source,
                              std::optional<quint64> revision = std::nullopt);
    void postCloseDocument(const lsp::DocumentUri &uri);
    void postProjectRoot(const QString &root);

signals:
    void sigOnInitialized();
    void sigOnSymbolCatalogChanged();
    void sigOnPluginDefinitionLoadFailed();
    void sigOnPublishDiagnostic(const lsp::DocumentUri &uri,
                                const QVector<lsp::Diagnostic> &diagnostics,
                                quint64 revision);
    void sigOnDocumentAnalyzed(const lsp::DocumentUri &uri, quint64 revision,
                               const QVector<SemanticToken> &tokens);

public:
    QVector<lsp::CompletionItem>
    completion(const lsp::CompletionParams &params,
               const LSPCancellationToken &cancellationToken);

    QFuture<QVector<lsp::CompletionItem>>
    requestCompletion(lsp::CompletionParams params,
                      LSPCancellationToken cancellationToken);

    std::optional<lsp::SignatureHelp>
    signatureHelp(const lsp::SignatureHelpParams &params,
                  const LSPCancellationToken &cancellationToken);

    QFuture<std::optional<lsp::SignatureHelp>>
    requestSignatureHelp(lsp::SignatureHelpParams params);

    std::optional<lsp::Hover>
    hover(const lsp::HoverParams &params,
          const LSPCancellationToken &cancellationToken);
    QFuture<std::optional<lsp::Hover>> requestHover(lsp::HoverParams params);

    QVector<SemanticToken>
    semanticTokens(const lsp::SemanticTokensParams &params,
                   const LSPCancellationToken &cancellationToken);

    lsp::DefinitionResult
    gotoDefinition(const lsp::DefinitionParams &params,
                   const LSPCancellationToken &cancellationToken);

    std::optional<lsp::Location>
    gotoTypeDefinition(const lsp::TypeDefinitionParams &params,
                       const LSPCancellationToken &cancellationToken);
    QFuture<lsp::DefinitionResult>
    requestDefinition(lsp::DefinitionParams params, bool typeDefinition);
    QFuture<std::optional<lsp::Range>>
    requestDefinitionLink(lsp::DefinitionParams params);

public:
    enum class RenameError {
        Unavailable,
        None,
        InvalidName,
        OutsideScope,
        Unresolved,
        Conflict,
        DynamicReference,
        SourceChanged
    };

    struct RenameParams {
        QString path;
        lsp::Position position;
        // A null name requests the current symbol and its editable occurrences.
        QString newName;
        QString projectRoot;
        QStringList resources;
        QMap<QString, QString> openSources;
    };

    struct RenameFile {
        QString source;
        QByteArray diskDigest;
        QVector<lsp::TextEdit> edits;

        bool hasSameOccurrences(const RenameFile &other) const;
    };

    struct RenameResult {
        RenameError error = RenameError::Unavailable;
        QString path;
        QMap<QString, RenameFile> files;
        QMap<QString, QByteArray> inputs;
        QString symbolName;
    };

public:
    RenameResult rename(const RenameParams &params);
    QFuture<RenameResult> requestRename(RenameParams params);

    void initialize(const InitializationOptions &options);
    void setDevelopmentDefinitions(
        const QStringList &files,
        const WingScriptBind::ScriptSymbolCatalog &symbols);
    void setProjectRoot(const QString &root);

public:
    enum class SymbolSource { Catalog, Global, Plugin, System };
    enum class SymbolCategory {
        Standard,
        Document,
        Logging,
        Values,
        Data,
        Services,
        Network,
        Qt,
        Ffi,
        Plugins
    };

    struct Symbol {
        lsp::CompletionItem item;
        QString fullDeclaration;
        QStringList overloads;
        QList<Symbol> children;
        QString id;
        SymbolSource source = SymbolSource::Catalog;
        SymbolCategory category = SymbolCategory::Data;
        QStringList path;
        bool moduleRoot = false;
        QString membersFile;
        bool requiresImport = false;
        QString importPath;
        bool hasChildren = false;
    };

public:
    // A value snapshot of registered globals and types, independent of the
    // frontend type graph. Empty until initialization completes.
    QList<Symbol> globalSymbols();
    QList<Symbol> builtinSymbols();
    QList<Symbol> symbolChildren(const Symbol &symbol);

private:
    template <typename Function>
    inline auto invokeOnServer(Function function) {
        if (QThread::currentThread() == thread()) {
            return function();
        }
        using Result = decltype(function());
        if constexpr (std::is_void_v<Result>) {
            QMetaObject::invokeMethod(this, function,
                                      Qt::BlockingQueuedConnection);
        } else {
            Result result;
            QMetaObject::invokeMethod(
                this, [&] { result = function(); },
                Qt::BlockingQueuedConnection);
            return result;
        }
    }

    void updateDocument(const lsp::DocumentUri &uri, QString source,
                        std::optional<quint64> revision = std::nullopt);
    void invalidateDocument(const Luau::ModuleName &moduleName);
    void scheduleAnalysis(const lsp::DocumentUri &uri);
    void interruptAnalysis();
    void publishAnalysis(const lsp::DocumentUri &uri,
                         std::optional<quint64> revision,
                         const LSPCancellationToken &token = {});
    Symbol createGlobalSymbol(const QString &name, Luau::TypeId type,
                              lsp::CompletionItemKind kind,
                              LuauLsp::TypeDisplayOptions &options,
                              QSet<Luau::TypeId> &ancestors, int depth = 32);

private:
    struct TextSnapshot {
        inline TextSnapshot() = default;
        explicit TextSnapshot(QString source);

        QString text;
        QList<qsizetype> lineStarts;
        QStringView line(uint number) const;
        std::optional<Luau::Position>
        luauPosition(lsp::Position position) const;
        lsp::Position lspPosition(Luau::Position position) const;
        lsp::Range lspRange(const Luau::Location &location) const;
        qsizetype offset(Luau::Position position) const;
    };

    const TextSnapshot *managedText(const Luau::ModuleName &name) const;
    const TextSnapshot *moduleText(const Luau::ModuleName &name) const;
    std::optional<lsp::Location> moduleLocation(const Luau::ModuleName &name,
                                                const Luau::Location &location);
    std::optional<lsp::Location>
    typeReferenceLocation(const Luau::AstTypeReference &reference,
                          const Luau::Module &module, Luau::Position position,
                          const lsp::DocumentUri &uri,
                          const TextSnapshot &text);

private:
    struct DefinitionsFileState {
        TextSnapshot text;
        Luau::SourceModule sourceModule;
        /// The checked module must be kept alive so that weak_ptr references
        /// in UserDefinedFunctionData::owner (used by type functions) remain
        /// valid.
        Luau::ModulePtr checkedModule;
    };

    /// Mapping between a definitions package name to its loaded state.
    /// Used for documentation comment lookup within definition files and
    /// to keep checked modules alive for type function lifetime.
    std::unordered_map<Luau::ModuleName, DefinitionsFileState>
        m_definitionsFileState{};

private:
    Luau::Frontend m_frontend;
    Luau::Config m_defaultConfig;

    QHash<QString, QString> m_builtinModuleFiles;
    QString m_symbolCatalogFile;
    QString m_symbolDefinitionDirectory;

    struct DefinitionScopeSnapshot {
        decltype(Luau::Scope::bindings) bindings;
        decltype(Luau::Scope::exportedTypeBindings) types;
        decltype(Luau::Scope::privateTypeBindings) privateTypes;
    };

    std::optional<DefinitionScopeSnapshot> m_developmentScope;
    QStringList m_developmentDefinitions;
    QStringList m_pluginDefinitionFiles;
    QHash<QString, QString> m_typeDisplayNames;
    QList<Symbol> m_pluginRoots;
    QHash<QString, QList<Symbol>> m_pluginPages;
    QList<Symbol> m_catalogRoots;
    QList<Symbol> m_systemRoots;
    std::optional<QList<Symbol>> m_builtinRoots;
    QString m_projectRoot;
    QStringList m_readAllowedCfgRoots;
    std::unique_ptr<LuauModuleResolver> m_requireResolver;
    LuauModuleResolver::Options m_requireOptions;
    /// A registered definitions file passed by the client
    std::unordered_map<std::string, QString> m_definitionsFiles;
    /// Parsed documentation database
    Luau::DocumentationDatabase m_documentation{};
    /// Whether this workspace folder has completed an initial set up process.
    /// Workspaces are initialized lazily on demand.
    /// When a new request comes in and the workspace is not ready, we will
    /// prepare it then.
    bool m_isReady = false;

private:
    // Currently opened files where content is managed by client
    struct CompletionSnapshot {
        lsp::Position position;
        QVector<lsp::CompletionItem> items;
    };

    struct ManagedDocument {
        TextSnapshot text;
        std::optional<quint64> revision;
        std::unordered_set<Luau::ModuleName> dirtyDependents;
        std::optional<CompletionSnapshot> completion;
        RequestGeneration::Id analysisTicket = 0;
    };

    struct PendingDocument {
        RequestGeneration::Id ticket;
        QString source;
        std::optional<quint64> revision;
    };

private:
    std::unordered_map<Luau::ModuleName, ManagedDocument> m_managedFiles;

    struct RenameReadView {
        const QMap<QString, QString> &openSources;
        QMap<QString, std::optional<QString>> dependencies;
    };

    RenameReadView *m_renameReadView = nullptr;
    QMutex m_pendingDocumentsMutex;
    LSPCancellationToken m_activeAnalysis;
    QHash<lsp::DocumentUri, PendingDocument> m_pendingDocuments;
    // Guarded by m_pendingDocumentsMutex.
    RequestGeneration m_pendingRequests;
    // Used only on the server thread.
    RequestGeneration m_analysisRequests;
    QSet<QString> m_definitionModuleDirectories;
    mutable std::unordered_map<QString, Luau::Config> m_configCache{};

    /// Whether the first-time configuration (platform, global types) have been
    /// applied for this folder. First-time configuration is only applied once,
    /// and changes require a language server restart
    bool m_appliedFirstTimeConfiguration = false;

    // Luau resolver interfaces
private:
    virtual std::optional<Luau::SourceCode>
    readSource(const Luau::ModuleName &name) override;
    virtual std::optional<Luau::ModuleInfo>
    resolveModule(const Luau::ModuleInfo *context, Luau::AstExpr *expr,
                  const Luau::TypeCheckLimits &limits) override;
    virtual std::string
    getHumanReadableModuleName(const Luau::ModuleName &name) const override;
    virtual std::optional<std::string>
    getEnvironmentForModule(const Luau::ModuleName &name) const override;
    virtual const Luau::Config &
    getConfig(const Luau::ModuleName &name,
              const Luau::TypeCheckLimits &limits) const override;

private:
    void documentDiagnostics(const Luau::ModuleName &moduleName,
                             const LSPCancellationToken &token = {});

    /// Compute a document diagnostics report for a single file (and potentially
    /// related files) By default, this is called by the client for an open
    /// document. Hence we can expect that files are managed However, we
    /// sometimes call this as part of reverse-dependency updates (see
    /// updateTextDocument), where the file may be unmanaged In the default
    /// cause, we don't want to bother opening the file unnecessarily if it was
    /// closed.
    lsp::DocumentDiagnosticReport
    documentDiagnostics(const lsp::DocumentDiagnosticParams &params,
                        const LSPCancellationToken &cancellationToken,
                        bool allowUnmanagedFiles = false);

    // Check dependency diagnostics without retaining their internal type
    // graphs.
    Luau::CheckResult
    checkSimple(const Luau::ModuleName &moduleName,
                const LSPCancellationToken &cancellationToken);

    // Check using the document's configured mode and retain its type graph
    // for language features. Diagnostics and completion share one module.
    Luau::CheckResult
    checkStrict(const Luau::ModuleName &moduleName,
                const LSPCancellationToken &cancellationToken);

    void publishDiagnostics(const lsp::DocumentUri &uri,
                            const QVector<lsp::Diagnostic> &diagnostic,
                            quint64 revision = 0) const;

private:
    std::optional<QString> getDocumentationForAutocompleteEntry(
        const std::string &name, const Luau::AutocompleteEntry &entry,
        const std::vector<Luau::AstNode *> &ancestry,
        const Luau::ModulePtr &localModule, const Luau::Position &position);

    /// Get all moonwave-style documentation comments
    /// Performs transformations so that the comments are normalised to lines
    /// inside of it (i.e., trimming whitespace, removing comment start/end)
    QStringList getComments(const Luau::ModuleName &moduleName,
                            const Luau::Location &node);

    void initializeSymbolCatalog();
    void
    updatePluginSymbols(const WingScriptBind::ScriptSymbolCatalog &plugins);
    void initializeSystemSymbols(const QStringList &names);
    void configureTypeDisplay(LuauLsp::TypeDisplayOptions &options) const;
    void formatSymbolDeclaration(Symbol &symbol, Luau::TypeId type,
                                 LuauLsp::TypeDisplayOptions options);
    QString symbolTypeAnnotation(Luau::TypeId type,
                                 LuauLsp::TypeDisplayOptions &options);
    std::optional<QString> getDocumentationForType(const Luau::TypeId ty);

    std::optional<QString> getDocumentationForTypeReference(
        const Luau::ModuleName &moduleName, const Luau::ScopePtr &scope,
        const std::optional<Luau::AstName> &prefix, const Luau::Name &typeName);

    std::optional<QString>
    getDocumentationForAstNode(const Luau::ModuleName &moduleName,
                               const Luau::AstNode *node,
                               const Luau::ScopePtr scope);

    enum class DefinitionOrigin { Host, Plugin };

    void registerTypes();
    void loadPluginDefinitions(const QStringList &files);
    bool loadDefinitionsFromFile(const QString &path, DefinitionOrigin origin);

    std::optional<Luau::ModuleInfo>
    resolveStringRequire(const Luau::ModuleInfo *context,
                         const std::string_view requiredString,
                         const Luau::TypeCheckLimits &limits);

    Luau::LoadDefinitionFileResult
    loadDefinitionFile(const std::string &packageName,
                       const std::string &source);

    const Luau::ModulePtr getModule(const Luau::ModuleName &moduleName) const;

    const Luau::Config &
    readConfigRec(const QString &path,
                  const Luau::TypeCheckLimits &limits) const;

    void loadConfig(
        const QString &filePath,
        const std::function<std::optional<std::string>(const std::string &)>
            &parse) const;

    bool isIgnoredFile(const Luau::ModuleName &moduleName) const;
    bool isDefinitionFile(const Luau::ModuleName &moduleName) const;
};

#endif // LUAULANGUAGESERVER_H
