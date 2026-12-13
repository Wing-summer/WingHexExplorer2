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

#include "luaulanguageserver.h"

#include <algorithm>
#include <limits>
#include <memory>
#include <string_view>
#include <unordered_map>
#include <utility>

#include <QByteArrayView>
#include <QDebug>
#include <QFileInfo>
#include <QPromise>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSet>
#include <QTimer>
#include <QUrl>

#include "lua.h"

#include "Luau/AstQuery.h"
#include "Luau/BuiltinDefinitions.h"
#include "Luau/Cancellation.h"
#include "Luau/Config.h"
#include "Luau/ConstraintSolver.h"
#include "Luau/FileResolver.h"
#include "Luau/FragmentAutocomplete.h"
#include "Luau/LuauConfig.h"
#include "Luau/Normalize.h"
#include "Luau/PrettyPrinter.h"
#include "Luau/StringUtils.h"
#include "Luau/Subtyping.h"
#include "Luau/TimeTrace.h"
#include "Luau/ToString.h"
#include "Luau/TxnLog.h"
#include "Luau/TypeChecker2.h"
#include "Luau/TypeFunctionRuntime.h"
#include "Luau/TypeUtils.h"
#include "Luau/UnifierSharedState.h"

#include "attachcommentsvisitor.h"
#include "class/file/fileutilities.h"
#include "findnodetype.h"
#include "luau/luauconfigfiles.h"
#include "luau/luaumoduleresolver.h"
#include "luau/runtime/scriptfile.h"
#include "luau/runtime/scriptrepository.h"
#include "luau/textarguments.h"
#include "semantictokensvisitor.h"
#include "typehelpers.h"

struct LuauConfigInterruptInfo {
    Luau::TypeCheckLimits limits;
    std::string module;
};

/// Defining sort text levels assigned to completion items
/// Note that sort text is lexicographically
namespace SortText {
using SortTextT = const char *;
static constexpr SortTextT PrioritisedSuggestion = "0";
static constexpr SortTextT TableProperties = "1";
static constexpr SortTextT CorrectTypeKind = "2";
static constexpr SortTextT CorrectFunctionResult = "3";
static constexpr SortTextT Default = "4";
static constexpr SortTextT WrongIndexType = "5";
static constexpr SortTextT MetatableIndex = "6";
static constexpr SortTextT AutoImports = "7";
static constexpr SortTextT AutoImportsAbsolute = "71";
static constexpr SortTextT Keywords = "8";
static constexpr SortTextT Deprioritized = "9";
} // namespace SortText

std::optional<QString> getTypeName(Luau::TypeId typeId) {
    std::optional<QString> name;
    auto ty = Luau::follow(typeId);

    if (auto typeName = Luau::getName(ty)) {
        name = QString::fromStdString(*typeName);
    } else if (auto mtv = Luau::get<Luau::MetatableType>(ty)) {
        if (auto mtvName = Luau::getName(mtv->metatable)) {
            name = QString::fromStdString(*mtvName);
        }
    } else if (auto parentClass = Luau::get<Luau::ExternType>(ty)) {
        name = QString::fromStdString(parentClass->name);
    }
    // strip synthetic typeof() for builtin tables
    if (name && name->startsWith(QLatin1String("typeof(")) &&
        name->endsWith(')')) {
        return name->sliced(7, name->length() - 8);
    } else {
        return name;
    }
}

static Luau::AstNode *findNodeOrTypeAtPosition(const Luau::SourceModule &source,
                                               Luau::Position pos) {
    const Luau::Position end = source.root->location.end;
    if (pos < source.root->location.begin) {
        return source.root;
    }
    if (pos > end) {
        pos = end;
    }
    FindNodeType findNode{pos, end, /* closed: */ false};
    findNode.visit(source.root);
    return findNode.best;
}

static Luau::AstNode *
findNodeOrTypeAtPositionClosed(const Luau::SourceModule &source,
                               Luau::Position pos) {
    const Luau::Position end = source.root->location.end;
    if (pos < source.root->location.begin) {
        return source.root;
    }

    if (pos > end) {
        pos = end;
    }

    FindNodeType findNode{pos, end, /* closed: */ true};
    findNode.visit(source.root);
    return findNode.best;
}

LUAU_FASTINT(LuauTypeInferRecursionLimit)
LUAU_FASTINT(LuauTypeInferIterationLimit)

// Use the same subtyping rules as the new solver autocomplete checks.
static bool checkOverloadMatch(Luau::TypePackId subTp,
                               const Luau::FunctionType &function,
                               Luau::NotNull<Luau::Scope> scope,
                               Luau::TypeArena *typeArena,
                               Luau::NotNull<Luau::BuiltinTypes> builtinTypes) {
    Luau::InternalErrorReporter iceReporter;
    Luau::UnifierSharedState unifierState(&iceReporter);
    Luau::Normalizer normalizer{typeArena, builtinTypes,
                                Luau::NotNull{&unifierState},
                                Luau::SolverMode::New};
    unifierState.counters.recursionLimit = FInt::LuauTypeInferRecursionLimit;
    unifierState.counters.iterationLimit = FInt::LuauTypeInferIterationLimit;
    Luau::TypeCheckLimits limits;
    Luau::TypeFunctionRuntime runtime{Luau::NotNull{&iceReporter},
                                      Luau::NotNull{&limits}};
    Luau::Subtyping subtyping{
        builtinTypes, Luau::NotNull{typeArena}, Luau::NotNull{&normalizer},
        Luau::NotNull{&runtime}, Luau::NotNull{&iceReporter}};
    // Signature help also runs while arguments are still being entered.
    // Pad missing arguments, without adding a variadic tail to a finite call.
    auto [arguments, tail] = Luau::flatten(subTp);
    const auto [parameters, parameterTail] = Luau::flatten(function.argTypes);
    if (arguments.size() < parameters.size()) {
        arguments.resize(parameters.size(), builtinTypes->anyType);
        subTp = typeArena->addTypePack(arguments, tail);
    }
    return subtyping
        .isSubtype(subTp, function.argTypes, scope, function.generics,
                   function.genericPacks)
        .isSubtype;
}

static std::optional<Luau::ModuleName>
lookupImportedModule(const Luau::Scope &deepScope, const Luau::Name &name) {
    const Luau::Scope *scope = &deepScope;
    while (true) {
        auto it = scope->importedModules.find(name);
        if (it != scope->importedModules.end()) {
            return it->second;
        }

        if (scope->parent) {
            scope = scope->parent.get();
        } else {
            return std::nullopt;
        }
    }
}

static std::optional<Luau::Location>
lookupTypeLocation(const Luau::Scope &deepScope, const Luau::Name &name) {
    const Luau::Scope *scope = &deepScope;
    while (true) {
        auto it = scope->typeAliasLocations.find(name);
        if (it != scope->typeAliasLocations.end()) {
            return it->second;
        }

        if (scope->parent) {
            scope = scope->parent.get();
        } else {
            return std::nullopt;
        }
    }
}

static QString printMoonwaveDocumentation(const QStringList &comments) {
    if (comments.empty()) {
        return {};
    }

    QString result;
    QStringList fields;
    QStringList params;
    QStringList returns;
    QStringList throws;

    for (auto &comment : comments) {
        if (comment.startsWith(QLatin1String("@param "))) {
            params.emplace_back(comment);
        } else if (comment.startsWith(QLatin1String("@return "))) {
            returns.emplace_back(comment);
        } else if (comment.startsWith(QLatin1String("@error "))) {
            throws.emplace_back(comment);
        } else if (comment.startsWith(QLatin1String("@field "))) {
            fields.emplace_back(comment);
        } else if (comment == QLatin1String("@private")) {
            result += QStringLiteral("**Private**\n");
        } else if (comment == QLatin1String("@yields")) {
            result += QStringLiteral("**Yields**\n");
        } else if (comment == QLatin1String("@unreleased")) {
            result += QStringLiteral("**Unreleased**\n");
        } else if (comment == QLatin1String("@plugin")) {
            result += QStringLiteral("**Plugin**\n");
        } else if (comment == QLatin1String("@readonly")) {
            result += QStringLiteral("**Read Only**\n");
        } else if (comment.startsWith(QLatin1String("@deprecated "))) {
            result += QStringLiteral("**Deprecated** ");

            auto description = comment.sliced(12);
            auto version = description;

            if (auto space = description.indexOf(' '); space >= 0) {
                version = description.sliced(0, space);
                description = description.sliced(space);
            }

            if (version == description) {
                result += '`' + version + '`' + '\n';
            } else {
                result += '`' + version + '`' + description + '\n';
            }
        } else if (comment.startsWith(QLatin1String("@since "))) {
            result += QStringLiteral("**Since** `") + comment.sliced(7) +
                      QStringLiteral("`\n");
        } else if (comment == QLatin1String("@ignore") ||
                   comment.startsWith(QLatin1String("@tag ")) ||
                   comment.startsWith(QLatin1String("@within ")) ||
                   comment.startsWith(QLatin1String("@class ")) ||
                   comment.startsWith(QLatin1String("@function ")) ||
                   comment.startsWith(QLatin1String("@method ")) ||
                   comment.startsWith(QLatin1String("@prop ")) ||
                   comment.startsWith(QLatin1String("@interface ")) ||
                   comment.startsWith(QLatin1String("@type ")) ||
                   comment.startsWith(QLatin1String("@__index ")) ||
                   comment.startsWith(QLatin1String("@external "))) {
            // Ignore
            continue;
        } else {
            result += comment + '\n';
        }
    }

    if (!fields.isEmpty()) {
        result += QLatin1String("\n\n**Fields**\n");
        for (auto &field : fields) {
            auto fieldText = field.sliced(7);

            // Parse name
            auto fieldName = fieldText;
            if (auto space = fieldText.indexOf(' '); space >= 0) {
                fieldName = fieldText.sliced(0, space);
                fieldText = fieldText.sliced(space);
            }

            if (fieldText == fieldName) {
                result += QStringLiteral("\n- `") + fieldName + '`';
            } else {
                result += QStringLiteral("\n- `") + fieldName + '`' + fieldText;
            }
        }
    }

    if (!params.isEmpty()) {
        result += QLatin1String("\n\n**Parameters**\n");
        for (auto &param : params) {
            auto paramText = param.sliced(7);

            // Parse name
            auto paramName = paramText;
            if (auto space = paramText.indexOf(' '); space >= 0) {
                paramName = paramText.sliced(0, space);
                paramText = paramText.sliced(space);
            }

            if (paramText == paramName) {
                result += "\n- `" + paramName + "`";
            } else {
                result += "\n- `" + paramName + "`" + paramText;
            }
        }
    }

    if (!returns.isEmpty()) {
        result += QLatin1String("\n\n**Returns**\n");
        for (auto &ret : returns) {
            auto returnText = ret.sliced(8);

            // Parse return type
            auto retType = returnText;
            if (auto delim = returnText.indexOf(QLatin1String(" --"));
                delim >= 0) {
                retType = returnText.sliced(0, delim);
                returnText = returnText.sliced(delim);
            }

            if (!retType.isEmpty() && retType != returnText) {
                result += QLatin1String("\n- `") + retType + '`' + returnText;
            } else {
                result += QLatin1String("\n- ") + returnText;
            }
        }
    }

    if (!throws.isEmpty()) {
        result += QLatin1String("\n\n**Throws**\n");
        for (auto &thr : throws) {
            auto throwText = thr.sliced(7);

            // Parse throw type
            auto throwType = throwText;
            if (auto delim = throwText.indexOf(QLatin1String(" --"));
                delim >= 0) {
                throwType = throwText.sliced(0, delim);
                throwText = throwText.sliced(delim);
            }

            if (!throwType.isEmpty() && throwType != throwText) {
                result += QStringLiteral("\n- `") + throwType + '`' + throwText;
            } else {
                result += QStringLiteral("\n- ") + throwText;
            }
        }
    }

    return result;
}

static std::vector<Luau::Comment>
getCommentLocations(const Luau::SourceModule *module,
                    const Luau::Location &node) {
    if (!module) {
        return {};
    }

    AttachCommentsVisitor visitor{node, module->commentLocations};
    visitor.visit(module->root);
    return visitor.attachComments();
}

static inline lsp::DocumentUri getUri(const Luau::ModuleName &moduleName) {
    const auto name = QString::fromStdString(moduleName);
    return QFileInfo(name).isAbsolute() ? QUrl::fromLocalFile(name)
                                        : QUrl(name);
}

static inline Luau::ModuleName getModuleName(const lsp::DocumentUri &uri) {
    return uri.isLocalFile() ? uri.toLocalFile().toStdString()
                             : uri.toString().toStdString();
}

constexpr auto keywords = {
    "and", "break",    "do",     "else", "elseif", "end",   "false",
    "for", "function", "if",     "in",   "local",  "nil",   "not",
    "or",  "repeat",   "return", "then", "true",   "until", "while"};

static bool isKeyword(std::string_view s) {
    return std::find(keywords.begin(), keywords.end(), s) != keywords.end();
}

static bool isIdentifier(std::string_view s) {
    return Luau::isIdentifier(s) && !isKeyword(s);
}

static bool canSuggestType(Luau::TypeId ty) {
    ty = Luau::follow(ty);
    if (Luau::get<Luau::AnyType>(ty) || Luau::get<Luau::ErrorType>(ty) ||
        Luau::get<Luau::GenericType>(ty) || Luau::get<Luau::FreeType>(ty)) {
        return false;
    }
    if (Luau::get<Luau::MetatableType>(ty)) {
        return false;
    }
    if (const Luau::TableType *ttv = Luau::get<Luau::TableType>(ty)) {
        if (ttv->name) {
            return true;
        }
        if (ttv->syntheticName) {
            return false;
        }
    }
    return true;
}

static bool canSuggestTypePack(Luau::TypePackId tp) {
    tp = Luau::follow(tp);
    if (Luau::get<Luau::ErrorTypePack>(tp) ||
        Luau::get<Luau::GenericTypePack>(tp) ||
        Luau::get<Luau::FreeTypePack>(tp)) {
        return false;
    }
    auto [head, tail] = Luau::flatten(tp);
    for (Luau::TypeId headTy : head) {
        if (!canSuggestType(headTy)) {
            return false;
        }
    }
    return true;
}

/// Construct the initial type description from a typeFun, i.e. Foo<T>
static QString toStringTypeFun(const std::string typeName,
                               const Luau::TypeFun &typeFun) {
    auto output = QString::fromStdString(typeName);
    if (!typeFun.typeParams.empty() || !typeFun.typePackParams.empty()) {
        output += '<';
        bool addComma = false;
        for (const auto &typeParam : typeFun.typeParams) {
            if (addComma) {
                output += QLatin1String(", ");
            }
            output += Luau::toString(Luau::follow(typeParam.ty));
            if (typeParam.defaultValue) {
                output += QLatin1String(" = ");
                output += Luau::toString(
                    Luau::follow(typeParam.defaultValue.value()));
            }
            addComma = true;
        }
        for (const auto &typePack : typeFun.typePackParams) {
            if (addComma) {
                output += QLatin1String(", ");
            }
            output += Luau::toString(Luau::follow(typePack.tp));
            if (typePack.defaultValue) {
                output += QLatin1String(" = ");
                output +=
                    Luau::toString(Luau::follow(typePack.defaultValue.value()));
            }
            addComma = true;
        }
        output += '>';
    }
    return output;
}

template <typename T>
static std::optional<QString> tryGetAnnotation(const Luau::ScopePtr &scope,
                                               T ty) {
    LuauLsp::TypeDisplayOptions opts;
    opts.useLineBreaks = false;
    opts.hideTableKind = true;
    opts.functionTypeArguments = true;
    opts.scope = scope;
    auto result = Luau::toStringDetailed(ty, opts);
    if (result.error || result.invalid || result.cycle || result.truncated) {
        return std::nullopt;
    }
    return QString::fromStdString(result.name);
}

static std::optional<QString> tryGetTypeAnnotation(const Luau::ScopePtr &scope,
                                                   Luau::TypeId ty) {
    if (!canSuggestType(ty)) {
        return std::nullopt;
    }
    return tryGetAnnotation(scope, ty);
}

static std::optional<QString>
tryGetTypePackAnnotation(const Luau::ScopePtr &scope, Luau::TypePackId tp) {
    if (!canSuggestTypePack(tp)) {
        return std::nullopt;
    }
    return tryGetAnnotation(scope, tp);
}

static QString buildGeneratedFunctionSnippet(const Luau::FunctionType *ftv,
                                             const Luau::ScopePtr &scope,
                                             bool addTypeAnnotations,
                                             bool addTabstopForParameters) {
    auto snippet = QStringLiteral("function(");
    auto [args, tail] = Luau::flatten(ftv->argTypes);

    bool first = true;
    size_t snippetIndex = 1;
    for (size_t argIdx = 0; argIdx < args.size(); ++argIdx) {
        if (!first) {
            snippet += QLatin1String(", ");
        } else {
            first = false;
        }
        QString name;
        if (argIdx < ftv->argNames.size() && ftv->argNames[argIdx]) {
            name = QString::fromStdString(ftv->argNames[argIdx]->name);
        } else {
            name = 'a' + QString::number(argIdx);
        }

        if (addTabstopForParameters) {
            snippet += QLatin1String("${") + QString::number(snippetIndex++) +
                       ':' + name + '}';
        } else {
            snippet += name;
        }

        if (addTypeAnnotations) {
            if (auto typeStr = tryGetTypeAnnotation(scope, args[argIdx])) {
                snippet += ": ";
                snippet += *typeStr;
            }
        }
    }

    if (tail && (Luau::isVariadic(*tail) ||
                 Luau::get<Luau::FreeTypePack>(Luau::follow(*tail)))) {
        if (!first) {
            snippet += QLatin1String(", ");
        }

        std::optional<QString> varArgType;
        if (addTypeAnnotations) {
            if (const auto *pack =
                    Luau::get<Luau::VariadicTypePack>(Luau::follow(*tail))) {
                varArgType = tryGetTypeAnnotation(scope, pack->ty);
            }
        }

        snippet += varArgType ? QString(QLatin1String("...: ") + *varArgType)
                              : QStringLiteral("...");
    }

    snippet += ')';

    if (addTypeAnnotations) {
        auto [rets, retTail] = Luau::flatten(ftv->retTypes);
        if (const size_t totalRetSize = rets.size() + (retTail ? 1 : 0);
            totalRetSize > 0) {
            if (auto returnTypes =
                    tryGetTypePackAnnotation(scope, ftv->retTypes)) {
                snippet += QLatin1String(": ");
                bool wrap = totalRetSize != 1;
                if (wrap) {
                    snippet += '(';
                }
                snippet += *returnTypes;
                if (wrap) {
                    snippet += ')';
                }
            }
        }
    }

    snippet += QLatin1String("\n\t$0\nend");
    return snippet;
}

static QPair<QString, QString>
computeLabelDetailsForFunction(const Luau::AutocompleteEntry &entry,
                               const Luau::FunctionType *ftv,
                               LuauLsp::TypeDisplayOptions displayOptions) {
    auto detail = QStringLiteral("(");
    auto parenthesesSnippet = QStringLiteral("(");

    bool comma = false;
    size_t argIndex = 0;
    size_t snippetIndex = 1;

    auto [minCount, _] =
        Luau::getParameterExtents(Luau::TxnLog::empty(), ftv->argTypes, true);

    // Include 'unknown' arguments as required types
    for (auto arg : ftv->argTypes) {
        if (Luau::get<Luau::UnknownType>(follow(arg))) {
            minCount += 1;
        }
    }
    auto it = Luau::begin(ftv->argTypes);
    for (; it != Luau::end(ftv->argTypes); ++it, ++argIndex) {
        auto argName = QStringLiteral("_");
        if (argIndex < ftv->argNames.size() && ftv->argNames.at(argIndex)) {
            argName = QString::fromStdString(ftv->argNames.at(argIndex)->name);
        }

        if (argIndex == 0 && entry.indexedWithSelf) {
            continue;
        }

        // If the rest of the arguments are optional, don't include in
        // filled call arguments
        bool includeParensSnippet = argIndex < minCount;

        if (comma) {
            detail += QLatin1String(", ");
            if (includeParensSnippet) {
                parenthesesSnippet += QLatin1String(", ");
            }
        }

        detail += argName;
        if (includeParensSnippet) {
            parenthesesSnippet += QLatin1String("${") +
                                  QString::number(snippetIndex) + ':' +
                                  argName + '}';
        }

        comma = true;
        snippetIndex++;
    }

    if (auto tail = it.tail(); tail && !Luau::isEmpty(*tail)) {
        tail = Luau::follow(tail);
        if (auto vtp = Luau::get<Luau::VariadicTypePack>(tail);
            !vtp || !vtp->hidden) {
            if (comma) {
                detail += QLatin1String(", ");
            }
            detail += LuauLsp::displayType(*tail, displayOptions);
        }
    }

    // If Luau recommended we put the cursor inside, but we haven't recorded
    // any arguments yet, then we are going to fail to do this. This can
    // happen when all the arguments to function are optional or any (e.g.,
    // wait or require) Let's force a tabstop inside if this happens
    if (entry.parens == Luau::ParenthesesRecommendation::CursorInside &&
        parenthesesSnippet == QLatin1String("(")) {
        parenthesesSnippet += QLatin1String("$1");
    }

    detail += ')';
    parenthesesSnippet += ')';

    return qMakePair(detail, parenthesesSnippet);
}

static bool isInitLuauFile(const QFileInfo &uri) {
    auto name = uri.fileName();
    return name == QLatin1String("init") ||
           name.startsWith(QLatin1String("init."));
}

inline static bool startsWith(std::string_view haystack,
                              std::string_view needle) {
    // ::starts_with is C++20
    return haystack.size() >= needle.size() &&
           haystack.substr(0, needle.size()) == needle;
}

inline constexpr bool endsWith(std::string_view s,
                               std::string_view suffix) noexcept {
    return s.size() >= suffix.size() &&
           s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

static lsp::Range toLspRange(const Luau::Location &loc) {
    return {{loc.begin.line, loc.begin.column}, {loc.end.line, loc.end.column}};
}

static QString getParentPath(const QString &path) {
    QFileInfo finfo(path);
    if (!finfo.exists()) {
        return {};
    }
    return finfo.absolutePath();
}

static lsp::Diagnostic
createTypeErrorDiagnostic(const Luau::TypeError &error,
                          Luau::FileResolver *fileResolver) {
    QString message;
    if (const auto *syntaxError =
            Luau::get_if<Luau::SyntaxError>(&error.data)) {
        message = QLatin1String("SyntaxError: ");
        message += syntaxError->message;
    } else {
        message = QLatin1String("TypeError: ");
        message +=
            Luau::toString(error, Luau::TypeErrorToStringOptions{fileResolver});
    }

    lsp::Diagnostic diagnostic;
    diagnostic.source = QLatin1String("Luau");
    diagnostic.code = error.code();
    diagnostic.message = message;
    diagnostic.severity = lsp::DiagnosticSeverity::Error;
    diagnostic.range = toLspRange(error.location);
    diagnostic.codeDescription =
        lsp::CodeDescription{QUrl(QStringLiteral("https://luau.org/types"))};
    return diagnostic;
}

static lsp::Diagnostic createLintDiagnostic(const Luau::LintWarning &lint) {
    std::string lintName = Luau::LintWarning::getName(lint.code);
    lsp::Diagnostic diagnostic;
    diagnostic.source = QLatin1String("Luau");
    diagnostic.code = lint.code;
    diagnostic.message = QString::fromStdString(lintName) +
                         QLatin1String(": ") +
                         QString::fromStdString(lint.text);
    diagnostic.severity =
        lsp::DiagnosticSeverity::Warning; // Configuration can convert this
                                          // to an error
    diagnostic.range = toLspRange(lint.location);
    const QString href = QStringLiteral("https://luau.org/lint#") +
                         QString::fromStdString(lintName).toLower() + "-" +
                         QString::number(lint.code);
    diagnostic.codeDescription = lsp::CodeDescription{QUrl(href)};

    if (lint.code == Luau::LintWarning::Code::Code_LocalUnused ||
        lint.code == Luau::LintWarning::Code::Code_ImportUnused ||
        lint.code == Luau::LintWarning::Code::Code_FunctionUnused) {
        diagnostic.tags.emplace_back(lsp::DiagnosticTag::Unnecessary);
    } else if (lint.code == Luau::LintWarning::Code::Code_DeprecatedApi ||
               lint.code == Luau::LintWarning::Code::Code_DeprecatedGlobal) {
        diagnostic.tags.emplace_back(lsp::DiagnosticTag::Deprecated);
    }

    return diagnostic;
}

static lsp::Diagnostic
createParseErrorDiagnostic(const Luau::ParseError &error) {
    lsp::Diagnostic diagnostic;
    diagnostic.source = QLatin1String("Luau");
    diagnostic.code = QLatin1String("SyntaxError");
    diagnostic.message = QLatin1String("SyntaxError: ") +
                         QString::fromStdString(error.getMessage());
    diagnostic.severity = lsp::DiagnosticSeverity::Error;
    diagnostic.range = toLspRange(error.getLocation());
    diagnostic.codeDescription =
        lsp::CodeDescription{QUrl(QStringLiteral("https://luau.org/syntax"))};
    return diagnostic;
}

QString codeBlock(const char *language, const QString &code) {
    auto marker = QLatin1String("```");
    return marker + language + '\n' + code + '\n' + marker;
}

/// Returns a markdown string of the provided documentation
/// If we can't find any documentation for the given symbol, then we return
/// nullopt
static std::optional<QString>
printDocumentation(const Luau::DocumentationDatabase &database,
                   const Luau::DocumentationSymbol &symbol) {
    if (auto documentation = database.find(symbol)) {
        QString result;
        if (auto *basic = documentation->get_if<Luau::BasicDocumentation>()) {
            result = QString::fromStdString(basic->documentation);
            if (!basic->learnMoreLink.empty()) {
                result += QLatin1String("\n\n[Learn More](") +
                          QString::fromStdString(basic->learnMoreLink) + ')';
            }
            if (!basic->codeSample.empty()) {
                result += QLatin1String("\n\n") +
                          codeBlock("luau",
                                    QString::fromStdString(basic->codeSample));
            }
        } else if (auto *func =
                       documentation->get_if<Luau::FunctionDocumentation>()) {
            result = QString::fromStdString(func->documentation);
            if (!func->learnMoreLink.empty()) {
                result += QLatin1String("\n\n[Learn More](") +
                          QString::fromStdString(func->learnMoreLink) + ')';
            }
            if (!func->codeSample.empty()) {
                result +=
                    QLatin1String("\n\n") +
                    codeBlock("luau", QString::fromStdString(func->codeSample));
            }
        } else if (auto *overloaded =
                       documentation
                           ->get_if<Luau::OverloadedFunctionDocumentation>()) {
            if (overloaded->overloads.size() > 0) {
                // Use the first overload
                if (auto firstOverloadDocs = printDocumentation(
                        database, overloaded->overloads.begin()->second)) {
                    result = *firstOverloadDocs;
                }

                auto remainingOverloads = overloaded->overloads.size() - 1;
                result += QLatin1String("\n\n*+") +
                          QString::number(remainingOverloads) +
                          QLatin1String(" overload") +
                          QLatin1String(remainingOverloads == 1 ? "*" : "s*");
            }
        } else if (auto *tbl =
                       documentation->get_if<Luau::TableDocumentation>()) {
            result = QString::fromStdString(tbl->documentation);
            if (!tbl->learnMoreLink.empty()) {
                result += QLatin1String("\n\n[Learn More](") +
                          QString::fromStdString(tbl->learnMoreLink) + ')';
            }
            if (!tbl->codeSample.empty()) {
                result +=
                    QLatin1String("\n\n") +
                    codeBlock("luau", QString::fromStdString(tbl->codeSample));
            }
        }
        return result;
    }

    return std::nullopt;
}

static bool deprecated(const Luau::AutocompleteEntry &entry,
                       std::optional<lsp::MarkupContent> documentation) {
    if (entry.deprecated) {
        return true;
    }

    // Luau also exposes deprecation through function types for some builtins.
    if (entry.type) {
        const auto ty = Luau::follow(*entry.type);
        if (const auto ftv = Luau::get<Luau::FunctionType>(ty);
            ftv && ftv->isDeprecatedFunction) {
            return true;
        } else if (const auto itv = Luau::get<Luau::IntersectionType>(ty)) {
            const auto allDeprecated = std::all_of(
                itv->parts.begin(), itv->parts.end(), [](const auto &part) {
                    const auto partTy = Luau::follow(part);
                    const auto ftv = Luau::get<Luau::FunctionType>(partTy);
                    return ftv && ftv->isDeprecatedFunction;
                });
            if (allDeprecated) {
                return true;
            }
        }
    }

    if (documentation) {
        if (documentation->value.contains(QLatin1String("@deprecated")) ||
            documentation->value.contains(QLatin1String("**Deprecated**"))) {
            return true;
        }
    }

    return false;
}

static std::optional<lsp::CompletionItemKind>
entryKind(const QString &label, const Luau::AutocompleteEntry &entry) {
    if (entry.type.has_value() &&
        entry.kind != Luau::AutocompleteEntryKind::Type) {
        auto id = Luau::follow(entry.type.value());
        if (Luau::isOverloadedFunction(id)) {
            return lsp::CompletionItemKind::Function;
        }

        // Try to infer more type info about the entry to provide better
        // suggestion info
        if (Luau::get<Luau::FunctionType>(id)) {
            return lsp::CompletionItemKind::Function;
        }
    }

    if (std::find(entry.tags.begin(), entry.tags.end(), "Alias") !=
        entry.tags.end()) {
        return lsp::CompletionItemKind::Constant;
    } else if (std::find(entry.tags.begin(), entry.tags.end(), "File") !=
               entry.tags.end()) {
        return lsp::CompletionItemKind::File;
    } else if (std::find(entry.tags.begin(), entry.tags.end(), "Directory") !=
               entry.tags.end()) {
        return lsp::CompletionItemKind::Folder;
    }

    switch (entry.kind) {
    case Luau::AutocompleteEntryKind::Property:
        return lsp::CompletionItemKind::Field;
    case Luau::AutocompleteEntryKind::Binding:
        return lsp::CompletionItemKind::Variable;
    case Luau::AutocompleteEntryKind::Keyword:
        return lsp::CompletionItemKind::Keyword;
    case Luau::AutocompleteEntryKind::String:
        return lsp::CompletionItemKind::Constant;
    case Luau::AutocompleteEntryKind::Type:
        return lsp::CompletionItemKind::Interface;
    case Luau::AutocompleteEntryKind::Module:
        return lsp::CompletionItemKind::Module;
    case Luau::AutocompleteEntryKind::GeneratedFunction:
        return lsp::CompletionItemKind::Function;
    case Luau::AutocompleteEntryKind::RequirePath: {
        if (label == ".." || label == ".") {
            return lsp::CompletionItemKind::Folder;
        }
        return lsp::CompletionItemKind::File;
    }
    case Luau::AutocompleteEntryKind::HotComment:
        return lsp::CompletionItemKind::Snippet;
    }

    return std::nullopt;
}

static const char *sortText(const Luau::Frontend &frontend, const QString &name,
                            const lsp::CompletionItem &item,
                            const Luau::AutocompleteEntry &entry,
                            const std::unordered_set<std::string> &tags) {
    if (item.deprecated) {
        return SortText::Deprioritized;
    }
    // If it's a file or directory alias, de-prioritise it compared to
    // normal paths
    if (std::find(entry.tags.begin(), entry.tags.end(), "Alias") !=
        entry.tags.end()) {
        return SortText::AutoImports;
    }

    // If the entry is `loadstring`, deprioritise it
    auto &completionGlobals = frontend.globals;
    if (auto it = completionGlobals.globalScope->bindings.find(
            Luau::AstName("loadstring"));
        it != completionGlobals.globalScope->bindings.end()) {
        if (entry.type == it->second.typeId) {
            return SortText::Deprioritized;
        }
    }

    if (entry.wrongIndexType) {
        return SortText::WrongIndexType;
    } else if (entry.kind == Luau::AutocompleteEntryKind::Property &&
               LuauLsp::isMetamethod(name)) {
        return SortText::MetatableIndex;
    } else if (entry.kind == Luau::AutocompleteEntryKind::Property) {
        return SortText::TableProperties;
    } else if (entry.kind == Luau::AutocompleteEntryKind::Keyword) {
        // These keywords are contextual and only show up when relevant -
        // they should be prioritised over other suggestions
        if (name == QLatin1String("else") || name == QLatin1String("elseif") ||
            name == QLatin1String("until") || name == QLatin1String("end")) {
            return SortText::PrioritisedSuggestion;
        }
        return SortText::Keywords;
    } else if (entry.typeCorrect == Luau::TypeCorrectKind::Correct) {
        return SortText::CorrectTypeKind;
    } else if (entry.typeCorrect ==
               Luau::TypeCorrectKind::CorrectFunctionResult) {
        return SortText::CorrectFunctionResult;
    }

    return SortText::Default;
}

LuauLanguageServer::TextSnapshot::TextSnapshot(QString source)
    : text(std::move(source)), lineStarts{0} {
    const QStringView view(text);
    for (auto end = view.indexOf(QLatin1Char('\n')); end >= 0;
         end = view.indexOf(QLatin1Char('\n'), end + 1)) {
        lineStarts.append(end + 1);
    }
}

QStringView LuauLanguageServer::TextSnapshot::line(uint number) const {
    if (number >= size_t(lineStarts.size())) {
        return {};
    }
    const auto start = lineStarts[number];
    const auto end = size_t(number) + 1 < size_t(lineStarts.size())
                         ? lineStarts[number + 1] - 1
                         : text.size();
    return QStringView(text).sliced(start, end - start);
}

std::optional<Luau::Position>
LuauLanguageServer::TextSnapshot::luauPosition(lsp::Position position) const {
    if (position.line >= size_t(lineStarts.size())) {
        return std::nullopt;
    }
    const auto sourceLine = line(position.line);
    if (position.character > size_t(sourceLine.size())) {
        return std::nullopt;
    }
    return Luau::Position{
        position.line,
        unsigned(sourceLine.first(position.character).toUtf8().size())};
}

lsp::Position
LuauLanguageServer::TextSnapshot::lspPosition(Luau::Position position) const {
    const auto bytes = line(position.line).toUtf8();
    const auto prefix = QByteArrayView(bytes).first(
        std::min<qsizetype>(position.column, bytes.size()));
    return {position.line, uint(QString::fromUtf8(prefix).size())};
}

lsp::Range LuauLanguageServer::TextSnapshot::lspRange(
    const Luau::Location &location) const {
    return {lspPosition(location.begin), lspPosition(location.end)};
}

qsizetype
LuauLanguageServer::TextSnapshot::offset(Luau::Position position) const {
    if (position.line >= size_t(lineStarts.size())) {
        return -1;
    }
    const auto bytes = line(position.line).toUtf8();
    if (position.column > size_t(bytes.size())) {
        return -1;
    }
    return lineStarts[position.line] +
           QString::fromUtf8(QByteArrayView(bytes).first(position.column))
               .size();
}

LuauLanguageServer &LuauLanguageServer::instance() {
    struct ServerThread {
        QThread thread;
        LuauLanguageServer *server = new LuauLanguageServer;

        ServerThread() {
            server->moveToThread(&thread);
            QObject::connect(&thread, &QThread::finished, server,
                             &QObject::deleteLater);
            thread.start();
        }

        ~ServerThread() {
            thread.quit();
            thread.wait();
        }
    };

    static ServerThread worker;
    return *worker.server;
}

LuauLanguageServer::LuauLanguageServer()
    : m_frontend(Luau::Frontend(Luau::SolverMode::New, this, this,
                                {/* retainFullTypeGraphs: */ true,
                                 /* forAutocomplete: */ false,
                                 /* runLintChecks: */ true})) {
    m_defaultConfig.mode = Luau::Mode::Nonstrict;
}

LuauLanguageServer::~LuauLanguageServer() = default;

void LuauLanguageServer::onOpenDocument(const lsp::DocumentUri &uri,
                                        QTextDocument *document) {
    if (document) {
        const auto source = document->toPlainText();
        invokeOnServer([&] {
            updateDocument(uri, source);
            publishAnalysis(uri, std::nullopt);
        });
    }
}

void LuauLanguageServer::onCloseDocument(const lsp::DocumentUri &uri) {
    invokeOnServer([&] {
        const auto moduleName = getModuleName(uri);
        m_managedFiles.erase(moduleName);
        invalidateDocument(moduleName);
        publishDiagnostics(getUri(moduleName), {});
    });
}

void LuauLanguageServer::onUpdateDocument(const lsp::DocumentUri &uri,
                                          QTextDocument *document) {
    onOpenDocument(uri, document);
}

void LuauLanguageServer::updateDocument(const lsp::DocumentUri &uri,
                                        QString source,
                                        std::optional<quint64> revision) {
    const auto name = getModuleName(uri);
    auto [found, inserted] = m_managedFiles.try_emplace(name);
    auto &document = found->second;
    document.revision = revision;
    if (!inserted && document.text.text == source) {
        return;
    }
    document.text = TextSnapshot(std::move(source));
    document.completion.reset();
    invalidateDocument(name);
}

void LuauLanguageServer::invalidateDocument(const Luau::ModuleName &name) {
    std::vector<Luau::ModuleName> dirty;
    m_frontend.markDirty(name, &dirty);
    if (const auto changed = m_managedFiles.find(name);
        changed != m_managedFiles.end()) {
        changed->second.dirtyDependents.insert(dirty.cbegin(), dirty.cend());
    }
    for (const auto &dependent : dirty) {
        if (dependent != name) {
            const auto managed = m_managedFiles.find(dependent);
            if (managed != m_managedFiles.end()) {
                managed->second.completion.reset();
            }
        }
    }
}

void LuauLanguageServer::scheduleAnalysis(const lsp::DocumentUri &uri) {
    const auto managed = m_managedFiles.find(getModuleName(uri));
    if (managed == m_managedFiles.end() ||
        managed->second.analysisTicket != 0) {
        return;
    }
    const auto ticket = m_analysisRequests.advance();
    managed->second.analysisTicket = ticket;
    QTimer::singleShot(60, this, [this, uri, ticket] {
        const auto found = m_managedFiles.find(getModuleName(uri));
        if (found == m_managedFiles.end() ||
            found->second.analysisTicket != ticket) {
            return;
        }
        found->second.analysisTicket = 0;
        const auto token = std::make_shared<Luau::FrontendCancellationToken>();
        {
            const QMutexLocker lock(&m_pendingDocumentsMutex);
            m_activeAnalysis = token;
        }
        publishAnalysis(uri, found->second.revision, token);
        {
            const QMutexLocker lock(&m_pendingDocumentsMutex);
            m_activeAnalysis.reset();
        }
        if (token->requested()) {
            scheduleAnalysis(uri);
        }
    });
}

void LuauLanguageServer::interruptAnalysis() {
    const QMutexLocker lock(&m_pendingDocumentsMutex);
    if (m_activeAnalysis) {
        m_activeAnalysis->cancel();
    }
}

void LuauLanguageServer::publishAnalysis(const lsp::DocumentUri &uri,
                                         std::optional<quint64> revision,
                                         const LSPCancellationToken &token) {
    documentDiagnostics(getModuleName(uri), token);
    if (revision && uri.isLocalFile() && !(token && token->requested())) {
        const auto tokens = semanticTokens({uri}, token);
        if (!(token && token->requested())) {
            Q_EMIT sigOnDocumentAnalyzed(uri, *revision, tokens);
        }
    }
}

void LuauLanguageServer::postDocumentAnalysis(const lsp::DocumentUri &uri,
                                              QString source,
                                              std::optional<quint64> revision) {
    const QMutexLocker lock(&m_pendingDocumentsMutex);
    auto found = m_pendingDocuments.find(uri);
    if (found != m_pendingDocuments.end()) {
        found->source = std::move(source);
        found->revision = revision;
        return;
    }
    const auto ticket = m_pendingRequests.advance();
    m_pendingDocuments.insert(uri, {ticket, std::move(source), revision});
    QMetaObject::invokeMethod(
        this,
        [this, uri, ticket] {
            PendingDocument pending;
            {
                const QMutexLocker lock(&m_pendingDocumentsMutex);
                auto found = m_pendingDocuments.find(uri);
                if (found == m_pendingDocuments.end() ||
                    found->ticket != ticket) {
                    return;
                }
                pending = std::move(found.value());
                m_pendingDocuments.erase(found);
            }
            updateDocument(uri, std::move(pending.source), pending.revision);
            scheduleAnalysis(uri);
        },
        Qt::QueuedConnection);
}

void LuauLanguageServer::postCloseDocument(const lsp::DocumentUri &uri) {
    const QMutexLocker lock(&m_pendingDocumentsMutex);
    m_pendingDocuments.remove(uri);
    QMetaObject::invokeMethod(
        this, [this, uri] { onCloseDocument(uri); }, Qt::QueuedConnection);
}

void LuauLanguageServer::postProjectRoot(const QString &root) {
    QMetaObject::invokeMethod(
        this, [this, root] { setProjectRoot(root); }, Qt::QueuedConnection);
}

QVector<lsp::CompletionItem>
LuauLanguageServer::completion(const lsp::CompletionParams &params,
                               const LSPCancellationToken &cancellationToken) {
    if (QThread::currentThread() != thread()) {
        return invokeOnServer(
            [&] { return completion(params, cancellationToken); });
    }
    if (params.context &&
        params.context->triggerCharacter == QStringLiteral("\n")) {
        return {};
    }

    const auto moduleName = getModuleName(params.textDocument);
    const auto document = m_managedFiles.find(moduleName);
    if (document == m_managedFiles.end()) {
        return {};
    }

    const auto &text = document->second.text;
    auto &cached = document->second.completion;
    if (cached && cached->position.line == params.position.line &&
        cached->position.character == params.position.character) {
        return cached->items;
    }

    std::unordered_set<std::string> tags;

    auto stringCompletionCB = [&](const std::string &tag,
                                  std::optional<const Luau::ExternType *> ctx,
                                  std::optional<std::string> contents)
        -> std::optional<Luau::AutocompleteEntryMap> {
        tags.insert(tag);
        return std::nullopt;
    };

    const auto cursor = text.luauPosition(params.position);
    if (!cursor) {
        return {};
    }
    const auto position = *cursor;
    const auto afterCursor = text.line(params.position.line)
                                 .sliced(params.position.character)
                                 .trimmed();
    const bool hasCallArguments = afterCursor.startsWith(QLatin1Char('('));

    Luau::FragmentAutocompleteStatusResult fragmentStatusResult;
    Luau::AutocompleteResult result;
    bool fragmentWasSuccessful = false;

    if (m_frontend.allModuleDependenciesValid(moduleName) &&
        m_frontend.isDirty(moduleName)) {
        Luau::FrontendOptions frontendOptions;
        frontendOptions.retainFullTypeGraphs = true;
        frontendOptions.forAutocomplete = false;
        frontendOptions.cancellationToken = cancellationToken;

        // Get parse information for this script
        m_frontend.parse(moduleName);
        const auto sourceModule = m_frontend.getSourceModule(moduleName);
        if (!sourceModule) {
            return {};
        }

        const auto newSrc = text.text.toStdString();
        Luau::ParseResult fragmentParseResult;
        fragmentParseResult.root = sourceModule->root;
        fragmentParseResult.commentLocations = sourceModule->commentLocations;
        fragmentParseResult.hotcomments = sourceModule->hotcomments;
        Luau::FragmentContext fragmentContext = {
            newSrc,
            fragmentParseResult,
            frontendOptions,
        };

        // It is important to keep the fragmentResult in scope for the whole
        // completion step Otherwise the incremental module may de-allocate
        // leading to a use-after-free when accessing the result ancestry
        {
            // Fragment checking installs and erases a temporary require trace
            // under the same name as the full document.
            auto &traces = m_frontend.requireTrace;
            auto documentTrace = traces.extract(moduleName);
            const auto restoreTrace = qScopeGuard([&] {
                if (!documentTrace.empty()) {
                    traces.insert(std::move(documentTrace));
                }
            });
            fragmentStatusResult = Luau::tryFragmentAutocomplete(
                m_frontend, moduleName, position, fragmentContext,
                stringCompletionCB);
        }
        if (cancellationToken && cancellationToken->requested()) {
            return {};
        }
        if (fragmentStatusResult.status ==
            Luau::FragmentAutocompleteStatus::Success) {
            // Result is nullopt if there are no suggestions (i.e. comments)
            if (!fragmentStatusResult.result) {
                return {};
            }

            if (fragmentStatusResult.result->incrementalModule &&
                !fragmentStatusResult.result->acResults.entryMap.empty()) {
                result = std::move(fragmentStatusResult.result->acResults);
                fragmentWasSuccessful = true;
            }
        }
    }

    if (!fragmentWasSuccessful) {
        // We must perform check before autocompletion
        checkStrict(moduleName, cancellationToken);

        if (cancellationToken && cancellationToken->requested()) {
            return {};
        }

        result = Luau::autocomplete(m_frontend, moduleName, position,
                                    stringCompletionCB);
    }

    const bool memberTrigger =
        params.context &&
        (params.context->triggerCharacter == QLatin1String(".") ||
         params.context->triggerCharacter == QLatin1String(":"));
    if (memberTrigger && result.entryMap.empty() &&
        !(cancellationToken && cancellationToken->requested())) {
        // The parsed snapshot can outlive an interrupted background check.
        // Retry with a fresh type graph before presenting an empty member list.
        m_frontend.markDirty(moduleName);
        checkStrict(moduleName, cancellationToken);
        if (cancellationToken && cancellationToken->requested()) {
            return {};
        }
        result = Luau::autocomplete(m_frontend, moduleName, position,
                                    stringCompletionCB);
    }

    QVector<lsp::CompletionItem> items;
    items.reserve(result.entryMap.size());
    bool hasRequirePaths = false;
    const auto localModule =
        fragmentWasSuccessful ? fragmentStatusResult.result->incrementalModule
                              : getModule(moduleName);
    LuauLsp::TypeDisplayOptions displayOptions;
    configureTypeDisplay(displayOptions);

    for (auto &[name, entry] : result.entryMap) {
        if (cancellationToken && cancellationToken->requested()) {
            return {};
        }
        lsp::CompletionItem item;
        auto uname = QString::fromStdString(name);
        item.label = uname;

        // Remove the trailing slash in `../` and `./` as it prevents
        // completion from triggering
        if (entry.kind == Luau::AutocompleteEntryKind::RequirePath) {
            hasRequirePaths = true;
            if (name == "../") {
                item.label = QLatin1String("..");
            } else if (name == "./") {
                item.label = QLatin1String(".");
            }
        }

        if (auto documentationString = getDocumentationForAutocompleteEntry(
                name, entry, result.ancestry, localModule, position)) {
            item.documentation = {lsp::MarkupKind::Markdown,
                                  documentationString.value()};
        }

        item.deprecated = deprecated(entry, item.documentation);

        item.kind = entryKind(item.label, entry);
        item.sortText = QString::fromLatin1(
            sortText(m_frontend, item.label, item, entry, tags));

        if (entry.kind == Luau::AutocompleteEntryKind::GeneratedFunction) {
            if (entry.type) {
                if (auto ftv = Luau::get<Luau::FunctionType>(
                        Luau::follow(*entry.type))) {
                    Luau::ScopePtr scope;
                    if (localModule) {
                        scope =
                            Luau::findScopeAtPosition(*localModule, position);
                    }
                    item.insertText = buildGeneratedFunctionSnippet(
                        ftv, scope,
                        // anonymousAutofilledFunction.addTypeAnnotations
                        true,
                        // anonymousAutofilledFunction.addTabstopForParameters
                        true);
                    item.insertTextFormat = lsp::InsertTextFormat::Snippet;
                } else {
                    const auto &en = entry.insertText;
                    if (en) {
                        item.insertText =
                            QString::fromStdString(entry.insertText.value());
                    }
                }
            } else {
                const auto &en = entry.insertText;
                if (en) {
                    item.insertText =
                        QString::fromStdString(entry.insertText.value());
                }
            }
        }

        if (entry.kind == Luau::AutocompleteEntryKind::RequirePath &&
            entry.insertText) {
            const auto *containingString =
                result.ancestry.empty()
                    ? nullptr
                    : result.ancestry.back()->as<Luau::AstExprConstantString>();
            if (!containingString) {
                continue;
            }
            auto insertText = QString::fromStdString(*entry.insertText);
            if (insertText.endsWith(QLatin1Char('/'))) {
                insertText.chop(1);
            }
            const auto &range = containingString->location;
            item.textEdit = lsp::TextEdit{
                {text.lspPosition({range.begin.line, range.begin.column + 1}),
                 text.lspPosition({range.end.line, range.end.column - 1})},
                insertText};
        }

        if (entry.kind == Luau::AutocompleteEntryKind::Property &&
            !result.ancestry.empty()) {
            const auto *index =
                result.ancestry.back()->as<Luau::AstExprIndexName>();
            const bool identifier = isIdentifier(name);
            const bool call =
                hasCallArguments ||
                entry.parens != Luau::ParenthesesRecommendation::None;
            const bool useColon =
                index && index->op == '.' && call &&
                (entry.replaceDotWithColon ||
                 (entry.type && LuauLsp::isMethod(*entry.type)));
            if (index && (!identifier || useColon)) {
                entry.indexedWithSelf = identifier && useColon;
                const auto start = text.lspPosition(index->opPosition);
                const lsp::Range opRange{start,
                                         {start.line, start.character + 1}};
                if (!identifier) {
                    item.textEdit = lsp::TextEdit{
                        {text.lspPosition(index->indexLocation.begin),
                         text.lspPosition(index->indexLocation.end)},
                        QLatin1String("[\"") + uname + QLatin1String("\"]")};
                    item.additionalTextEdits.push_back({opRange, {}});
                } else {
                    item.additionalTextEdits.push_back(
                        {opRange, QStringLiteral(":")});
                }
            }
        }

        // If autocompleting in a string and the autocompleting text
        // contains a '/' character, then it won't replace correctly due to
        // word boundaries Apply a complete text edit instead
        if (name.find('/') != std::string::npos &&
            result.context == Luau::AutocompleteContext::String &&
            entry.kind != Luau::AutocompleteEntryKind::RequirePath) {
            auto lastAst = result.ancestry.back();
            if (auto str = lastAst->as<Luau::AstExprConstantString>()) {
                lsp::TextEdit textEdit;
                textEdit.newText = uname;
                // Range is inside the quotes
                textEdit.range = {
                    text.lspPosition(
                        Luau::Position{str->location.begin.line,
                                       str->location.begin.column + 1}),
                    text.lspPosition(Luau::Position{
                        str->location.end.line, str->location.end.column - 1})};
                item.textEdit = textEdit;
            }
        }

        QString callSnippet;
        if (!hasCallArguments) {
            if (entry.parens == Luau::ParenthesesRecommendation::CursorAfter) {
                callSnippet = QStringLiteral("()$0");
            } else if (entry.parens ==
                       Luau::ParenthesesRecommendation::CursorInside) {
                callSnippet = QStringLiteral("($0)");
            }
        }

        if (entry.type.has_value()) {
            auto id = Luau::follow(entry.type.value());
            item.detail = QString::fromStdString(
                LuauLsp::displayType(id, displayOptions));

            // Try to infer more type info about the entry to provide better
            // suggestion info
            if (auto ftv = Luau::get<Luau::FunctionType>(id);
                ftv &&
                entry.kind != Luau::AutocompleteEntryKind::GeneratedFunction &&
                entry.kind != Luau::AutocompleteEntryKind::Type) {
                // Compute label details and more detailed parentheses
                // snippet
                auto [detail, parenthesesSnippet] =
                    computeLabelDetailsForFunction(entry, ftv, displayOptions);
                item.labelDetails = {detail};

                if (!callSnippet.isEmpty()) {
                    callSnippet = parenthesesSnippet + QLatin1String("$0");
                }
            }
        }

        if (!callSnippet.isEmpty()) {
            if (item.textEdit) {
                item.textEdit->newText += callSnippet;
            } else {
                item.insertText = uname + callSnippet;
            }
            item.insertTextFormat = lsp::InsertTextFormat::Snippet;
        }
        items.append(std::move(item));
    }

    std::sort(items.begin(), items.end(),
              [](const auto &left, const auto &right) {
                  return left.sortText == right.sortText
                             ? left.label < right.label
                             : left.sortText < right.sortText;
              });
    // Require candidates depend on the filesystem as well as the snapshot.
    if (!hasRequirePaths && !items.isEmpty() &&
        !(cancellationToken && cancellationToken->requested())) {
        cached = CompletionSnapshot{params.position, items};
    }
    return items;
}

// Converts a FTV and function call to a nice string
// In the format "function NAME(args): ret"
struct ToStringNamedFunctionOpts {
    bool hideTableKind = false;
    bool multiline = false;
    bool hideSelf = false;
    std::function<std::optional<std::string>(Luau::TypeId)> typeNameOverride;
};

using NameOrExpr = std::variant<std::string, Luau::AstExpr *>;

static QString
toStringNamedFunction(const Luau::ModulePtr &module,
                      const Luau::FunctionType *ftv,
                      const NameOrExpr nameOrFuncExpr,
                      std::optional<Luau::ScopePtr> scope = std::nullopt,
                      const ToStringNamedFunctionOpts &stringOpts = {}) {
    LuauLsp::TypeDisplayOptions opts;
    opts.functionTypeArguments = true;
    opts.hideNamedFunctionTypeParameters = false;
    opts.hideTableKind = stringOpts.hideTableKind;
    opts.useLineBreaks = stringOpts.multiline;
    opts.hideFunctionSelfArgument = stringOpts.hideSelf;
    opts.typeNameOverride = stringOpts.typeNameOverride;
    if (scope) {
        opts.scope = *scope;
    }

    auto functionString =
        QString::fromStdString(LuauLsp::displayNamedFunction("", *ftv, opts));

    // HACK: remove all instances of "_: " from the function string
    // They don't look great, maybe we should upstream this as an option?
    functionString.replace(QLatin1String("_: "), QLatin1String());

    // If a name has already been provided, just use that
    if (auto name = std::get_if<std::string>(&nameOrFuncExpr)) {
        return QLatin1String("function ") + QString::fromStdString(*name) +
               functionString;
    }
    auto funcExprPtr = std::get_if<Luau::AstExpr *>(&nameOrFuncExpr);

    if (!funcExprPtr) {
        return QLatin1String("function") + functionString;
    }

    auto funcExpr = *funcExprPtr;

    // See if it's just in the form `func(args)`
    if (auto local = funcExpr->as<Luau::AstExprLocal>()) {
        return QLatin1String("function ") + local->local->name.value +
               functionString;
    } else if (auto global = funcExpr->as<Luau::AstExprGlobal>()) {
        return QLatin1String("function ") + global->name.value + functionString;
    } else if (funcExpr->as<Luau::AstExprGroup>() ||
               funcExpr->as<Luau::AstExprFunction>()) {
        // In the form (expr)(args), which implies that it's probably a IIFE
        return QLatin1String("function") + functionString;
    }

    // See if the name belongs to a ClassType
    Luau::TypeId *parentIt = nullptr;
    QString methodName;
    QString baseName;

    if (auto indexName = funcExpr->as<Luau::AstExprIndexName>()) {
        parentIt = module->astTypes.find(indexName->expr);
        methodName = QString(1, indexName->op) + indexName->index.value;
        // If we are calling this as a method ':', we should implicitly hide
        // self, and recompute the functionString
        opts.hideFunctionSelfArgument =
            stringOpts.hideSelf || indexName->op == ':';
        functionString = QString::fromStdString(
            LuauLsp::displayNamedFunction("", *ftv, opts));
        functionString.replace(QLatin1String("_: "), QLatin1String());
        // We can try and give a temporary base name from what we can infer
        // by the index, and then attempt to improve it with proper
        // information
        baseName =
            QString::fromStdString(Luau::toString(indexName->expr)).trimmed();
    } else if (auto indexExpr = funcExpr->as<Luau::AstExprIndexExpr>()) {
        parentIt = module->astTypes.find(indexExpr->expr);
        methodName = '[' +
                     QString::fromStdString(Luau::toString(indexExpr->index)) +
                     ']';
        // We can try and give a temporary base name from what we can infer
        // by the index, and then attempt to improve it with proper
        // information
        baseName =
            QString::fromStdString(Luau::toString(indexExpr->expr)).trimmed();
    }

    if (!parentIt) {
        return (methodName.isEmpty() ? QLatin1String("function")
                                     : QLatin1String("function ")) +
               methodName + functionString;
    }
    if (auto name = opts.typeNameOverride ? opts.typeNameOverride(*parentIt)
                                          : std::nullopt) {
        baseName = QString::fromStdString(*name);
        // A callable namespace's type is typeof(value); qualify its functions
        // with the public value path rather than the type expression.
        if (baseName.startsWith(QLatin1String("typeof(")) &&
            baseName.endsWith(')')) {
            baseName = baseName.mid(7, baseName.size() - 8);
        }
    } else if (auto name = getTypeName(*parentIt)) {
        baseName = *name;
    }
    return QLatin1String("function ") + baseName + methodName + functionString;
}

static std::optional<Luau::TypeId> findCallMetamethod(Luau::TypeId type) {
    type = Luau::follow(type);

    std::optional<Luau::TypeId> metatable;
    if (const auto mtType = Luau::get<Luau::MetatableType>(type)) {
        metatable = mtType->metatable;
    } else if (const auto classType = Luau::get<Luau::ExternType>(type)) {
        metatable = classType->metatable;
    }

    if (!metatable) {
        return std::nullopt;
    }

    auto unwrapped = Luau::follow(*metatable);
    if (auto prop = LuauLsp::lookupProp(unwrapped, "__call");
        prop.size() == 1 && prop[0].property.readTy) {
        return prop[0].property.readTy;
    }

    return std::nullopt;
}

std::optional<lsp::SignatureHelp> LuauLanguageServer::signatureHelp(
    const lsp::SignatureHelpParams &params,
    const LSPCancellationToken &cancellationToken) {
    if (QThread::currentThread() != thread()) {
        return invokeOnServer(
            [&] { return signatureHelp(params, cancellationToken); });
    }
    auto moduleName = getModuleName(params.textDocument);
    auto textDocument = managedText(moduleName);
    if (!textDocument) {
        return std::nullopt;
    }
    const auto cursor = textDocument->luauPosition(params.position);
    if (!cursor) {
        return std::nullopt;
    }
    const auto position = *cursor;

    m_frontend.parse(moduleName);
    auto sourceModule = m_frontend.getSourceModule(moduleName);
    if (!sourceModule) {
        return std::nullopt;
    }
    const auto findCall =
        [&](const Luau::SourceModule &source) -> Luau::AstExprCall * {
        const auto ancestry = Luau::findAstAncestryOfPosition(source, position);

        for (auto it = ancestry.crbegin(); it != ancestry.crend(); ++it) {
            if ((*it)->is<Luau::AstExprFunction>()) {
                break;
            }
            auto *call = (*it)->as<Luau::AstExprCall>();
            if (!call || !call->argLocation.containsClosed(position)) {
                continue;
            }
            if (position == call->argLocation.end &&
                (call->args.size == 0 ||
                 call->args.data[call->args.size - 1]->location.end <
                     position)) {
                const auto line = textDocument->line(position.line).toUtf8();
                // AST ancestry includes the end of the last call at EOF. A
                // closed inner call must yield to its enclosing call, or
                // dismiss the tip. An incomplete outer call ending in inner()
                // still owns its tip.
                if (position.column > 0 && position.column <= line.size() &&
                    line.at(position.column - 1) == ')') {
                    continue;
                }
            }
            return call;
        }

        return nullptr;
    };
    if (!findCall(*sourceModule)) {
        return std::nullopt;
    }

    checkStrict(moduleName, cancellationToken);
    if (cancellationToken && cancellationToken->requested()) {
        return std::nullopt;
    }
    const auto module = getModule(moduleName);
    if (!module) {
        return std::nullopt;
    }
    const auto scope = Luau::findScopeAtPosition(*module, position);
    if (!scope) {
        return std::nullopt;
    }

    sourceModule = m_frontend.getSourceModule(moduleName);
    auto *candidate = sourceModule ? findCall(*sourceModule) : nullptr;
    if (!candidate) {
        return std::nullopt;
    }

    // FIXME: should not be necessary if the `ty` has the doc symbol
    // attached to it
    auto documentationSymbol = Luau::getDocumentationSymbolAtPosition(
        *sourceModule, *module,
        {candidate->func->location.end.line,
         candidate->func->location.end.column - 1});
    size_t activeParameter = 0;

    // Use the position to determine which parameter is active
    for (auto param : candidate->args) {
        if (param->location.containsClosed(position) ||
            param->location.begin > position) {
            break;
        }
        activeParameter++;
    }
    if (activeParameter > std::numeric_limits<uint>::max()) {
        return std::nullopt;
    }
    auto it = module->astTypes.find(candidate->func);
    if (!it) {
        return std::nullopt;
    }
    const auto followedId = Luau::follow(*it);
    const auto metamethod = findCallMetamethod(followedId);
    const bool hasImplicitSelf = candidate->self || metamethod.has_value();

    // Construct a type pack from the current list of arguments for overload
    // matching
    Luau::TypeArena typeArena;
    std::vector<Luau::TypeId> argumentTys;
    if (metamethod) {
        argumentTys.push_back(followedId);
    } else if (candidate->self) {
        if (auto index = candidate->func->as<Luau::AstExprIndexName>()) {
            if (auto selfType = module->astTypes.find(index->expr)) {
                argumentTys.push_back(Luau::follow(*selfType));
            }
        }
    }
    for (auto &&arg : candidate->args) {
        if (auto ty = module->astTypes.find(arg)) {
            argumentTys.push_back(Luau::follow(*ty));
        }
    }
    Luau::TypePackId subTp = typeArena.addTypePack(argumentTys);

    ToStringNamedFunctionOpts opts;
    opts.hideTableKind = false;
    opts.hideSelf = hasImplicitSelf;
    LuauLsp::TypeDisplayOptions displayOptions;
    configureTypeDisplay(displayOptions);
    opts.typeNameOverride = displayOptions.typeNameOverride;

    std::optional<uint> activeSignature = std::nullopt;
    std::vector<lsp::SignatureInformation> signatures{};

    auto addSignature = [&](const Luau::TypeId &ty,
                            const Luau::FunctionType *ftv,
                            bool isOverloaded = false) {
        // Luau's formatter only hides the first argument when hasSelf is set.
        std::optional<Luau::FunctionType> callable;
        if (hasImplicitSelf && !ftv->hasSelf) {
            callable = *ftv;
            callable->hasSelf = true;
        }
        auto label = toStringNamedFunction(module, callable ? &*callable : ftv,
                                           candidate->func, scope, opts);
        lsp::MarkupContent documentation{lsp::MarkupKind::Markdown, ""};

        auto baseDocumentationSymbol = documentationSymbol;
        if (baseDocumentationSymbol && isOverloaded) {
            // We need to trim "/overload/" from the base symbol if its been
            // resolved to something
            // FIXME: can be removed once we use docSymbol from `ty`
            if (auto idx = baseDocumentationSymbol->find("/overload/");
                idx != std::string::npos) {
                baseDocumentationSymbol =
                    baseDocumentationSymbol->substr(0, idx);
            }
            baseDocumentationSymbol =
                *baseDocumentationSymbol + "/overload/" + toString(ty);
        }

        if (std::optional<QString> docs;
            baseDocumentationSymbol &&
            (docs = printDocumentation(this->m_documentation,
                                       *baseDocumentationSymbol)) &&
            docs) {
            documentation.value = *docs;
        } else if (ftv->definition && ftv->definition->definitionModuleName) {
            documentation.value = printMoonwaveDocumentation(
                getComments(ftv->definition->definitionModuleName.value(),
                            ftv->definition->definitionLocation));
        }

        // Create each parameter label
        std::vector<lsp::ParameterInformation> parameters{};
        auto it = Luau::begin(ftv->argTypes);
        auto idx = 0;
        auto previousParamPos = label.indexOf(
            '('); // start search at start of parameter list, not earlier

        // Use the same ToStringOptions as toStringNamedFunction so that
        // type names (including module-qualified ones like "second.foo")
        // are resolved identically in both the full label and each
        // parameter search string.
        LuauLsp::TypeDisplayOptions typeStringOpts;
        typeStringOpts.functionTypeArguments = true;
        typeStringOpts.hideNamedFunctionTypeParameters = false;
        typeStringOpts.hideTableKind = opts.hideTableKind;
        typeStringOpts.scope = scope;
        configureTypeDisplay(typeStringOpts);

        for (; it != Luau::end(ftv->argTypes); it++, idx++) {
            if (idx == 0 && hasImplicitSelf) {
                continue;
            }

            // Show parameter documentation
            lsp::MarkupContent parameterDocumentation{lsp::MarkupKind::Markdown,
                                                      ""};
            if (baseDocumentationSymbol) {
                if (auto docs = printDocumentation(this->m_documentation,
                                                   *baseDocumentationSymbol +
                                                       "/param/" +
                                                       std::to_string(idx))) {
                    parameterDocumentation.value = *docs;
                }
            }

            // Compute the label
            // We attempt to search for the position in the string for this
            // label, and if we don't find it, then we give up and just use
            // the string label
            std::variant<QString, std::vector<qsizetype>> paramLabel;
            QString labelString;
            if (idx < ftv->argNames.size() && ftv->argNames[idx] &&
                ftv->argNames[idx]->name != "_") {
                labelString = QString::fromStdString(ftv->argNames[idx]->name) +
                              QLatin1String(": ");
            }
            labelString += LuauLsp::displayType(*it, typeStringOpts);

            auto position = label.indexOf(labelString, previousParamPos);
            if (position != std::string::npos) {
                auto length = labelString.size();
                previousParamPos = position + length;
                paramLabel = std::vector{position, position + length};
            } else {
                paramLabel = labelString;
            }

            parameters.push_back(
                lsp::ParameterInformation{paramLabel, parameterDocumentation});
        }

        // Handle varargs
        if (auto tp = it.tail()) {
            if (auto vtp = Luau::get<Luau::VariadicTypePack>(*tp);
                !vtp || !vtp->hidden) {
                // Show parameter documentation
                lsp::MarkupContent parameterDocumentation{
                    lsp::MarkupKind::Markdown, ""};
                if (baseDocumentationSymbol) {
                    if (auto docs = printDocumentation(
                            this->m_documentation, *baseDocumentationSymbol +
                                                       "/param/" +
                                                       std::to_string(idx))) {
                        parameterDocumentation.value = *docs;
                    }
                }

                // Compute the label
                // We attempt to search for the position in the string for
                // this label, and if we don't find it, then we give up and
                // just use the string label
                std::variant<QString, std::vector<qsizetype>> paramLabel;
                auto labelString = QStringLiteral("...: ");

                if (vtp) {
                    labelString +=
                        LuauLsp::displayType(vtp->ty, typeStringOpts);
                } else {
                    labelString += LuauLsp::displayType(*tp, typeStringOpts);
                }

                auto position = label.indexOf(labelString, previousParamPos);
                if (position >= 0) {
                    auto length = labelString.size();
                    previousParamPos = position + length;
                    paramLabel = std::vector{position, position + length};
                } else {
                    paramLabel = labelString;
                }

                parameters.push_back(lsp::ParameterInformation{
                    paramLabel, parameterDocumentation});
            }
        }

        // If this overload matches, and we haven't yet found a match, mark
        // it as the active signature
        if (!activeSignature &&
            signatures.size() <= std::numeric_limits<uint>::max() &&
            checkOverloadMatch(subTp, *ftv, Luau::NotNull{&*scope}, &typeArena,
                               m_frontend.builtinTypes)) {
            activeSignature = uint(signatures.size());
        }

        signatures.push_back(lsp::SignatureInformation{
            label, documentation, parameters,
            uint(std::min(activeParameter,
                          parameters.empty() ? 0 : parameters.size() - 1))});
    };

    const auto callableType =
        metamethod ? Luau::follow(*metamethod) : followedId;
    if (auto ftv = Luau::get<Luau::FunctionType>(callableType)) {
        addSignature(callableType, ftv);
    } else if (auto intersection =
                   Luau::get<Luau::IntersectionType>(callableType)) {
        for (const auto &part : intersection->parts) {
            const auto overload = Luau::follow(part);
            if (auto candidateFunctionType =
                    Luau::get<Luau::FunctionType>(overload)) {
                addSignature(overload, candidateFunctionType,
                             /* isOverloaded = */ true);
            }
        }
    }

    lsp::SignatureHelp help = lsp::SignatureHelp{
        signatures, activeSignature.value_or(0), uint(activeParameter)};

    return help;
}

struct DocumentationLocation {
    Luau::ModuleName moduleName;
    Luau::Location location;
};

static constexpr auto kDocumentationBreaker = "\n----------\n";

template <typename Request>
static auto postServerRequest(QObject *server, Request request) {
    using Result = decltype(request());
    auto promise = std::make_shared<QPromise<Result>>();
    promise->start();
    const auto future = promise->future();
    QMetaObject::invokeMethod(
        server,
        [request = std::move(request), promise] {
            try {
                promise->addResult(request());
            } catch (const std::exception &error) {
                qWarning("Luau language request failed: %s", error.what());
                promise->addResult(Result{});
            }
            promise->finish();
        },
        Qt::QueuedConnection);
    return future;
}

QFuture<QVector<lsp::CompletionItem>>
LuauLanguageServer::requestCompletion(lsp::CompletionParams params,
                                      LSPCancellationToken token) {
    interruptAnalysis();
    return postServerRequest(this, [this, params = std::move(params), token] {
        if (token && token->requested()) {
            return QVector<lsp::CompletionItem>{};
        }
        return completion(params, token);
    });
}

QFuture<std::optional<lsp::Hover>>
LuauLanguageServer::requestHover(lsp::HoverParams params) {
    interruptAnalysis();
    return postServerRequest(this, [this, params = std::move(params)] {
        return hover(params, nullptr);
    });
}

QFuture<std::optional<lsp::SignatureHelp>>
LuauLanguageServer::requestSignatureHelp(lsp::SignatureHelpParams params) {
    interruptAnalysis();
    return postServerRequest(this, [this, params = std::move(params)] {
        return signatureHelp(params, nullptr);
    });
}

QFuture<lsp::DefinitionResult>
LuauLanguageServer::requestDefinition(lsp::DefinitionParams params,
                                      bool typeDefinition) {
    interruptAnalysis();
    return postServerRequest(
        this, [this, params = std::move(params), typeDefinition] {
            if (typeDefinition) {
                lsp::DefinitionResult result;
                if (const auto location = gotoTypeDefinition(
                        {params.textDocument, params.position}, {})) {
                    result.push_back(*location);
                }
                return result;
            }
            return gotoDefinition(params, {});
        });
}

QFuture<LuauLanguageServer::RenameResult>
LuauLanguageServer::requestRename(RenameParams params) {
    interruptAnalysis();
    return postServerRequest(
        this, [this, params = std::move(params)] { return rename(params); });
}

std::optional<lsp::Hover>
LuauLanguageServer::hover(const lsp::HoverParams &params,
                          const LSPCancellationToken &cancellationToken) {
    if (QThread::currentThread() != thread()) {
        return invokeOnServer([&] { return hover(params, cancellationToken); });
    }
    constexpr auto showTableKinds = true;
    constexpr auto multilineFunctionDefinitions = false;

    auto moduleName = getModuleName(params.textDocument);
    auto textDocument = managedText(moduleName);
    if (!textDocument) {
        return std::nullopt;
    }

    const auto cursor = textDocument->luauPosition(params.position);
    if (!cursor) {
        return std::nullopt;
    }
    const auto position = *cursor;

    // Run the type checker to ensure we are up to date
    checkStrict(moduleName, cancellationToken);

    if (cancellationToken && cancellationToken->requested()) {
        return std::nullopt;
    }

    auto sourceModule = m_frontend.getSourceModule(moduleName);
    auto module = getModule(moduleName);
    if (!sourceModule || !module) {
        return std::nullopt;
    }

    if (Luau::isWithinComment(*sourceModule, position)) {
        return std::nullopt;
    }

    auto exprOrLocal = Luau::findExprOrLocalAtPosition(*sourceModule, position);
    auto node = findNodeOrTypeAtPosition(*sourceModule, position);
    auto scope = Luau::findScopeAtPosition(*module, position);
    if (!node || !scope) {
        return std::nullopt;
    }

    std::optional<std::pair<std::string, Luau::TypeFun>> typeAliasInformation =
        std::nullopt;
    std::optional<Luau::TypeId> type = std::nullopt;
    std::optional<std::string> documentationSymbol =
        getDocumentationSymbolAtPosition(*sourceModule, *module, position);
    std::optional<DocumentationLocation> documentationLocation = std::nullopt;

    if (auto ref = node->as<Luau::AstTypeReference>()) {
        std::string typeName;
        std::optional<Luau::TypeFun> typeFun;
        if (ref->prefix) {
            typeName = std::string(ref->prefix->value) + "." + ref->name.value;
            typeFun =
                scope->lookupImportedType(ref->prefix->value, ref->name.value);
        } else {
            typeName = ref->name.value;
            typeFun = scope->lookupType(ref->name.value);
        }
        if (!typeFun) {
            return std::nullopt;
        }
        typeAliasInformation = std::make_pair(typeName, *typeFun);
        type = typeFun->type;
    } else if (auto alias = node->as<Luau::AstStatTypeAlias>()) {
        auto typeName = alias->name.value;
        auto typeFun = scope->lookupType(typeName);
        if (!typeFun) {
            return std::nullopt;
        }
        typeAliasInformation = std::make_pair(typeName, *typeFun);
        type = typeFun->type;
    } else if (auto typeTable = node->as<Luau::AstTypeTable>()) {
        if (auto tableTy = module->astResolvedTypes.find(typeTable)) {
            type = *tableTy;

            // Check if we are inside one of the properties
            for (auto &prop : typeTable->props) {
                if (prop.location.containsClosed(position)) {
                    auto parentType = Luau::follow(*tableTy);
                    if (auto definitionModuleName =
                            Luau::getDefinitionModuleName(parentType)) {
                        documentationLocation = {definitionModuleName.value(),
                                                 prop.location};
                    }
                    auto resolvedProperty =
                        LuauLsp::lookupProp(parentType, prop.name.value);
                    if (resolvedProperty.size() == 1 &&
                        resolvedProperty[0].property.readTy) {
                        type = resolvedProperty[0].property.readTy;
                    }
                    break;
                }
            }
        }
    } else if (auto astType = node->asType()) {
        if (auto ty = module->astResolvedTypes.find(astType)) {
            type = *ty;
        }
    } else if (auto local = exprOrLocal.getLocal()) {
        type = scope->lookup(local);
        documentationLocation = {moduleName, local->location};
    } else if (auto expr = exprOrLocal.getExpr()) {
        // Special case, we want to check if there is a parent in the
        // ancestry, and if it is an AstTable If so, and we are hovering
        // over a prop, we want to give type info for the assigned
        // expression to the prop rather than just "string"
        auto ancestry =
            Luau::findAstAncestryOfPosition(*sourceModule, position);
        if (ancestry.size() >= 2 &&
            ancestry.at(ancestry.size() - 2)->is<Luau::AstExprTable>()) {
            auto parent =
                ancestry.at(ancestry.size() - 2)->as<Luau::AstExprTable>();
            for (const auto &[kind, key, value] : parent->items) {
                if (key && key->location.contains(position)) {
                    // Return type type of the value
                    if (auto it = module->astTypes.find(value)) {
                        type = *it;
                    }
                    break;
                }
            }
        }

        // Handle table properties (so that we can get documentation info)
        if (auto index = expr->as<Luau::AstExprIndexName>()) {
            if (auto parentIt = module->astTypes.find(index->expr)) {
                auto parentType = Luau::follow(*parentIt);
                auto indexName = index->index.value;
                if (auto propInformation =
                        LuauLsp::lookupProp(parentType, indexName);
                    !propInformation.empty()) {
                    auto [baseTy, prop] = propInformation[0];
                    if (propInformation.size() == 1 && prop.readTy) {
                        type = prop.readTy;
                    }
                    if (auto definitionModuleName =
                            Luau::getDefinitionModuleName(baseTy)) {
                        if (prop.location) {
                            documentationLocation = {
                                definitionModuleName.value(),
                                prop.location.value()};
                        } else if (prop.typeLocation) {
                            documentationLocation = {
                                definitionModuleName.value(),
                                prop.typeLocation.value()};
                        }
                    }
                }
            }
        }

        // Handle local variables separately to retrieve documentation
        // location info
        if (auto local = expr->as<Luau::AstExprLocal>();
            !documentationLocation.has_value() && local && local->local) {
            documentationLocation = {moduleName, local->local->location};
        }

        if (!type) {
            if (auto it = module->astTypes.find(expr)) {
                type = *it;
            } else if (auto global = expr->as<Luau::AstExprGlobal>()) {
                type = scope->lookup(global->name);
            } else if (auto local = expr->as<Luau::AstExprLocal>()) {
                type = scope->lookup(local->local);
            }
        }
    }

    if (!type) {
        return std::nullopt;
    }
    type = Luau::follow(*type);

    if (!documentationSymbol) {
        documentationSymbol = type.value()->documentationSymbol;
    }

    LuauLsp::TypeDisplayOptions opts;
    opts.exhaustive = true;
    opts.useLineBreaks = true;
    opts.functionTypeArguments = true;
    opts.hideNamedFunctionTypeParameters = false;
    opts.hideTableKind = false;
    opts.scope = scope;
    configureTypeDisplay(opts);
    auto typeString = QString::fromStdString(LuauLsp::displayType(*type, opts));

    const auto *local = exprOrLocal.getLocal();
    if (const auto *localExpr = node->as<Luau::AstExprLocal>();
        !local && localExpr) {
        local = localExpr->local;
    }

    // If we have a function and its corresponding name
    if (typeAliasInformation) {
        auto [typeName, typeFun] = typeAliasInformation.value();
        typeString =
            codeBlock("luau", "type " + toStringTypeFun(typeName, typeFun) +
                                  " = " + typeString);
    } else if (auto ftv = Luau::get<Luau::FunctionType>(*type)) {
        NameOrExpr name = "";
        if (auto localName = exprOrLocal.getName()) {
            name = localName->value;
        } else if (auto expr = exprOrLocal.getExpr()) {
            name = expr;
        }

        ToStringNamedFunctionOpts funcOpts;
        funcOpts.hideTableKind = !showTableKinds;
        funcOpts.multiline = multilineFunctionDefinitions;
        funcOpts.typeNameOverride = opts.typeNameOverride;
        typeString = codeBlock(
            "luau", toStringNamedFunction(module, ftv, name, scope, funcOpts));
    } else if (local) {
        const auto keyword = local->isConst ? QStringLiteral("const ")
                                            : QStringLiteral("local ");
        typeString =
            codeBlock("luau", keyword + local->name.value + ": " + typeString);
    } else if (auto global = node->as<Luau::AstExprGlobal>()) {
        auto builder = QStringLiteral("type ");
        builder += global->name.value;
        builder += " = " + typeString;
        typeString = codeBlock("luau", builder);
    } else if (node->as<Luau::AstExprConstantString>()) {
        typeString = codeBlock("luau", "string");
    } else {
        typeString = codeBlock("luau", typeString);
    }

    if (std::optional<QString> docs;
        documentationSymbol &&
        (docs =
             printDocumentation(this->m_documentation, *documentationSymbol)) &&
        docs && !docs->isEmpty()) {
        typeString += kDocumentationBreaker;
        typeString += *docs;
    } else if (auto documentation = getDocumentationForType(*type);
               documentation && !documentation->isEmpty()) {
        typeString += kDocumentationBreaker;
        typeString += *documentation;
    } else if (auto documentation =
                   getDocumentationForAstNode(moduleName, node, scope);
               documentation && !documentation->isEmpty()) {
        typeString += kDocumentationBreaker;
        typeString += *documentation;
    } else if (documentationLocation) {
        if (auto text = printMoonwaveDocumentation(
                getComments(documentationLocation->moduleName,
                            documentationLocation->location));
            !text.isEmpty()) {
            typeString += kDocumentationBreaker;
            typeString += text;
        }
    }

    return lsp::Hover{{lsp::MarkupKind::Markdown, typeString}};
}

static void
fillBuiltinGlobals(std::unordered_map<Luau::AstName, Luau::TypeId> &builtins,
                   const Luau::AstNameTable &names, const Luau::ScopePtr &env) {
    Luau::ScopePtr current = env;
    while (true) {
        for (auto &[global, binding] : current->bindings) {
            Luau::AstName name = names.get(global.c_str());
            if (name.value) {
                builtins.insert_or_assign(name, binding.typeId);
            }
        }

        if (current->parent) {
            current = current->parent;
        } else {
            break;
        }
    }
}

static QVector<SemanticToken>
getSemanticTokens(const Luau::Frontend &frontend, const Luau::ModulePtr &module,
                  const Luau::SourceModule *sourceModule) {
    std::unordered_map<Luau::AstName, Luau::TypeId> builtinGlobals{};
    fillBuiltinGlobals(builtinGlobals, *sourceModule->names,
                       frontend.globals.globalScope);
    SemanticTokensVisitor visitor{module, builtinGlobals};
    visitor.visit(sourceModule->root);
    return visitor.tokens;
}

QVector<SemanticToken> LuauLanguageServer::semanticTokens(
    const lsp::SemanticTokensParams &params,
    const LSPCancellationToken &cancellationToken) {
    if (QThread::currentThread() != thread()) {
        return invokeOnServer(
            [&] { return semanticTokens(params, cancellationToken); });
    }
    auto moduleName = getModuleName(params.textDocument);
    auto textDocument = managedText(moduleName);
    if (!textDocument) {
        qCritical("No managed text document for \"%s\"", moduleName.c_str());
        return {};
    }

    // Run the type checker to ensure we are up to date
    // The autocomplete checker currently provides the semantic type data.
    checkStrict(moduleName, cancellationToken);

    if (cancellationToken && cancellationToken->requested()) {
        return {};
    }

    auto sourceModule = m_frontend.getSourceModule(moduleName);
    auto module = getModule(moduleName);
    if (!sourceModule || !module) {
        return {};
    }

    return getSemanticTokens(m_frontend, module, sourceModule);
}

struct LocationInformation {
    std::optional<std::string> definitionModuleName;
    std::optional<Luau::Location> location;
    Luau::TypeId ty;
};

static std::optional<Luau::Location> getLocation(Luau::TypeId type) {
    type = follow(type);

    if (auto ftv = Luau::get<Luau::FunctionType>(type)) {
        if (ftv->definition) {
            return ftv->definition->originalNameLocation;
        }
    } else if (auto ttv = Luau::get<Luau::TableType>(type)) {
        return ttv->definitionLocation;
    } else if (auto mtv = Luau::get<Luau::MetatableType>(type)) {
        return getLocation(mtv->table);
    } else if (auto ctv = Luau::get<Luau::ExternType>(type)) {
        return ctv->definitionLocation;
    }

    return std::nullopt;
}

static std::optional<LocationInformation>
findLocationForSymbol(const Luau::ModulePtr &module,
                      const Luau::Position &position,
                      const Luau::Symbol &symbol) {
    auto scope = Luau::findScopeAtPosition(*module, position);
    auto ty = scope->lookup(symbol);
    if (!ty) {
        return std::nullopt;
    }
    ty = Luau::follow(*ty);
    return LocationInformation{Luau::getDefinitionModuleName(*ty),
                               getLocation(*ty), *ty};
}

static std::vector<LocationInformation>
findLocationsForIndex(const Luau::ModulePtr &module, const Luau::AstExpr *base,
                      const Luau::Name &name) {
    auto baseTy = module->astTypes.find(base);
    if (!baseTy) {
        return {};
    }
    auto baseTyFollowed = Luau::follow(*baseTy);

    std::vector<LocationInformation> results;
    for (const auto &[realBaseTy, prop] :
         LuauLsp::lookupProp(baseTyFollowed, name)) {
        auto location = prop.location ? prop.location : prop.typeLocation;
        if (!prop.readTy) {
            continue;
        }

        // Deduplicate by location to avoid returning multiple identical results
        // (e.g., when a union has multiple instantiations of the same generic
        // type)
        bool isDuplicate =
            std::any_of(results.begin(), results.end(),
                        [&](const LocationInformation &existing) {
                            return existing.location == location;
                        });
        if (!isDuplicate) {
            results.push_back(
                LocationInformation{Luau::getDefinitionModuleName(realBaseTy),
                                    location, *prop.readTy});
        }
    }

    return results;
}

static std::vector<LocationInformation>
findLocationsForExpr(const Luau::ModulePtr &module, const Luau::AstExpr *expr,
                     const Luau::Position &position) {
    if (auto local = expr->as<Luau::AstExprLocal>()) {
        if (auto loc = findLocationForSymbol(module, position, local->local)) {
            return {*loc};
        }
    } else if (auto global = expr->as<Luau::AstExprGlobal>()) {
        if (auto loc = findLocationForSymbol(module, position, global->name)) {
            return {*loc};
        }
    } else if (auto indexname = expr->as<Luau::AstExprIndexName>()) {
        return findLocationsForIndex(module, indexname->expr,
                                     indexname->index.value);
    } else if (auto indexexpr = expr->as<Luau::AstExprIndexExpr>()) {
        if (auto string = indexexpr->index->as<Luau::AstExprConstantString>()) {
            return findLocationsForIndex(
                module, indexexpr->expr,
                std::string(string->value.data, string->value.size));
        }
    }

    return {};
}

// Duplicated from Luau/TypeInfer.h, since its static
static std::optional<Luau::AstExpr *>
matchRequire(const Luau::AstExprCall &call) {
    const char *require = "require";

    if (call.args.size != 1) {
        return std::nullopt;
    }

    const Luau::AstExprGlobal *funcAsGlobal =
        call.func->as<Luau::AstExprGlobal>();
    if (!funcAsGlobal || funcAsGlobal->name != require) {
        return std::nullopt;
    }

    return call.args.data[0];
}

static std::optional<Luau::Location>
definitionOrigin(const Luau::SourceModule &source, Luau::Position position) {
    auto exprOrLocal = Luau::findExprOrLocalAtPosition(source, position);
    if (const auto *local = exprOrLocal.getLocal();
        local && local->location.contains(position)) {
        return local->location;
    }
    const auto ancestry = Luau::findAstAncestryOfPosition(
        source, position, /* includeTypes */ true);
    for (auto it = ancestry.rbegin(); it != ancestry.rend(); ++it) {
        const auto *node = *it;
        if (const auto *index = node->as<Luau::AstExprIndexName>();
            index && index->indexLocation.contains(position)) {
            return index->indexLocation;
        }
        if (const auto *reference = node->as<Luau::AstTypeReference>()) {
            if (reference->prefixLocation &&
                reference->prefixLocation->contains(position)) {
                return *reference->prefixLocation;
            }
            if (reference->nameLocation.contains(position)) {
                return reference->nameLocation;
            }
        }
        if (const auto *call = node->as<Luau::AstExprCall>()) {
            const auto argument = matchRequire(*call);
            if (argument && (*argument)->is<Luau::AstExprConstantString>() &&
                (*argument)->location.contains(position)) {
                return (*argument)->location;
            }
        }
        if (const auto *index = node->as<Luau::AstExprIndexExpr>();
            index && index->index->is<Luau::AstExprConstantString>() &&
            index->index->location.contains(position)) {
            return index->index->location;
        }
        if ((node->is<Luau::AstExprLocal>() ||
             node->is<Luau::AstExprGlobal>()) &&
            node->location.contains(position)) {
            return node->location;
        }
    }
    return std::nullopt;
}

QFuture<std::optional<lsp::Range>>
LuauLanguageServer::requestDefinitionLink(lsp::DefinitionParams params) {
    interruptAnalysis();
    return postServerRequest(
        this,
        [this, params = std::move(params)]() -> std::optional<lsp::Range> {
            const auto name = getModuleName(params.textDocument);
            const auto *text = managedText(name);
            const auto position =
                text ? text->luauPosition(params.position) : std::nullopt;
            if (!position) {
                return std::nullopt;
            }
            m_frontend.parse(name);
            if (const auto *source = m_frontend.getSourceModule(name)) {
                if (const auto origin = definitionOrigin(*source, *position)) {
                    const auto range = text->lspRange(*origin);
                    const auto targets = gotoDefinition(params, {});
                    if (std::any_of(targets.cbegin(), targets.cend(),
                                    [](const auto &target) {
                                        return target.uri.isLocalFile();
                                    })) {
                        return range;
                    }
                }
            }
            return std::nullopt;
        });
}

lsp::DefinitionResult LuauLanguageServer::gotoDefinition(
    const lsp::DefinitionParams &params,
    const LSPCancellationToken &cancellationToken) {
    if (QThread::currentThread() != thread()) {
        return invokeOnServer(
            [&] { return gotoDefinition(params, cancellationToken); });
    }
    lsp::DefinitionResult result{};

    auto moduleName = getModuleName(params.textDocument);
    auto textDocument = managedText(moduleName);
    if (!textDocument) {
        qCritical("No managed text document for \"%s\"", moduleName.c_str());
        return {};
    }
    const auto cursor = textDocument->luauPosition(params.position);
    if (!cursor) {
        return {};
    }
    const auto position = *cursor;

    // Run the type checker to ensure we are up to date
    checkStrict(moduleName, cancellationToken);
    if (cancellationToken && cancellationToken->requested()) {
        return {};
    }

    auto sourceModule = m_frontend.getSourceModule(moduleName);
    auto module = getModule(moduleName);
    if (!sourceModule || !module) {
        return result;
    }

    auto *node = findNodeOrTypeAtPosition(*sourceModule, position);
    if (node) {
        if (node->is<Luau::AstExprConstantString>()) {
            const auto ancestry =
                Luau::findAstAncestryOfPosition(*sourceModule, position);
            for (auto it = ancestry.rbegin(); it != ancestry.rend(); ++it) {
                if (const auto *call = (*it)->as<Luau::AstExprCall>()) {
                    const auto argument = matchRequire(*call);
                    if (argument && *argument == node) {
                        const auto required =
                            m_frontend.moduleResolver.resolveModuleInfo(
                                moduleName, *call);
                        if (required && !required->name.empty()) {
                            return {{getUri(required->name), {{0, 0}, {0, 0}}}};
                        }
                    }
                    break;
                }
            }
        }
        if (const auto *reference = node->as<Luau::AstTypeReference>();
            reference && reference->prefixLocal && reference->prefixLocation &&
            reference->prefixLocation->contains(position)) {
            return {{params.textDocument,
                     textDocument->lspRange(reference->prefixLocal->location)}};
        }
    }
    auto exprOrLocal = Luau::findExprOrLocalAtPosition(*sourceModule, position);
    if (const auto *local = exprOrLocal.getLocal()) {
        return {{params.textDocument, textDocument->lspRange(local->location)}};
    }
    if (const auto *expr = exprOrLocal.getExpr()) {
        if (const auto *local = expr->as<Luau::AstExprLocal>()) {
            return {{params.textDocument,
                     textDocument->lspRange(local->local->location)}};
        }
    }

    auto binding =
        Luau::findBindingAtPosition(*module, *sourceModule, position);
    if (binding) {
        // If it points to a global definition (i.e. at pos 0,0), return
        // nothing
        if (binding->location.begin == Luau::Position{0, 0} &&
            binding->location.end == Luau::Position{0, 0}) {
            return result;
        }

        // Follow through the binding reference if it is a function type
        // This is particularly useful for `local X = require(...)` where
        // `X` is a function - we want the actual function definition
        auto ftv = Luau::get<Luau::FunctionType>(Luau::follow(binding->typeId));
        if (ftv && ftv->definition && ftv->definition->definitionModuleName) {
            if (const auto location =
                    moduleLocation(*ftv->definition->definitionModuleName,
                                   ftv->definition->originalNameLocation)) {
                result.emplace_back(*location);
                return result;
            }
        }

        result.emplace_back(lsp::Location{
            params.textDocument, textDocument->lspRange(binding->location)});
        return result;
    }

    if (!node) {
        return result;
    }

    if (auto expr = node->asExpr()) {
        for (const auto &[definitionModuleName, location, _] :
             findLocationsForExpr(module, expr, position)) {
            if (!location) {
                continue;
            }
            if (definitionModuleName) {
                if (const auto target =
                        moduleLocation(*definitionModuleName, *location)) {
                    result.emplace_back(*target);
                }
            } else {
                result.emplace_back(lsp::Location{
                    params.textDocument, textDocument->lspRange(*location)});
            }
        }
    } else if (auto reference = node->as<Luau::AstTypeReference>()) {
        if (const auto target =
                typeReferenceLocation(*reference, *module, position,
                                      params.textDocument, *textDocument)) {
            result.emplace_back(*target);
        }
    }

    // Remove duplicate elements within the result
    // There are at most two candidate locations, so linear duplicate removal
    // is sufficient here.
    auto end = result.end();
    for (auto it = result.begin(); it != end; ++it) {
        end = std::remove(it + 1, end, *it);
    }

    result.erase(end, result.end());

    return result;
}

std::optional<lsp::Location> LuauLanguageServer::gotoTypeDefinition(
    const lsp::TypeDefinitionParams &params,
    const LSPCancellationToken &cancellationToken) {
    if (QThread::currentThread() != thread()) {
        return invokeOnServer(
            [&] { return gotoTypeDefinition(params, cancellationToken); });
    }
    // If its a binding, we should find its assigned type if possible, and
    // then find the definition of that type If its a type, then just find
    // the definintion of that type (i.e. the type alias)

    auto moduleName = getModuleName(params.textDocument);
    auto textDocument = managedText(moduleName);
    if (!textDocument) {
        qCritical("No managed text document for \"%s\"", moduleName.c_str());
        return std::nullopt;
    }
    const auto cursor = textDocument->luauPosition(params.position);
    if (!cursor) {
        return std::nullopt;
    }
    const auto position = *cursor;

    // Run the type checker to ensure we are up to date
    checkStrict(moduleName, cancellationToken);
    if (cancellationToken && cancellationToken->requested()) {
        return {};
    }

    auto sourceModule = m_frontend.getSourceModule(moduleName);
    auto module = getModule(moduleName);
    if (!sourceModule || !module) {
        return std::nullopt;
    }

    auto node = findNodeOrTypeAtPosition(*sourceModule, position);
    if (!node) {
        return std::nullopt;
    }

    auto *type = node->asType();
    if (const auto alias = node->as<Luau::AstStatTypeAlias>()) {
        type = alias->type;
    }
    if (const auto reference =
            type ? type->as<Luau::AstTypeReference>() : nullptr) {
        return typeReferenceLocation(*reference, *module, position,
                                     params.textDocument, *textDocument);
    }
    if (auto expr = node->asExpr()) {
        if (const auto ty = module->astTypes.find(expr)) {
            const auto followedTy = Luau::follow(*ty);
            const auto definitionModuleName =
                Luau::getDefinitionModuleName(followedTy);
            const auto location = getLocation(followedTy);
            if (definitionModuleName && location) {
                return moduleLocation(*definitionModuleName, *location);
            }
        }
    }

    return std::nullopt;
}

QList<LuauLanguageServer::Symbol> LuauLanguageServer::globalSymbols() {
    if (QThread::currentThread() != thread()) {
        return invokeOnServer([&] { return globalSymbols(); });
    }
    if (!m_isReady) {
        return {};
    }

    const auto scope = m_frontend.globals.globalScope;
    LuauLsp::TypeDisplayOptions options;
    options.useLineBreaks = false;
    options.hideTableKind = true;
    options.functionTypeArguments = true;
    options.hideTableAliasExpansions = true;
    options.maxTableLength = 48;
    options.maxTypeLength = 200;
    options.scope = scope;
    configureTypeDisplay(options);
    QSet<Luau::TypeId> ancestors;

    QList<Symbol> symbols;
    symbols.reserve(scope->bindings.size() +
                    scope->exportedTypeBindings.size());
    for (const auto &[name, binding] : scope->bindings) {
        auto symbol = createGlobalSymbol(
            QString::fromUtf8(name.c_str()), binding.typeId,
            lsp::CompletionItemKind::Variable, options, ancestors);
        symbol.item.deprecated = binding.deprecated;
        symbols.append(std::move(symbol));
    }
    for (const auto &[name, type] : scope->exportedTypeBindings) {
        auto symbol = createGlobalSymbol(
            QString::fromStdString(name), type.type,
            lsp::CompletionItemKind::Interface, options, ancestors);
        const QString declaration =
            "type " + toStringTypeFun(name, type) + " = ";
        auto aliasOptions = options;
        aliasOptions.exhaustive = true;
        const auto aliasType = Luau::follow(type.type);
        if (Luau::get<Luau::TableType>(aliasType) ||
            Luau::get<Luau::MetatableType>(aliasType)) {
            symbol.item.detail = declaration + QStringLiteral("{ ... }");
        } else {
            symbol.item.detail =
                declaration + symbolTypeAnnotation(aliasType, aliasOptions);
        }
        aliasOptions.maxTableLength = 1000;
        aliasOptions.maxTypeLength = 2000;
        aliasOptions.hideTableAliasExpansions = false;
        symbol.fullDeclaration =
            declaration + QString::fromStdString(
                              LuauLsp::displayType(aliasType, aliasOptions));
        symbols.append(std::move(symbol));
    }
    return symbols;
}

void LuauLanguageServer::setDevelopmentDefinitions(
    const QStringList &files,
    const WingScriptBind::ScriptSymbolCatalog &symbols) {
    if (QThread::currentThread() != thread()) {
        invokeOnServer([&] { setDevelopmentDefinitions(files, symbols); });
        return;
    }
    if (!m_isReady) {
        return;
    }
    auto &scope = *m_frontend.globals.globalScope;
    if (m_developmentScope) {
        scope.bindings = std::move(m_developmentScope->bindings);
        scope.exportedTypeBindings = std::move(m_developmentScope->types);
        scope.privateTypeBindings = std::move(m_developmentScope->privateTypes);
        for (const auto &file : std::as_const(m_developmentDefinitions)) {
            m_definitionsFileState.erase(file.toStdString());
            publishDiagnostics(QUrl::fromLocalFile(file), {});
        }
        m_developmentDefinitions.clear();
        m_developmentScope.reset();
    }
    if (!files.isEmpty()) {
        m_developmentScope =
            DefinitionScopeSnapshot{scope.bindings, scope.exportedTypeBindings,
                                    scope.privateTypeBindings};
        for (const auto &path : files) {
            const auto filePath = FileUtilities::normalizedPath(path);
            if (!m_pluginDefinitionFiles.contains(filePath)) {
                m_developmentDefinitions.append(filePath);
            }
        }
        Luau::unfreeze(m_frontend.globals.globalTypes);
        loadPluginDefinitions(m_developmentDefinitions);
        Luau::freeze(m_frontend.globals.globalTypes);
    }
    updatePluginSymbols(symbols);
    for (auto &entry : m_managedFiles) {
        entry.second.completion.reset();
        m_frontend.markDirty(entry.first);
    }
    Q_EMIT sigOnSymbolCatalogChanged();
}

void LuauLanguageServer::initialize(const InitializationOptions &options) {
    if (QThread::currentThread() != thread()) {
        invokeOnServer([&] { initialize(options); });
        return;
    }
    if (m_isReady) {
        return;
    }

    m_builtinModuleFiles.clear();
    for (auto it = options.builtinModuleFiles.cbegin();
         it != options.builtinModuleFiles.cend(); ++it) {
        const auto path = FileUtilities::normalizedPath(it.value());
        m_builtinModuleFiles.insert(it.key().toLower(), path);
        m_definitionModuleDirectories.insert(
            FileUtilities::absoluteParentPath(path));
    }
    m_requireOptions.userRoot = options.userModuleRoot;
    m_requireOptions.systemRoot = options.systemModuleRoot;
    m_requireOptions.scriptStoreRoots = options.scriptStoreRoots;
    QSet<QString> names;
    for (auto it = m_builtinModuleFiles.cbegin();
         it != m_builtinModuleFiles.cend(); ++it) {
        names.insert(it.key());
    }
    QStringList builtinModules = names.values();
    builtinModules.sort(Qt::CaseSensitive);
    m_requireResolver = std::make_unique<LuauModuleResolver>(
        m_requireOptions, names, options.readCfgRoots);
    m_requireResolver->setConfigurationRoot(m_projectRoot);
    requireSuggester = LuauModuleResolver::createPathSuggester(
        builtinModules, options.userModuleRoot, options.systemModuleRoot,
        m_requireResolver.get());
    m_symbolCatalogFile =
        FileUtilities::normalizedPath(options.symbolCatalogFile);
    m_symbolDefinitionDirectory =
        FileUtilities::normalizedPath(options.symbolDefinitionDirectory);
    initializeSymbolCatalog();
    updatePluginSymbols(options.pluginSymbols);
    initializeSystemSymbols(options.systemModuleNames);
    m_defaultConfig.mode = options.defaultMode;
    m_readAllowedCfgRoots = options.readCfgRoots;
    m_definitionsFiles.clear();
    QSet<QString> definitionPaths;
    for (auto it = options.definitionsFiles.cbegin();
         it != options.definitionsFiles.cend(); ++it) {
        const auto path = FileUtilities::normalizedPath(it.value());
        definitionPaths.insert(path);
        m_definitionsFiles.insert_or_assign(it.key().toStdString(), path);
    }
    m_pluginDefinitionFiles.clear();
    for (const auto &file : options.pluginDefinitionFiles) {
        const auto path = FileUtilities::normalizedPath(file);
        if (!definitionPaths.contains(path)) {
            definitionPaths.insert(path);
            m_pluginDefinitionFiles.append(path);
        }
    }

    if (!m_appliedFirstTimeConfiguration) {
        m_appliedFirstTimeConfiguration = true;
        registerTypes();
    }

    m_isReady = true;
    Q_EMIT sigOnInitialized();
}

const LuauLanguageServer::TextSnapshot *
LuauLanguageServer::managedText(const Luau::ModuleName &name) const {
    const auto found = m_managedFiles.find(name);
    return found != m_managedFiles.end() ? &found->second.text : nullptr;
}

const LuauLanguageServer::TextSnapshot *
LuauLanguageServer::moduleText(const Luau::ModuleName &name) const {
    if (const auto *text = managedText(name)) {
        return text;
    }
    const auto definition = m_definitionsFileState.find(name);
    return definition != m_definitionsFileState.end() ? &definition->second.text
                                                      : nullptr;
}

std::optional<lsp::Location>
LuauLanguageServer::moduleLocation(const Luau::ModuleName &name,
                                   const Luau::Location &location) {
    if (const auto *text = moduleText(name)) {
        return lsp::Location{getUri(name), text->lspRange(location)};
    }
    if (const auto source = readSource(name)) {
        const TextSnapshot text(QString::fromStdString(source->source));
        return lsp::Location{getUri(name), text.lspRange(location)};
    }
    return std::nullopt;
}

std::optional<lsp::Location> LuauLanguageServer::typeReferenceLocation(
    const Luau::AstTypeReference &reference, const Luau::Module &module,
    Luau::Position position, const lsp::DocumentUri &uri,
    const TextSnapshot &text) {
    const auto scope = Luau::findScopeAtPosition(module, position);
    if (!scope) {
        return std::nullopt;
    }
    if (!reference.prefix) {
        if (const auto location =
                lookupTypeLocation(*scope, reference.name.value)) {
            return lsp::Location{uri, text.lspRange(*location)};
        }
        return std::nullopt;
    }

    const auto name = lookupImportedModule(*scope, reference.prefix->value);
    if (!name) {
        return std::nullopt;
    }
    const auto imported = getModule(*name);
    if (!imported) {
        return std::nullopt;
    }
    const auto found =
        imported->exportedTypeBindings.find(reference.name.value);
    if (found == imported->exportedTypeBindings.end() ||
        !found->second.definitionLocation) {
        return std::nullopt;
    }
    return moduleLocation(*name, *found->second.definitionLocation);
}

std::optional<Luau::SourceCode>
LuauLanguageServer::readSource(const Luau::ModuleName &name) {
    const auto path = QString::fromUtf8(name);
    if (scriptChunkFormat(path) == ScriptChunkFormat::Bytecode) {
        return std::nullopt;
    }
    if (const auto *text = managedText(name)) {
        return Luau::SourceCode{text->text.toStdString(),
                                Luau::SourceCode::Type::Module};
    }
    if (m_renameReadView) {
        const auto canonical = FileUtilities::normalizedPath(path);
        auto &snapshots = m_renameReadView->dependencies;
        auto found = snapshots.constFind(canonical);
        if (found == snapshots.cend()) {
            const auto open =
                m_renameReadView->openSources.constFind(canonical);
            std::optional<QString> source;
            if (open != m_renameReadView->openSources.cend()) {
                source = open.value();
            } else if (const auto file =
                           FileUtilities::readData(canonical, -1)) {
                source = QString::fromUtf8(file.bytes);
            }
            found = snapshots.insert(canonical, std::move(source));
        }
        if (const auto &source = found.value()) {
            return Luau::SourceCode{source->toStdString(),
                                    Luau::SourceCode::Type::Module};
        }
        return std::nullopt;
    }
    const auto data = FileUtilities::readData(path, -1);
    if (!data) {
        qCritical("[LuauLanguageServer] Failed to read source '%s': %s",
                  qPrintable(path), qPrintable(data.message));
        return std::nullopt;
    }
    return Luau::SourceCode{data.bytes.toStdString(),
                            Luau::SourceCode::Type::Module};
}

std::optional<Luau::ModuleInfo>
LuauLanguageServer::resolveModule(const Luau::ModuleInfo *context,
                                  Luau::AstExpr *expr,
                                  const Luau::TypeCheckLimits &limits) {
    if (auto *node = expr->as<Luau::AstExprConstantString>()) {
        std::string_view requiredString(node->value.data, node->value.size);
        return resolveStringRequire(context, requiredString, limits);
    }
    return std::nullopt;
}

std::string LuauLanguageServer::getHumanReadableModuleName(
    const Luau::ModuleName &name) const {
    return name;
}

std::optional<std::string> LuauLanguageServer::getEnvironmentForModule(
    const Luau::ModuleName &name) const {
    return std::nullopt;
}

std::optional<Luau::ModuleInfo>
LuauLanguageServer::resolveStringRequire(const Luau::ModuleInfo *context,
                                         const std::string_view requiredString,
                                         const Luau::TypeCheckLimits &limits) {
    Q_UNUSED(limits);
    if (!context || requiredString.empty()) {
        return std::nullopt;
    }
    const auto result = m_requireResolver->resolve(
        QString::fromStdString(context->name),
        QString::fromUtf8(requiredString.data(),
                          qsizetype(requiredString.size())));
    if (result.kind == LuauModuleResolver::Result::Kind::Builtin) {
        return Luau::ModuleInfo{
            QFileInfo(m_builtinModuleFiles.value(result.path))
                .absoluteFilePath()
                .toStdString()};
    }
    if (result.kind == LuauModuleResolver::Result::Kind::File ||
        result.kind == LuauModuleResolver::Result::Kind::ModuleDirectory) {
        if (scriptChunkFormat(result.path) == ScriptChunkFormat::Bytecode) {
            return std::nullopt;
        }
        return Luau::ModuleInfo{result.path.toStdString()};
    }
    return std::nullopt;
}

Luau::LoadDefinitionFileResult
LuauLanguageServer::loadDefinitionFile(const std::string &packageName,
                                       const std::string &source) {
    auto &globals = m_frontend.globals;
    auto result = m_frontend.loadDefinitionFile(globals, globals.globalScope,
                                                source, packageName,
                                                /* captureComments = */ true);

    if (result.success) {
        m_definitionsFileState.emplace(
            packageName, DefinitionsFileState{
                             TextSnapshot(QString::fromStdString(source)),
                             result.sourceModule, std::move(result.module)});
    }

    return result;
}

const Luau::ModulePtr
LuauLanguageServer::getModule(const Luau::ModuleName &moduleName) const {
    return m_frontend.moduleResolver.getModule(moduleName);
}

bool LuauLanguageServer::isIgnoredFile(
    const Luau::ModuleName &moduleName) const {
    return false;
}

bool LuauLanguageServer::isDefinitionFile(
    const Luau::ModuleName &moduleName) const {
    return m_definitionsFileState.find(moduleName) !=
               m_definitionsFileState.end() ||
           m_definitionsFiles.find(moduleName) != m_definitionsFiles.end();
}

const Luau::Config &
LuauLanguageServer::getConfig(const Luau::ModuleName &name,
                              const Luau::TypeCheckLimits &limits) const {
    const auto modulePath = QString::fromStdString(name);
    auto path = getParentPath(modulePath);
    const QFileInfo moduleInfo(modulePath);
    if (path.isEmpty() && moduleInfo.isAbsolute() &&
        !ScriptRepository::rootForPath(modulePath,
                                       m_requireOptions.scriptStoreRoots)
             .isEmpty()) {
        // Newly opened editor buffers may not have been saved to disk yet.
        path = moduleInfo.absolutePath();
    }
    if (path.isEmpty()) {
        return m_defaultConfig;
    }
    if (endsWith(name, ".d.luau") &&
        m_definitionModuleDirectories.contains(path)) {
        const auto key = QString::fromStdString(name);
        auto found = m_configCache.find(key);
        if (found != m_configCache.end()) {
            return found->second;
        }
        auto config = readConfigRec(path, limits);
        config.parseOptions.allowDeclarationSyntax = true;
        return m_configCache[key] = std::move(config);
    }
    return readConfigRec(path, limits);
}

void LuauLanguageServer::documentDiagnostics(
    const Luau::ModuleName &moduleName, const LSPCancellationToken &token) {
    const auto found = m_managedFiles.find(moduleName);
    if (found == m_managedFiles.end()) {
        return;
    }
    auto markedDirty = std::exchange(found->second.dirtyDependents, {});
    std::vector<Luau::ModuleName> ordered(markedDirty.cbegin(),
                                          markedDirty.cend());
    std::sort(ordered.begin(), ordered.end());

    // Convert the diagnostics report into a series of diagnostics published
    // for each relevant file
    const auto documentUri = getUri(moduleName);
    auto diagnostics =
        documentDiagnostics(lsp::DocumentDiagnosticParams{documentUri}, token);
    if (token && token->requested()) {
        found->second.dirtyDependents.swap(markedDirty);
        return;
    }
    publishDiagnostics(documentUri, diagnostics.items,
                       found->second.revision.value_or(0));

    // Compute diagnostics for reverse dependencies
    for (const auto &moduleName : ordered) {
        auto dirtyUri = getUri(moduleName);
        if (dirtyUri != documentUri &&
            diagnostics.relatedDocuments.find(dirtyUri) ==
                diagnostics.relatedDocuments.end() &&
            !isIgnoredFile(moduleName)) {
            auto dependencyDiags =
                documentDiagnostics(lsp::DocumentDiagnosticParams{dirtyUri},
                                    token, /* allowUnmanagedFiles= */ true);
            if (token && token->requested()) {
                found->second.dirtyDependents.swap(markedDirty);
                return;
            }
            const auto dependent = m_managedFiles.find(moduleName);
            const auto revision = dependent == m_managedFiles.end()
                                      ? 0
                                      : dependent->second.revision.value_or(0);
            publishDiagnostics(dirtyUri, dependencyDiags.items, revision);
        }
    }
}

lsp::DocumentDiagnosticReport LuauLanguageServer::documentDiagnostics(
    const lsp::DocumentDiagnosticParams &params,
    const LSPCancellationToken &cancellationToken, bool allowUnmanagedFiles) {
    if (!m_isReady) {
        return {};
    }

    lsp::DocumentDiagnosticReport report;
    const auto moduleName = getModuleName(params.textDocument);
    const bool managed = managedText(moduleName) != nullptr;
    if ((!managed && !allowUnmanagedFiles) || isDefinitionFile(moduleName)) {
        return report;
    }
    // Keep the active document's type graph for completion, hover and
    // navigation. Unmanaged dependency diagnostics can discard their graphs.
    const auto checked = managed ? checkStrict(moduleName, cancellationToken)
                                 : checkSimple(moduleName, cancellationToken);

    if (cancellationToken && cancellationToken->requested()) {
        return report;
    }

    const auto *source = m_frontend.getSourceModule(moduleName);
    if (!source) {
        return report;
    }

    // The recovered AST can lose imports and produce spurious type errors.
    // Diagnose the syntax first and check types when the document parses.
    if (!source->parseErrors.empty()) {
        for (const auto &error : source->parseErrors) {
            report.items.append(
                createTypeErrorDiagnostic({error.getLocation(), moduleName,
                                           Luau::SyntaxError{error.what()}},
                                          this));
        }
        return report;
    }

    // Report Type Errors
    // Note that type errors can extend to related modules in the require
    // graph - so we report related information here
    for (const auto &error : checked.errors) {
        if (error.moduleName == moduleName) {
            auto diagnostic = createTypeErrorDiagnostic(error, this);
            report.items.emplace_back(diagnostic);
        } else {
            auto uri = getUri(error.moduleName);
            if (isIgnoredFile(error.moduleName)) {
                continue;
            }
            auto diagnostic = createTypeErrorDiagnostic(error, this);
            report.relatedDocuments[uri].items.append(std::move(diagnostic));
        }
    }

    // Report Lint Warnings
    // Lints only apply to the current file
    for (auto &error : checked.lintResult.errors) {
        auto diagnostic = createLintDiagnostic(error);
        diagnostic.severity =
            lsp::DiagnosticSeverity::Error; // Report this as an error
                                            // instead
        report.items.emplace_back(diagnostic);
    }
    for (auto &error : checked.lintResult.warnings) {
        report.items.emplace_back(createLintDiagnostic(error));
    }

    return report;
}

Luau::CheckResult
LuauLanguageServer::checkSimple(const Luau::ModuleName &moduleName,
                                const LSPCancellationToken &cancellationToken) {
    try {
        if (cancellationToken && cancellationToken->requested()) {
            return {};
        }
        // Unmanaged dependents may have been deleted or may have existed only
        // as editor buffers. Frontend::check requires a readable root module.
        m_frontend.parse(moduleName);
        if (!m_frontend.getSourceModule(moduleName)) {
            return {};
        }
        Luau::FrontendOptions options{/* retainFullTypeGraphs: */ false,
                                      /* forAutocomplete: */ false,
                                      /* runLintChecks: */ true};
        options.cancellationToken = cancellationToken;
        return m_frontend.check(moduleName, options);
    } catch (Luau::InternalCompilerError &err) {
        qCritical("[LuauLanguageServer] Internal compiler error in '%s': %s",
                  moduleName.c_str(), err.what());
        return Luau::CheckResult{};
    }
}

Luau::CheckResult
LuauLanguageServer::checkStrict(const Luau::ModuleName &moduleName,
                                const LSPCancellationToken &cancellationToken) {
    // HACK: note that a previous call to `Frontend::check(moduleName, {
    // retainTypeGraphs: false })` and then a call
    // `Frontend::check(moduleName, { retainTypeGraphs: true })` will NOT
    // actually retain the type graph if the module is not marked dirty. We
    // do a manual check and dirty marking to fix this
    auto module = getModule(moduleName);
    if (module && (module->cancelled ||
                   module->internalTypes->types
                       .empty())) { // If we didn't retain type graphs, then the
                                    // internalTypes arena is empty
        m_frontend.markDirty(moduleName);
    }

    Luau::FrontendOptions options{/* retainFullTypeGraphs: */ true,
                                  /* forAutocomplete: */ false,
                                  /* runLintChecks: */ true};
    options.cancellationToken = cancellationToken;
    try {
        return m_frontend.check(moduleName, options);
    } catch (const Luau::InternalCompilerError &err) {
        qCritical("[LuauLanguageServer] Internal compiler error in '%s': %s",
                  moduleName.c_str(), err.what());
        return {};
    }
}

void LuauLanguageServer::publishDiagnostics(
    const lsp::DocumentUri &uri, const QVector<lsp::Diagnostic> &diagnostic,
    quint64 revision) const {
    Q_EMIT const_cast<LuauLanguageServer *>(this)->sigOnPublishDiagnostic(
        uri, diagnostic, revision);
}

std::optional<QString> LuauLanguageServer::getDocumentationForAutocompleteEntry(
    const std::string &name, const Luau::AutocompleteEntry &entry,
    const std::vector<Luau::AstNode *> &ancestry,
    const Luau::ModulePtr &localModule, const Luau::Position &position) {
    if (entry.documentationSymbol) {
        if (auto docs = printDocumentation(m_documentation,
                                           *entry.documentationSymbol)) {
            return docs;
        }
    }

    if (entry.type.has_value()) {
        if (auto documentation = getDocumentationForType(entry.type.value());
            documentation && !documentation->isEmpty()) {
            return documentation;
        }
    }

    if (entry.kind == Luau::AutocompleteEntryKind::Type) {
        std::optional<Luau::AstName> importedPrefix = std::nullopt;
        if (auto node = ancestry.back()) {
            if (auto typeReference = node->as<Luau::AstTypeReference>()) {
                importedPrefix = typeReference->prefix;
            }
        }

        auto scope = Luau::findScopeAtPosition(*localModule, position);
        if (auto documentation = getDocumentationForTypeReference(
                localModule->name, scope, importedPrefix, name)) {
            return documentation;
        }
    }

    if (entry.prop) {
        std::optional<Luau::ModuleName> definitionModuleName;

        if (entry.containingExternType) {
            definitionModuleName =
                entry.containingExternType.value()->definitionModuleName;
        } else {
            // Derive the containing table type from the completion ancestry.
            if (localModule) {
                Luau::TypeId *parentTy = nullptr;
                if (auto node = ancestry.back()) {
                    if (auto indexName = node->as<Luau::AstExprIndexName>()) {
                        parentTy = localModule->astTypes.find(indexName->expr);
                    } else if (auto indexExpr =
                                   node->as<Luau::AstExprIndexExpr>()) {
                        parentTy = localModule->astTypes.find(indexExpr->expr);
                    } else if (node->is<Luau::AstExprGlobal>()) {
                        // potentially autocompleting a property inside of a
                        // table literal
                        if (ancestry.size() > 2) {
                            if (auto table = ancestry[ancestry.size() - 2]
                                                 ->as<Luau::AstExprTable>()) {
                                parentTy = localModule->astTypes.find(table);
                            }
                        }
                    }
                }

                if (parentTy) {
                    // parentTy might be an intersected type, find the
                    // actual base ttv
                    auto followedTy = Luau::follow(*parentTy);
                    if (auto propInformation =
                            LuauLsp::lookupProp(followedTy, name);
                        !propInformation.empty()) {
                        definitionModuleName = Luau::getDefinitionModuleName(
                            propInformation[0].baseTableTy);
                    } else {
                        definitionModuleName =
                            Luau::getDefinitionModuleName(followedTy);
                    }
                }
            }
        }

        if (definitionModuleName) {
            if (auto propLocation = entry.prop.value()->location) {
                if (auto text = printMoonwaveDocumentation(getComments(
                        definitionModuleName.value(), propLocation.value()));
                    !text.isEmpty()) {
                    return text;
                }
            }

            if (auto typeLocation = entry.prop.value()->typeLocation) {
                if (auto text = printMoonwaveDocumentation(getComments(
                        definitionModuleName.value(), typeLocation.value()));
                    !text.isEmpty()) {
                    return text;
                }
            }
        }
    }

    return std::nullopt;
}

QStringList LuauLanguageServer::getComments(const Luau::ModuleName &moduleName,
                                            const Luau::Location &node) {
    const auto definition = m_definitionsFileState.find(moduleName);
    auto *sourceModule = definition == m_definitionsFileState.end()
                             ? m_frontend.getSourceModule(moduleName)
                             : &definition->second.sourceModule;
    if (!sourceModule || sourceModule->commentLocations.empty()) {
        return {};
    }

    const auto locations = getCommentLocations(sourceModule, node);
    if (locations.empty()) {
        return {};
    }

    // Candidate lists can reference many symbols from the same generated
    // definition. Read its text only when the AST has an attached comment.
    const auto *text = moduleText(moduleName);
    std::optional<TextSnapshot> fileText;
    if (!text) {
        const auto source = readSource(moduleName);
        if (!source) {
            return {};
        }
        fileText.emplace(QString::fromStdString(source->source));
        text = &*fileText;
    }

    QStringList comments;
    for (const auto &comment : locations) {
        if (comment.type == Luau::Lexeme::Type::BrokenComment) {
            continue;
        }

        const auto start = text->offset(comment.location.begin);
        const auto end = text->offset(comment.location.end);
        if (start < 0 || end < start) {
            continue;
        }
        auto commentText = text->text.sliced(start, end - start);

        if (comment.type == Luau::Lexeme::Type::Comment) {
            commentText = commentText.trimmed();
            if (commentText.startsWith(QStringLiteral("--- "))) {
                comments.append(commentText.sliced(4));
            } else if (commentText == QLatin1String("---")) {
                comments.emplace_back();
            }
            continue;
        }

        if (comment.type != Luau::Lexeme::Type::BlockComment) {
            continue;
        }

        static const QRegularExpression blockStart(R"(^--\[(=*)\[)");
        auto match = blockStart.match(commentText);
        if (!match.hasMatch()) {
            continue;
        }

        const QString closing = ']' + match.captured(1) + ']';
        auto body = commentText.sliced(match.capturedLength());
        const auto closingPosition = body.lastIndexOf(closing);
        if (closingPosition != std::string::npos) {
            body.resize(closingPosition);
        }

        auto lines = body.split('\n');
        for (QString &line : lines) {
            line = line.trimmed();
        }

        while (!lines.isEmpty() && lines.first().isEmpty()) {
            lines.removeFirst();
        }
        while (!lines.isEmpty() && lines.last().isEmpty()) {
            lines.removeLast();
        }

        int indentation = -1;
        for (const auto &line : std::as_const(lines)) {
            if (line.isEmpty()) {
                continue;
            }
            int pos = 0;
            while (pos < line.size() && line.at(pos).isSpace()) {
                ++pos;
            }
            if (indentation == -1 || pos < indentation) {
                indentation = pos;
            }
        }

        if (indentation > 0) {
            for (QString &line : lines) {
                if (!line.isEmpty()) {
                    line.remove(0, indentation);
                }
            }
        }
        comments.append(lines);
    }

    return comments;
}

std::optional<QString>
LuauLanguageServer::getDocumentationForType(const Luau::TypeId ty) {
    auto followedTy = Luau::follow(ty);
    if (auto ftv = Luau::get<Luau::FunctionType>(followedTy);
        ftv && ftv->definition && ftv->definition->definitionModuleName) {
        return printMoonwaveDocumentation(
            getComments(ftv->definition->definitionModuleName.value(),
                        ftv->definition->definitionLocation));
    } else if (auto ttv = Luau::get<Luau::TableType>(followedTy);
               ttv && !ttv->definitionModuleName.empty()) {
        return printMoonwaveDocumentation(
            getComments(ttv->definitionModuleName, ttv->definitionLocation));
    } else if (auto etv = Luau::get<Luau::ExternType>(followedTy);
               etv && !etv->definitionModuleName.empty() &&
               etv->definitionLocation) {
        return printMoonwaveDocumentation(
            getComments(etv->definitionModuleName, *etv->definitionLocation));
    }
    return std::nullopt;
}

std::optional<QString> LuauLanguageServer::getDocumentationForTypeReference(
    const Luau::ModuleName &moduleName, const Luau::ScopePtr &scope,
    const std::optional<Luau::AstName> &prefix, const Luau::Name &typeName) {
    if (prefix) {
        auto importedModuleName = lookupImportedModule(*scope, prefix->value);
        if (!importedModuleName) {
            return std::nullopt;
        }
        auto importedModule = getModule(*importedModuleName);
        if (!importedModule) {
            return std::nullopt;
        }
        if (const auto it = importedModule->exportedTypeBindings.find(typeName);
            it != importedModule->exportedTypeBindings.end() &&
            it->second.definitionLocation) {
            return printMoonwaveDocumentation(getComments(
                *importedModuleName, *it->second.definitionLocation));
        }
        return std::nullopt;
    } else {
        auto typeLocation = lookupTypeLocation(*scope, typeName);
        if (!typeLocation) {
            return std::nullopt;
        }
        return printMoonwaveDocumentation(
            getComments(moduleName, *typeLocation));
    }
}

std::optional<QString> LuauLanguageServer::getDocumentationForAstNode(
    const Luau::ModuleName &moduleName, const Luau::AstNode *node,
    const Luau::ScopePtr scope) {
    if (auto ref = node->as<Luau::AstTypeReference>()) {
        return getDocumentationForTypeReference(moduleName, scope, ref->prefix,
                                                ref->name.value);
    } else if (auto alias = node->as<Luau::AstStatTypeAlias>()) {
        return printMoonwaveDocumentation(
            getComments(moduleName, alias->location));
    }
    return std::nullopt;
}

namespace {
// Luau derives format argument types from the literal format string. Feed its
// checker the same UTF-8 argument types as the VM, retaining its diagnostics.
class TextFormatChecker final : public Luau::MagicFunction {
public:
    TextFormatChecker(std::shared_ptr<Luau::MagicFunction> original,
                      Luau::TypeId text)
        : m_original(std::move(original)), m_text(Luau::follow(text)) {}

    bool infer(const Luau::MagicFunctionCallContext &context) override {
        auto call = context;
        call.arguments = converted(context.arguments, *context.solver->arena,
                                   context.solver->builtinTypes->stringType);
        return m_original->infer(call);
    }

    bool
    typeCheck(const Luau::MagicFunctionTypeCheckContext &context) override {
        auto call = context;
        call.arguments = converted(context.arguments,
                                   *context.typechecker->module->internalTypes,
                                   context.builtinTypes->stringType);
        return m_original->typeCheck(call);
    }

    std::optional<Luau::WithPredicate<Luau::TypePackId>>
    handleOldSolver(Luau::TypeChecker &checker, const Luau::ScopePtr &scope,
                    const Luau::AstExprCall &call,
                    Luau::WithPredicate<Luau::TypePackId> arguments) override {
        return m_original->handleOldSolver(checker, scope, call,
                                           std::move(arguments));
    }

private:
    Luau::TypePackId converted(Luau::TypePackId arguments,
                               Luau::TypeArena &arena,
                               Luau::TypeId stringType) const {
        auto [types, tail] = Luau::flatten(arguments);
        bool changed = false;
        for (auto &type : types) {
            const auto resolved = Luau::follow(type);
            const auto *options = Luau::get<Luau::UnionType>(resolved);
            if (resolved == m_text ||
                (options &&
                 std::all_of(Luau::begin(options), Luau::end(options),
                             [this](Luau::TypeId option) {
                                 return Luau::follow(option) == m_text ||
                                        Luau::isString(option);
                             }))) {
                type = stringType;
                changed = true;
            }
        }
        return changed ? arena.addTypePack(std::move(types), tail) : arguments;
    }

    std::shared_ptr<Luau::MagicFunction> m_original;
    Luau::TypeId m_text;
};
} // namespace

static Luau::TypeId withTextArguments(Luau::GlobalTypes &globals,
                                      Luau::TypeId type, Luau::TypeId text,
                                      const TextArguments &spec) {
    const auto *function = Luau::get<Luau::FunctionType>(Luau::follow(type));
    if (!function) {
        return type;
    }
    const auto *arguments =
        Luau::get<Luau::TypePack>(Luau::follow(function->argTypes));
    if (!arguments) {
        return type;
    }
    auto accepted = *arguments;
    for (int i = spec.first;
         i <= int(accepted.head.size()) && (!spec.last || i <= spec.last);
         ++i) {
        auto &argument = accepted.head[i - 1];
        if (Luau::get<Luau::GenericType>(Luau::follow(argument))) {
            continue;
        }
        argument =
            globals.globalTypes.addType(Luau::UnionType{{argument, text}});
    }
    auto adapted = *function;
    if (!spec.last && adapted.magic) {
        adapted.magic =
            std::make_shared<TextFormatChecker>(adapted.magic, text);
    }
    adapted.argTypes = globals.globalTypes.addTypePack(std::move(accepted));
    return globals.globalTypes.addType(std::move(adapted));
}

static void registerTextArguments(Luau::GlobalTypes &globals) {
    auto &scope = *globals.globalScope;
    const auto text = scope.lookupType("ustring");
    if (!text) {
        return;
    }
    // The original library tables may belong to Luau's frozen builtin arena.
    std::unordered_map<std::string, Luau::TableType *> libraries;
    for (const auto &spec : BuiltinTextArguments) {
        auto *binding = Luau::tryGetGlobalBindingRef(
            globals, spec.library ? spec.library : spec.function);
        if (!binding) {
            continue;
        }
        auto &type = binding->typeId;
        if (!spec.library) {
            type = withTextArguments(globals, type, text->type, spec);
            continue;
        }
        auto &table = libraries[spec.library];
        if (!table) {
            const auto *original =
                Luau::get<Luau::TableType>(Luau::follow(type));
            if (!original) {
                continue;
            }
            type = globals.globalTypes.addType(Luau::TableType(*original));
            table = Luau::getMutable<Luau::TableType>(type);
        }
        const auto property = table->props.find(spec.function);
        if (property != table->props.end() && property->second.readTy) {
            property->second.setType(withTextArguments(
                globals, *property->second.readTy, text->type, spec));
        }
    }
}

void LuauLanguageServer::registerTypes() {
    Luau::registerBuiltinGlobals(m_frontend, m_frontend.globals);

    std::vector<std::pair<std::string, Luau::TypeId>> builtinTables;
    for (const auto &[name, binding] :
         m_frontend.globals.globalScope->bindings) {
        if (Luau::get<Luau::TableType>(Luau::follow(binding.typeId))) {
            builtinTables.emplace_back(name.c_str(), binding.typeId);
        }
    }
    auto &tagRegisterGlobals = m_frontend.globals;
    Luau::attachTag(Luau::getGlobalBinding(tagRegisterGlobals, "require"),
                    "Require");

    std::vector<std::pair<std::string, QString>> definitionsFilesToProcess{};
    definitionsFilesToProcess.reserve(m_definitionsFiles.size());
    for (const auto &pair : m_definitionsFiles) {
        definitionsFilesToProcess.emplace_back(pair);
    }
    std::sort(definitionsFilesToProcess.begin(),
              definitionsFilesToProcess.end(),
              [](const auto &left, const auto &right) {
                  return left.first < right.first;
              });
    for (const auto &entry : definitionsFilesToProcess) {
        loadDefinitionsFromFile(entry.second, DefinitionOrigin::Host);
    }
    registerTextArguments(m_frontend.globals);
    // Plugin declarations depend on host types and keep registration order.
    loadPluginDefinitions(m_pluginDefinitionFiles);

    for (const auto &[name, originalType] : builtinTables) {
        const auto type = Luau::getGlobalBinding(m_frontend.globals, name);
        auto *target = Luau::getMutable<Luau::TableType>(Luau::follow(type));
        const auto *original =
            Luau::get<Luau::TableType>(Luau::follow(originalType));
        if (target && original && target != original) {
            target->props.insert(original->props.begin(),
                                 original->props.end());
        }
    }
    Luau::freeze(m_frontend.globals.globalTypes);
}

void LuauLanguageServer::loadPluginDefinitions(const QStringList &files) {
    bool failed = false;
    for (const auto &file : files) {
        if (!loadDefinitionsFromFile(file, DefinitionOrigin::Plugin)) {
            failed = true;
        }
    }
    if (failed) {
        Q_EMIT sigOnPluginDefinitionLoadFailed();
    }
}

bool LuauLanguageServer::loadDefinitionsFromFile(const QString &path,
                                                 DefinitionOrigin origin) {
    const auto name = path.toStdString();
    const auto uri = getUri(name);
    const auto data = FileUtilities::readData(path, -1);
    QVector<lsp::Diagnostic> diagnostics;
    QString message =
        QStringLiteral("Failed to load Luau definitions from '%1'").arg(path);
    if (data) {
        const auto result = loadDefinitionFile(name, data.bytes.toStdString());
        if (result.success) {
            publishDiagnostics(uri, {});
            return true;
        }
        for (const auto &error : result.parseResult.errors) {
            diagnostics.append(createParseErrorDiagnostic(error));
        }
        if (result.module) {
            for (const auto &error : result.module->errors) {
                diagnostics.append(createTypeErrorDiagnostic(error, this));
            }
        }
        for (const auto &diagnostic : std::as_const(diagnostics)) {
            const auto &position = diagnostic.range.start;
            message += QStringLiteral("\n%1:%2: %3")
                           .arg(position.line + 1)
                           .arg(position.character + 1)
                           .arg(diagnostic.message);
        }
    } else {
        lsp::Diagnostic diagnostic;
        diagnostic.source = QStringLiteral("Luau");
        diagnostic.message = data.message;
        message += QLatin1Char('\n') + data.message;
        diagnostics.append(std::move(diagnostic));
    }

    if (origin == DefinitionOrigin::Plugin) {
        qWarning().noquote() << message;
    } else {
        qCritical().noquote() << message;
    }
    publishDiagnostics(uri, diagnostics);
    return false;
}

static std::optional<std::string> parseConfig(const QString &configPath,
                                              const std::string &contents,
                                              Luau::Config &result) {
    Luau::ConfigOptions::AliasOptions aliasOpts;
    aliasOpts.configLocation = getParentPath(configPath).toStdString();
    aliasOpts.overwriteAliases = true;

    Luau::ConfigOptions opts;
    opts.aliasOptions = std::move(aliasOpts);
    return Luau::parseConfig(contents, result, opts);
}

static std::optional<std::string>
parseLuauConfig(const QString &configPath, const std::string &contents,
                Luau::Config &result, const Luau::TypeCheckLimits &limits) {
    Luau::ConfigOptions::AliasOptions aliasOpts;
    aliasOpts.configLocation = getParentPath(configPath).toStdString();
    aliasOpts.overwriteAliases = true;

    Luau::InterruptCallbacks callbacks;
    LuauConfigInterruptInfo info{limits, configPath.toStdString()};
    callbacks.initCallback = [&info](lua_State *L) {
        lua_setthreaddata(L, &info);
    };
    callbacks.interruptCallback = [](lua_State *L, int gc) {
        auto *info =
            static_cast<LuauConfigInterruptInfo *>(lua_getthreaddata(L));
        if (info->limits.finishTime &&
            Luau::TimeTrace::getClock() > *info->limits.finishTime) {
            throw Luau::TimeLimitError{info->module};
        }
        if (info->limits.cancellationToken &&
            info->limits.cancellationToken->requested()) {
            throw Luau::UserCancelError{info->module};
        }
    };

    return Luau::extractLuauConfig(contents, result, aliasOpts,
                                   std::move(callbacks));
}

const Luau::Config &
LuauLanguageServer::readConfigRec(const QString &path,
                                  const Luau::TypeCheckLimits &limits) const {
    Luau::Config result = m_defaultConfig;
    const auto repositoryRoot = m_projectRoot;
    if (repositoryRoot.isEmpty() ||
        !FileUtilities::containsPath(repositoryRoot, path)) {
        return m_defaultConfig;
    }
    auto it = m_configCache.find(path);
    if (it != m_configCache.end()) {
        return it->second;
    }

    const auto parentPath = repositoryRoot.isEmpty()
                                ? getParentPath(path)
                                : FileUtilities::absoluteParentPath(path);
    if (parentPath != path &&
        (repositoryRoot.isEmpty() ||
         FileUtilities::normalizedPath(path) != repositoryRoot)) {
        result = readConfigRec(parentPath, limits);
    }

    const auto files = LuauConfigFiles::find(path, repositoryRoot);
    const auto &configPath = files.jsonPath;
    const auto &luauConfigPath = files.luauPath;
    if (!repositoryRoot.isEmpty() && files.isAmbiguous()) {
        lsp::Diagnostic diagnostic;
        diagnostic.message = QStringLiteral(
            "Both .luaurc and .config.luau exist in this directory");
        diagnostic.severity = lsp::DiagnosticSeverity::Error;
        diagnostic.source = QLatin1String("Luau");
        publishDiagnostics(QUrl::fromLocalFile(configPath), {diagnostic});
        publishDiagnostics(QUrl::fromLocalFile(luauConfigPath), {diagnostic});
        return m_configCache[path] = std::move(result);
    }
    if (!luauConfigPath.isEmpty()) {
        loadConfig(
            luauConfigPath,
            [&](const std::string &contents) -> std::optional<std::string> {
                return parseLuauConfig(luauConfigPath, contents, result,
                                       limits);
            });
    }
    if (!configPath.isEmpty()) {
        loadConfig(
            configPath,
            [&](const std::string &contents) -> std::optional<std::string> {
                return parseConfig(configPath, contents, result);
            });
    }

    return m_configCache[path] = std::move(result);
}

void LuauLanguageServer::loadConfig(
    const QString &filePath,
    const std::function<std::optional<std::string>(const std::string &)> &parse)
    const {
    const auto diagnosticUri = QUrl::fromLocalFile(filePath);
    const auto data = FileUtilities::readData(filePath, -1);
    if (!data) {
        qCritical("[LuauLanguageServer] Failed to read configuration '%s': %s",
                  qUtf8Printable(filePath), qUtf8Printable(data.message));
        lsp::Diagnostic diagnostic;
        diagnostic.message = data.message;
        diagnostic.severity = lsp::DiagnosticSeverity::Error;
        diagnostic.source = QLatin1String("Luau");
        publishDiagnostics(diagnosticUri, {diagnostic});
        return;
    }
    const auto contents = data.bytes.toStdString();

    if (const auto error = parse(contents)) {
        qCritical("[LuauLanguageServer] Failed to parse configuration '%s': %s",
                  qUtf8Printable(filePath), error->c_str());
        lsp::Diagnostic diagnostic;
        diagnostic.message = QString::fromStdString(error.value());
        diagnostic.severity = lsp::DiagnosticSeverity::Error;
        diagnostic.source = "Luau";
        publishDiagnostics(diagnosticUri, {diagnostic});
    } else {
        publishDiagnostics(diagnosticUri, {});
    }
};

void LuauLanguageServer::setProjectRoot(const QString &root) {
    if (QThread::currentThread() != thread()) {
        invokeOnServer([&] { setProjectRoot(root); });
        return;
    }
    const auto previousRoot = m_projectRoot;
    m_projectRoot = FileUtilities::normalizedPath(root);
    m_configCache.clear();
    if (m_requireResolver) {
        m_requireResolver->setConfigurationRoot(m_projectRoot);
    }
    const auto inProject = [&](const Luau::ModuleName &name) {
        const auto path = QString::fromStdString(name);
        return (!previousRoot.isEmpty() &&
                FileUtilities::containsPath(previousRoot, path)) ||
               (!m_projectRoot.isEmpty() &&
                FileUtilities::containsPath(m_projectRoot, path));
    };
    for (const auto &entry : m_frontend.sourceNodes) {
        if (inProject(entry.first)) {
            m_frontend.markDirty(entry.first);
        }
    }
    for (auto &entry : m_managedFiles) {
        if (inProject(entry.first)) {
            entry.second.completion.reset();
            if (entry.second.revision) {
                scheduleAnalysis(getUri(entry.first));
            }
        }
    }
}
