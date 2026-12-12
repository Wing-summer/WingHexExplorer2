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

#include "scriptbindingengine.h"

#include <limits>
#include <new>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSharedPointer>
#include <QString>
#include <QThread>

#include <lua.h>
#include <lualib.h>

#include <Luau/Lexer.h>

#include "WingPlugin/binding/builder.h"

#include "class/file/memoryfilesystem.h"

namespace WingScriptBind {

namespace {
char objectMarker;
constexpr qint64 MaxSafeInteger =
    (qint64{1} << std::numeric_limits<lua_Number>::digits) - 1;

struct StackGuard {
    lua_State *state;
    int top;

    explicit StackGuard(lua_State *value)
        : state(value), top(lua_gettop(value)) {}

    ~StackGuard() { lua_settop(state, top); }
};
} // namespace

class ScriptBindingEngine::Impl final : public IRegistrationApi,
                                        public IDefinitionGenerator {
    struct Property {
        Callable getter;
        Callable setter;
        bool isStatic = false;
    };

    struct Function {
        QList<Callable> overloads;
        bool isStatic = false;
    };

    struct Scope {
        ScopeId parent = 0;
        QString name;
        QStringList definitions;
        QSharedPointer<MemoryFileSystem> generatedDefinition;
        QMap<QString, QString> constants;
        bool isClass = false;
        TypeInfo type;
        QList<BaseInfo> bases;
        ClassFlags flags;
        int table = LUA_NOREF;
        int metatable = LUA_NOREF;
        QHash<QString, Function> functions;
        QHash<QString, Property> properties;
    };

    struct Control {
        Impl *engine = nullptr;
    };
    enum class Operation { Call, Index, NewIndex };

    struct Closure {
        std::shared_ptr<Control> control;
        ScopeId scope;
        QString name;
        Operation operation;
        bool instance = false;
    };

public:
    Impl(lua_State *state, ObjectCodec codec)
        : m_state(state), m_codec(std::move(codec)),
          m_thread(QThread::currentThread()),
          m_control(std::make_shared<Control>()) {
        if (!m_state) {
            throw ScriptException(Exception::InvalidArgument);
        }
        m_control->engine = this;
        Scope root;
        lua_pushvalue(m_state, LUA_GLOBALSINDEX);
        root.table = lua_ref(m_state, -1);
        lua_pop(m_state, 1);
        m_scopes.insert(0, root);
    }

    ScriptSymbolCatalog symbolCatalog() const {
        checkThread();
        ScriptSymbolCatalog result;
        for (auto it = m_scopes.cbegin(); it != m_scopes.cend(); ++it) {
            if (it.key() == 0) {
                continue;
            }
            const auto id = QStringLiteral("plugin:%1").arg(it.key());
            const auto parent =
                it->parent == 0 ? QString()
                                : QStringLiteral("plugin:%1").arg(it->parent);
            result.append({id, parent, it->name,
                           it->isClass ? ScriptSymbol::Kind::Class
                                       : ScriptSymbol::Kind::Module,
                           QStringLiteral("Native extension")});
            for (auto function = it->functions.cbegin();
                 function != it->functions.cend(); ++function) {
                result.append({id + '/' + function.key(), id, function.key(),
                               ScriptSymbol::Kind::Function,
                               QStringLiteral("%1 (%2 overloads)")
                                   .arg(function.key())
                                   .arg(function->overloads.size())});
            }
            for (auto property = it->properties.cbegin();
                 property != it->properties.cend(); ++property) {
                result.append(
                    {id + '/' + property.key(), id, property.key(),
                     ScriptSymbol::Kind::Property,
                     property->setter
                         ? QStringLiteral("Native property")
                         : QStringLiteral("Read-only native property")});
            }
            for (const auto &name : it->constants.keys()) {
                result.append({id + '/' + name,
                               id,
                               name,
                               ScriptSymbol::Kind::Constant,
                               {}});
            }
        }
        return result;
    }

    ~Impl() override {
        m_control->engine = nullptr;
        for (const auto &scope : std::as_const(m_scopes)) {
            if (scope.table != LUA_NOREF) {
                lua_unref(m_state, scope.table);
            }
            if (scope.metatable != LUA_NOREF) {
                lua_unref(m_state, scope.metatable);
            }
        }
    }

    ScopeId globalScope() const noexcept override { return 0; }

    ScopeId parentScope(ScopeId scope) const override {
        checkThread();
        return get(scope).parent;
    }

    void retainNamespaceScope(ScopeId root) noexcept override {
        if (QThread::currentThread() == m_thread) {
            ++m_leases[root];
        }
    }

    void releaseNamespaceScope(ScopeId root) noexcept override {
        if (QThread::currentThread() != m_thread) {
            return;
        }
        auto lease = m_leases.find(root);
        if (lease == m_leases.end() || --lease.value() > 0) {
            return;
        }
        m_leases.erase(lease);
        prune(root);
    }

    ScopeId beginNamespace(ScopeId parent, QAnyStringView name) override {
        checkThread();
        if (get(parent).isClass) {
            throw ScriptException(Exception::InvalidScopeKind);
        }
        return child(parent, name, false, {}, {}, {});
    }

    ScopeId beginClass(ScopeId parent, const TypeInfo &type,
                       QAnyStringView name, const QList<BaseInfo> &bases,
                       ClassFlags flags) override {
        checkThread();
        if (get(parent).isClass) {
            throw ScriptException(Exception::InvalidScopeKind);
        }
        if (!type.rtti || !type.size || !type.alignment) {
            throw ScriptException(Exception::InvalidArgument);
        }
        if (flags.testFlag(ClassFlag::Extensible) ||
            flags.testFlag(ClassFlag::AllowOverridingMethods)) {
            throw ScriptException(
                Exception::InvalidArgument,
                QStringLiteral("Extensible class flags are not supported"));
        }
        for (const auto &base : bases) {
            if (!base.cast || classScope(base.type) == invalidScope) {
                throw ScriptException(Exception::TypeMismatch);
            }
        }
        const auto id = child(parent, name, true, type, bases, flags);
        StackGuard guard(m_state);
        materialize(id);
        return id;
    }

    void registerFunction(ScopeId scope, QAnyStringView name,
                          const QList<Callable> &overloads,
                          bool isStatic) override {
        checkThread();
        auto member = checkedName(name);
        const bool isClass = get(scope).isClass;
        // Keep the SDK registration token for compiled plugins.
        if (isClass && isStatic && member == QStringLiteral("__constructor")) {
            member = QStringLiteral("new");
        }
        if (overloads.isEmpty()) {
            throw ScriptException(Exception::InvalidArgument);
        }
        for (const auto &callable : overloads) {
            if (!callable) {
                throw ScriptException(Exception::InvalidArgument);
            }
        }
        checkMember(scope, member);
        if (isClass && !isStatic &&
            (member == QStringLiteral("__index") ||
             member == QStringLiteral("__newindex") ||
             member == QStringLiteral("__gc") ||
             member == QStringLiteral("__metatable"))) {
            throw ScriptException(Exception::InvalidArgument);
        }
        StackGuard guard(m_state);
        materialize(scope);
        m_scopes[scope].functions.insert(member, {overloads, isStatic});
        if (!isClass || isStatic) {
            lua_getref(m_state, get(scope).table);
            pushClosure(scope, member, Operation::Call);
            lua_rawsetfield(m_state, -2, member.toUtf8().constData());
        } else if (member.startsWith(QStringLiteral("__"))) {
            lua_getref(m_state, get(scope).metatable);
            pushClosure(scope, member, Operation::Call, true);
            lua_rawsetfield(m_state, -2, member.toUtf8().constData());
        }
    }

    void registerProperty(ScopeId scope, QAnyStringView name, Callable getter,
                          Callable setter, bool isStatic) override {
        checkThread();
        const auto member = checkedName(name);
        if (!getter) {
            throw ScriptException(Exception::InvalidArgument);
        }
        checkMember(scope, member);
        StackGuard guard(m_state);
        materialize(scope);
        ensureTableMetatable(scope);
        m_scopes[scope].properties.insert(
            member, {std::move(getter), std::move(setter), isStatic});
    }

    void registerVariable(ScopeId scope, QAnyStringView name,
                          const Value &value) override {
        checkThread();
        const auto member = checkedName(name);
        checkMember(scope, member);
        StackGuard guard(m_state);
        materialize(scope);
        lua_getref(m_state, get(scope).table);
        pushValue(m_state, value, 0);
        lua_rawsetfield(m_state, -2, member.toUtf8().constData());
        m_scopes[scope].constants.insert(member, constantType(value));
    }

    void collectGarbage() {
        checkThread();
        lua_gc(m_state, LUA_GCCOLLECT, 0);
    }

    void finalizeDefinitionFile(ScopeId scope) override {
        checkDefinitionScope(scope);
        if (!scope || get(scope).parent) {
            throw ScriptException(Exception::InvalidScopeKind);
        }
        auto &root = m_scopes[scope];
        if (root.generatedDefinition) {
            return;
        }
        const auto name = root.name + QStringLiteral(".d.luau");
        auto files =
            QSharedPointer<MemoryFileSystem>::create(QHash<QString, QByteArray>{
                {name, definitionSource(scope).toUtf8()}});
        registerDefinitionFile(scope, files->filePath(name));
        root.generatedDefinition = std::move(files);
    }

    void registerDefinitionFile(ScopeId scope,
                                QAnyStringView fileName) override {
        checkDefinitionScope(scope);
        const auto name = fileName.toString();
        const bool resource = name.startsWith(QStringLiteral(":/"));
        const QFileInfo info(name);
        if (name.isEmpty() || name.contains(QChar(u'\0')) ||
            (!resource && !info.isAbsolute()) || !info.isFile()) {
            throw ScriptException(Exception::InvalidArgument, name);
        }
        const auto path =
            resource ? QDir::cleanPath(name) : info.canonicalFilePath();
        if (m_scopes[scope].definitions.contains(path)) {
            return;
        }
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            throw ScriptException(Exception::InvalidArgument,
                                  file.errorString());
        }
        m_scopes[scope].definitions.append(path);
        if (!m_definitionFiles.contains(path)) {
            m_definitionFiles.append(path);
        }
    }

    QStringList definitionFiles() const {
        checkThread();
        return m_definitionFiles;
    }

    void
    registerNamespace(const QString &name,
                      const std::function<void(ScopeBuilder)> &registration) {
        checkThread();
        const auto member = checkedName(name);
        for (const auto &scope : m_scopes) {
            if (scope.parent == 0 && scope.name == member) {
                throw ScriptException(Exception::DuplicateName, member);
            }
        }
        lua_rawgetfield(m_state, LUA_GLOBALSINDEX, member.toUtf8().constData());
        const bool exists = !lua_isnil(m_state, -1);
        lua_pop(m_state, 1);
        if (exists) {
            throw ScriptException(Exception::DuplicateName, member);
        }
        const bool readonly = lua_getreadonly(m_state, LUA_GLOBALSINDEX);
        lua_setreadonly(m_state, LUA_GLOBALSINDEX, false);
        const auto restore = qScopeGuard([this, readonly] {
            lua_setreadonly(m_state, LUA_GLOBALSINDEX, readonly);
        });
        try {
            auto scope = ScopeBuilder(*this, 0, 0).beginNamespace(member);
            materialize(scope.id());
            registration(scope);
            if (readonly) {
                // Seal tables only after the transaction completed.
                luaL_sandbox(m_state);
            }
        } catch (...) {
            removeNamespace(member);
            throw;
        }
    }

    void removeNamespace(const QString &name) {
        checkThread();
        ScopeId root = invalidScope;
        for (auto it = m_scopes.cbegin(); it != m_scopes.cend(); ++it) {
            if (it.key() && !it->parent && it->name == name) {
                root = it.key();
                break;
            }
        }
        if (root == invalidScope) {
            return;
        }
        const bool readonly = lua_getreadonly(m_state, LUA_GLOBALSINDEX);
        lua_setreadonly(m_state, LUA_GLOBALSINDEX, false);
        lua_pushnil(m_state);
        lua_rawsetfield(m_state, LUA_GLOBALSINDEX, name.toUtf8().constData());
        lua_setreadonly(m_state, LUA_GLOBALSINDEX, readonly);
        removeScope(root);
    }

private:
    void checkDefinitionScope(ScopeId scope) const {
        checkThread();
        if (lua_getreadonly(m_state, LUA_GLOBALSINDEX)) {
            throw ScriptException(
                Exception::RegistrationFailed,
                QStringLiteral("Definition registration has finished"));
        }
        if (get(scope).isClass) {
            throw ScriptException(Exception::InvalidScopeKind);
        }
    }

    static void checkIdentifier(const QString &name) {
        static const QRegularExpression identifier(
            QStringLiteral("\\A[A-Za-z_][A-Za-z0-9_]*\\z"));
        if (!identifier.match(name).hasMatch() ||
            Luau::Lexer::isReserved(name.toStdString())) {
            throw ScriptException(Exception::InvalidArgument, name);
        }
    }

    QString className(ScopeId id) const {
        const auto &scope = get(id);
        return QStringLiteral("WingClass_%1_%2").arg(id).arg(scope.name);
    }

    QString objectType(const TypeInfo &type) const {
        const auto id = classScope(type);
        if (id != invalidScope) {
            return className(id);
        }
        if (sameType(type, typeInfo<QString>())) {
            return QStringLiteral("ustring");
        }
        if (m_codec.typeName) {
            return m_codec.typeName(type);
        }
        return QStringLiteral("unknown");
    }

    QString constantType(const Value &value) const {
        switch (value.kind) {
        case Value::Kind::Boolean:
            return QStringLiteral("boolean");
        case Value::Kind::Signed:
            if (value.signedNumber < -MaxSafeInteger ||
                value.signedNumber > MaxSafeInteger) {
                return QStringLiteral("Int64");
            }
            return QStringLiteral("number");
        case Value::Kind::Unsigned:
            return value.unsignedNumber > quint64(MaxSafeInteger)
                       ? QStringLiteral("UInt64")
                       : QStringLiteral("number");
        case Value::Kind::Number:
            return QStringLiteral("number");
        case Value::Kind::Bytes:
            return QStringLiteral("string");
        case Value::Kind::Object:
        case Value::Kind::Utf8Text:
            return objectType(value.object.type);
        case Value::Kind::Sequence:
            return QStringLiteral("{unknown}");
        case Value::Kind::Table:
            return QStringLiteral("{[unknown]: unknown}");
        case Value::Kind::Nil:
            return QStringLiteral("nil");
        }
        return QStringLiteral("unknown");
    }

    detail::CallableSignature signature(const Callable &callable) const {
        const auto *typed =
            dynamic_cast<const detail::DescribedCallable *>(callable.data());
        if (!typed) {
            throw ScriptException(Exception::RegistrationFailed,
                                  QStringLiteral("Missing callable signature"));
        }
        return typed->signature(
            [this](const TypeInfo &type) { return objectType(type); });
    }

    QString functionType(const Function &function,
                         const QString &receiver) const {
        QStringList overloads;
        for (const auto &callable : function.overloads) {
            const auto info = signature(callable);
            QStringList parameters;
            if (!receiver.isEmpty()) {
                parameters.append(QStringLiteral("self: ") + receiver);
            }
            for (qsizetype i = 0; i < info.arguments.size(); ++i) {
                parameters.append(QStringLiteral("arg%1: %2")
                                      .arg(i)
                                      .arg(info.arguments.at(i)));
            }
            overloads.append(
                QStringLiteral("((%1) -> %2)")
                    .arg(parameters.join(QStringLiteral(", ")), info.result));
        }
        overloads.removeDuplicates();
        return overloads.join(QStringLiteral(" & "));
    }

    QString definitionMembers(ScopeId id, bool instance,
                              QMap<ScopeId, QString> &classes) const {
        const auto &scope = get(id);
        const auto receiver = instance ? className(id) : QString();
        QMap<QString, QString> members;
        for (auto it = scope.functions.cbegin(); it != scope.functions.cend();
             ++it) {
            if (instance == (scope.isClass && !it->isStatic)) {
                members.insert(it.key(), functionType(*it, receiver));
            }
        }
        for (auto it = scope.properties.cbegin(); it != scope.properties.cend();
             ++it) {
            if (instance == (scope.isClass && !it->isStatic)) {
                members.insert(it.key(), signature(it->getter).result);
            }
        }
        if (!instance) {
            members.insert(scope.constants);
            for (auto it = m_scopes.cbegin(); it != m_scopes.cend(); ++it) {
                if (it->parent != id) {
                    continue;
                }
                members.insert(it->name,
                               definitionMembers(it.key(), false, classes));
            }
            if (scope.isClass) {
                QString base;
                if (scope.bases.size() > 1) {
                    throw ScriptException(
                        Exception::RegistrationFailed,
                        QStringLiteral("Multiple inheritance requires manual "
                                       "definitions"));
                }
                if (!scope.bases.isEmpty()) {
                    base = QStringLiteral(" extends ") +
                           objectType(scope.bases.first().type);
                }
                classes.insert(
                    id,
                    QStringLiteral("declare extern type %1%2 with\n%3\nend\n")
                        .arg(className(id), base,
                             definitionMembers(id, true, classes)));
            }
        }
        QStringList lines;
        for (auto it = members.cbegin(); it != members.cend(); ++it) {
            checkIdentifier(it.key());
            lines.append(
                QStringLiteral("    %1: %2").arg(it.key(), it.value()));
        }
        if (instance) {
            return lines.join(u'\n');
        }
        return QStringLiteral("{\n%1\n}")
            .arg(lines.join(QStringLiteral(",\n")));
    }

    QString definitionSource(ScopeId id) const {
        const auto &name = get(id).name;
        checkIdentifier(name);
        QMap<ScopeId, QString> classes;
        const auto members = definitionMembers(id, false, classes);
        return classes.values().join(u'\n') +
               QStringLiteral("declare %1: %2\n").arg(name, members);
    }

    void removeScope(ScopeId id) {
        QList<ScopeId> children;
        for (auto it = m_scopes.cbegin(); it != m_scopes.cend(); ++it) {
            if (it.key() && it->parent == id) {
                children.append(it.key());
            }
        }
        for (auto child : children) {
            removeScope(child);
        }
        const auto record = m_scopes.take(id);
        if (record.table != LUA_NOREF) {
            lua_unref(m_state, record.table);
        }
        if (record.metatable != LUA_NOREF) {
            lua_unref(m_state, record.metatable);
        }
        for (const auto &file : record.definitions) {
            bool retained = false;
            for (const auto &scope : std::as_const(m_scopes)) {
                if (scope.definitions.contains(file)) {
                    retained = true;
                    break;
                }
            }
            if (!retained) {
                m_definitionFiles.removeAll(file);
            }
        }
        m_leases.remove(id);
    }

private:
    static constexpr ScopeId invalidScope = std::numeric_limits<ScopeId>::max();

    void checkThread() const {
        if (QThread::currentThread() != m_thread) {
            throw ScriptException(Exception::WrongThread);
        }
    }

    const Scope &get(ScopeId scope) const {
        auto found = m_scopes.constFind(scope);
        if (found == m_scopes.cend()) {
            throw ScriptException(Exception::InvalidScope);
        }
        return found.value();
    }

    QString checkedName(QAnyStringView name) const {
        auto result = name.toString().trimmed();
        if (result.isEmpty() || result.contains(QChar(u'\0'))) {
            throw ScriptException(Exception::InvalidArgument);
        }
        return result;
    }

    ScopeId classScope(const TypeInfo &type) const {
        for (auto scope = m_scopes.cbegin(); scope != m_scopes.cend();
             ++scope) {
            if (scope->isClass && sameType(scope->type, type)) {
                return scope.key();
            }
        }
        return invalidScope;
    }

    ScopeId child(ScopeId parent, QAnyStringView name, bool isClass,
                  const TypeInfo &type, const QList<BaseInfo> &bases,
                  ClassFlags flags) {
        const auto member = checkedName(name);
        for (auto scope = m_scopes.cbegin(); scope != m_scopes.cend();
             ++scope) {
            if (scope.key() != 0 && scope->parent == parent &&
                scope->name == member) {
                if (scope->isClass != isClass) {
                    throw ScriptException(Exception::DuplicateName, member);
                }
                if (isClass && !sameType(scope->type, type)) {
                    throw ScriptException(Exception::TypeMismatch, member);
                }
                if (!bases.isEmpty()) {
                    throw ScriptException(
                        Exception::DerivedClassAlreadyInitialized, member);
                }
                return scope.key();
            }
        }
        if (isClass && classScope(type) != invalidScope) {
            throw ScriptException(Exception::DuplicateName, member);
        }
        checkNotFinalized(parent);
        const auto &record = get(parent);
        if (record.functions.contains(member) ||
            record.properties.contains(member) ||
            record.constants.contains(member)) {
            throw ScriptException(Exception::DuplicateName, member);
        }
        Scope recordValue;
        recordValue.parent = parent;
        recordValue.name = member;
        recordValue.isClass = isClass;
        recordValue.type = type;
        recordValue.bases = bases;
        recordValue.flags = flags;
        auto id = m_nextScope++;
        m_scopes.insert(id, std::move(recordValue));
        return id;
    }

    void checkNotFinalized(ScopeId scope) const {
        while (scope) {
            const auto &record = get(scope);
            if (record.generatedDefinition) {
                throw ScriptException(
                    Exception::RegistrationFailed,
                    QStringLiteral("Namespace definition has been finalized"));
            }
            scope = record.parent;
        }
    }

    void checkMember(ScopeId scope, const QString &name) const {
        checkNotFinalized(scope);
        const auto &record = get(scope);
        if (record.functions.contains(name) ||
            record.properties.contains(name) ||
            record.constants.contains(name)) {
            throw ScriptException(Exception::DuplicateName, name);
        }
        for (auto child = m_scopes.cbegin(); child != m_scopes.cend();
             ++child) {
            if (child.key() && child->parent == scope && child->name == name) {
                throw ScriptException(Exception::DuplicateName, name);
            }
        }
        if (record.table != LUA_NOREF) {
            StackGuard guard(m_state);
            lua_getref(m_state, record.table);
            if (lua_getreadonly(m_state, -1)) {
                throw ScriptException(
                    Exception::RegistrationFailed,
                    QStringLiteral("Registration table is read-only"));
            }
            lua_rawgetfield(m_state, -1, name.toUtf8().constData());
            if (!lua_isnil(m_state, -1)) {
                throw ScriptException(Exception::DuplicateName, name);
            }
        }
    }

    void prune(ScopeId scope) {
        QList<ScopeId> children;
        for (auto entry = m_scopes.cbegin(); entry != m_scopes.cend();
             ++entry) {
            if (entry.key() && entry->parent == scope) {
                children.append(entry.key());
            }
        }
        for (auto child : children) {
            prune(child);
        }
        if (scope && get(scope).table == LUA_NOREF &&
            get(scope).definitions.isEmpty() && !m_leases.contains(scope)) {
            m_scopes.remove(scope);
        }
    }

    void materialize(ScopeId scope) {
        if (get(scope).table != LUA_NOREF) {
            return;
        }
        const auto record = get(scope);
        materialize(record.parent);
        lua_getref(m_state, get(record.parent).table);
        if (lua_getreadonly(m_state, -1)) {
            throw ScriptException(
                Exception::RegistrationFailed,
                QStringLiteral("Parent registration table is read-only"));
        }
        lua_rawgetfield(m_state, -1, record.name.toUtf8().constData());
        if (lua_isnil(m_state, -1)) {
            lua_pop(m_state, 1);
            lua_newtable(m_state);
            lua_pushvalue(m_state, -1);
            lua_rawsetfield(m_state, -3, record.name.toUtf8().constData());
        } else if (!lua_istable(m_state, -1) || record.isClass) {
            throw ScriptException(Exception::DuplicateName, record.name);
        }
        m_scopes[scope].table = lua_ref(m_state, -1);
        lua_pop(m_state, 2);
        if (record.isClass) {
            lua_newtable(m_state);
            lua_pushlightuserdata(m_state, &objectMarker);
            lua_rawsetfield(m_state, -2, "__wing_binding");
            pushClosure(scope, {}, Operation::Index, true);
            lua_rawsetfield(m_state, -2, "__index");
            pushClosure(scope, {}, Operation::NewIndex, true);
            lua_rawsetfield(m_state, -2, "__newindex");
            if (!record.flags.testFlag(ClassFlag::VisibleMetatables)) {
                lua_pushboolean(m_state, false);
                lua_rawsetfield(m_state, -2, "__metatable");
            }
            m_scopes[scope].metatable = lua_ref(m_state, -1);
            lua_pop(m_state, 1);
            ensureTableMetatable(scope);
        }
    }

    void ensureTableMetatable(ScopeId scope) {
        lua_getref(m_state, get(scope).table);
        if (lua_getmetatable(m_state, -1)) {
            lua_rawgetfield(m_state, -1, "__wing_scope");
            const bool own = lua_touserdata(m_state, -1) == m_control.get();
            lua_pop(m_state, 2);
            if (!own) {
                throw ScriptException(
                    Exception::RegistrationFailed,
                    QStringLiteral("Existing table has a foreign metatable"));
            }
            lua_pop(m_state, 1);
            return;
        }
        lua_newtable(m_state);
        lua_pushlightuserdata(m_state, m_control.get());
        lua_rawsetfield(m_state, -2, "__wing_scope");
        pushClosure(scope, {}, Operation::Index);
        lua_rawsetfield(m_state, -2, "__index");
        pushClosure(scope, {}, Operation::NewIndex);
        lua_rawsetfield(m_state, -2, "__newindex");
        lua_pushboolean(m_state, false);
        lua_rawsetfield(m_state, -2, "__metatable");
        lua_setmetatable(m_state, -2);
        lua_pop(m_state, 1);
    }

    void pushClosure(ScopeId scope, const QString &name, Operation operation,
                     bool instance = false) {
        auto *memory = lua_newuserdatadtor(
            m_state, sizeof(Closure), [](lua_State *, void *data) {
                static_cast<Closure *>(data)->~Closure();
            });
        new (memory) Closure{m_control, scope, name, operation, instance};
        lua_pushcclosure(m_state, &dispatch, "C++ binding", 1);
    }

    bool readObject(lua_State *state, int index, ObjectValue &result) {
        if (lua_type(state, index) == LUA_TUSERDATA &&
            lua_getmetatable(state, index)) {
            lua_rawgetfield(state, -1, "__wing_binding");
            const bool own = lua_touserdata(state, -1) == &objectMarker;
            lua_pop(state, 2);
            if (own) {
                result =
                    *static_cast<ObjectValue *>(lua_touserdata(state, index));
                return true;
            }
        }
        if (m_codec.read) {
            const int top = lua_gettop(state);
            const bool handled = m_codec.read(state, index, result);
            if (lua_gettop(state) != top) {
                throw ScriptException(
                    Exception::RegistrationFailed,
                    QStringLiteral("Object reader changed the VM stack"));
            }
            return handled;
        }
        return false;
    }

    Value readValue(lua_State *state, int index, QSet<const void *> &tables,
                    int depth) {
        if (depth > 64 || !lua_checkstack(state, 4)) {
            throw ScriptException(Exception::InvalidArgument,
                                  QStringLiteral("Table nesting is too deep"));
        }
        Value result;
        if (m_codec.readValue && m_codec.readValue(state, index, result)) {
            return result;
        }
        index = lua_absindex(state, index);
        switch (lua_type(state, index)) {
        case LUA_TNIL:
            return result;
        case LUA_TBOOLEAN:
            return detail::toValue(bool(lua_toboolean(state, index)));
        case LUA_TNUMBER:
            return detail::toValue(lua_tonumber(state, index));
        case LUA_TSTRING: {
            size_t length = 0;
            const auto *bytes = lua_tolstring(state, index, &length);
            return detail::toValue(QByteArray(bytes, qsizetype(length)));
        }
        case LUA_TTABLE: {
            const void *identity = lua_topointer(state, index);
            if (tables.contains(identity)) {
                throw ScriptException(
                    Exception::InvalidArgument,
                    QStringLiteral("Cyclic table cannot be copied"));
            }
            tables.insert(identity);
            result.kind = Value::Kind::Table;
            lua_pushnil(state);
            while (lua_next(state, index)) {
                auto key = readValue(state, -2, tables, depth + 1);
                auto value = readValue(state, -1, tables, depth + 1);
                result.entries.append(
                    qMakePair(std::move(key), std::move(value)));
                lua_pop(state, 1);
            }
            tables.remove(identity);
            return result;
        }
        default:
            if (readObject(state, index, result.object)) {
                if (!result.object.pointer || !result.object.type.rtti) {
                    throw ScriptException(Exception::TypeMismatch);
                }
                result.kind = Value::Kind::Object;
                return result;
            }
            throw ScriptException(Exception::TypeMismatch);
        }
    }

    void pushValue(lua_State *state, const Value &value, int depth) {
        if (depth > 64 || !lua_checkstack(state, 4)) {
            throw ScriptException(Exception::InvalidArgument);
        }
        if (m_codec.pushValue && m_codec.pushValue(state, value)) {
            return;
        }
        switch (value.kind) {
        case Value::Kind::Nil:
            lua_pushnil(state);
            break;
        case Value::Kind::Boolean:
            lua_pushboolean(state, value.boolean);
            break;
        case Value::Kind::Signed:
            if (value.signedNumber < -MaxSafeInteger ||
                value.signedNumber > MaxSafeInteger) {
                throw ScriptException(
                    Exception::TypeMismatch,
                    QStringLiteral("Integer exceeds Luau's safe number range"));
            }
            lua_pushnumber(state, double(value.signedNumber));
            break;
        case Value::Kind::Unsigned:
            if (value.unsignedNumber > quint64(MaxSafeInteger)) {
                throw ScriptException(
                    Exception::TypeMismatch,
                    QStringLiteral("Integer exceeds Luau's safe number range"));
            }
            lua_pushnumber(state, double(value.unsignedNumber));
            break;
        case Value::Kind::Number:
            lua_pushnumber(state, value.number);
            break;
        case Value::Kind::Bytes:
            lua_pushlstring(state, value.bytes.constData(),
                            size_t(value.bytes.size()));
            break;
        case Value::Kind::Utf8Text:
        case Value::Kind::Object: {
            if (!value.object.pointer || !value.object.type.rtti) {
                throw ScriptException(Exception::TypeMismatch);
            }
            if (m_codec.push) {
                int top = lua_gettop(state);
                bool handled = m_codec.push(state, value.object);
                if (lua_gettop(state) != top + (handled ? 1 : 0)) {
                    throw ScriptException(
                        Exception::RegistrationFailed,
                        QStringLiteral(
                            "Object writer violated its stack contract"));
                }
                if (handled) {
                    break;
                }
            }
            const auto scope = classScope(value.object.type);
            if (scope == invalidScope) {
                throw ScriptException(
                    Exception::TypeMismatch,
                    QStringLiteral("No binding registered for object type"));
            }
            auto *memory = lua_newuserdatadtor(
                state, sizeof(ObjectValue), [](lua_State *, void *data) {
                    static_cast<ObjectValue *>(data)->~ObjectValue();
                });
            new (memory) ObjectValue(value.object);
            lua_getref(state, get(scope).metatable);
            lua_setmetatable(state, -2);
            break;
        }
        case Value::Kind::Sequence:
            lua_createtable(state, int(value.sequence.size()), 0);
            for (qsizetype index = 0; index < value.sequence.size(); ++index) {
                pushValue(state, value.sequence[index], depth + 1);
                lua_rawseti(state, -2, int(index + 1));
            }
            break;
        case Value::Kind::Table:
            lua_createtable(state, 0, int(value.entries.size()));
            for (const auto &entry : value.entries) {
                if (entry.first.kind == Value::Kind::Nil ||
                    (entry.first.kind == Value::Kind::Number &&
                     std::isnan(entry.first.number))) {
                    throw ScriptException(Exception::TypeMismatch);
                }
                const auto &key = entry.first;
                if (key.kind == Value::Kind::Object && key.object.pointer &&
                    sameType(key.object.type, typeInfo<QString>())) {
                    const auto *text =
                        static_cast<const QString *>(key.object.pointer);
                    const auto utf8 = text->toUtf8();
                    lua_pushlstring(state, utf8.constData(),
                                    size_t(utf8.size()));
                } else {
                    pushValue(state, key, depth + 1);
                }
                pushValue(state, entry.second, depth + 1);
                lua_rawset(state, -3);
            }
            break;
        }
    }

    ScopeId findMember(ScopeId scope, const QString &name,
                       ObjectValue *receiver) {
        const auto &record = get(scope);
        if (record.functions.contains(name) ||
            record.properties.contains(name)) {
            return scope;
        }
        for (const auto &base : record.bases) {
            auto converted = receiver ? *receiver : ObjectValue{};
            if (receiver) {
                converted.pointer = base.cast(converted.pointer);
                converted.type = base.type;
            }
            auto found = findMember(classScope(base.type), name,
                                    receiver ? &converted : nullptr);
            if (found != invalidScope) {
                if (receiver) {
                    *receiver = std::move(converted);
                }
                return found;
            }
        }
        return invalidScope;
    }

    bool castReceiver(ObjectValue &receiver, ScopeId target) {
        if (sameType(receiver.type, get(target).type)) {
            return true;
        }
        const auto scope = classScope(receiver.type);
        if (scope == invalidScope) {
            return false;
        }
        for (const auto &base : get(scope).bases) {
            auto converted = receiver;
            converted.type = base.type;
            converted.pointer = base.cast(receiver.pointer);
            if (castReceiver(converted, target)) {
                receiver = std::move(converted);
                return true;
            }
        }
        return false;
    }

    int invoke(lua_State *state, const QList<Callable> &overloads,
               const ObjectValue &receiver, int first) {
        QList<Value> arguments;
        QSet<const void *> tables;
        const int top = lua_gettop(state);
        for (int index = first; index <= top; ++index) {
            arguments.append(readValue(state, index, tables, 0));
        }
        for (int attempt = 0; attempt < 3; ++attempt) {
            for (const auto &callable : overloads) {
                if (callable->accepts(arguments)) {
                    auto result = callable->invoke(receiver, arguments);
                    if (callable->returnsVoid()) {
                        return 0;
                    }
                    pushValue(state, result, 0);
                    return 1;
                }
            }
            if (attempt == 2 || !m_codec.adaptArguments) {
                break;
            }
            // Let native argument types win before trying UTF-8 conversion.
            m_codec.adaptArguments(arguments, attempt == 1);
        }
        throw ScriptException(Exception::TypeMismatch,
                              QStringLiteral("No matching overload"));
    }

    int execute(lua_State *state, const Closure &closure) {
        checkThread();
        if (closure.operation == Operation::Call) {
            ObjectValue receiver;
            int first = 1;
            auto scope = closure.scope;
            if (closure.instance) {
                if (!readObject(state, 1, receiver)) {
                    detail::conversionError();
                }
                if (!castReceiver(receiver, scope)) {
                    detail::conversionError();
                }
                first = 2;
            }
            return invoke(state,
                          get(scope).functions.value(closure.name).overloads,
                          receiver, first);
        }

        if (lua_type(state, 2) != LUA_TSTRING) {
            detail::conversionError();
        }
        const QString name = QString::fromUtf8(lua_tostring(state, 2));
        ObjectValue receiver;
        auto scope = closure.scope;
        if (closure.instance && !readObject(state, 1, receiver)) {
            detail::conversionError();
        }
        if (closure.instance && !castReceiver(receiver, scope)) {
            detail::conversionError();
        }
        scope = findMember(scope, name, closure.instance ? &receiver : nullptr);
        if (scope != invalidScope) {
            const auto &record = get(scope);
            auto property = record.properties.constFind(name);
            if (property != record.properties.cend() &&
                (!record.isClass || property->isStatic != closure.instance)) {
                if (closure.operation == Operation::Index) {
                    return invoke(state, {property->getter}, receiver, 3);
                }
                if (!property->setter) {
                    throw ScriptException(
                        Exception::InvalidArgument,
                        QStringLiteral("Property is read-only"));
                }
                return invoke(state, {property->setter}, receiver, 3);
            }
            auto function = record.functions.constFind(name);
            if (function != record.functions.cend() && !function->isStatic &&
                closure.instance && closure.operation == Operation::Index) {
                auto *memory = lua_newuserdatadtor(
                    state, sizeof(Closure), [](lua_State *, void *data) {
                        static_cast<Closure *>(data)->~Closure();
                    });
                new (memory)
                    Closure{m_control, scope, name, Operation::Call, true};
                lua_pushcclosure(state, &dispatch, "C++ method", 1);
                return 1;
            }
        }
        if (closure.operation == Operation::Index) {
            lua_pushnil(state);
            return 1;
        }
        if (!closure.instance && !get(closure.scope).isClass &&
            scope == invalidScope) {
            lua_pushvalue(state, 2);
            lua_pushvalue(state, 3);
            lua_rawset(state, 1);
            return 0;
        }
        throw ScriptException(Exception::InvalidArgument,
                              QStringLiteral("Unknown or read-only member"));
    }

    static int dispatch(lua_State *state) {
        const int top = lua_gettop(state);
        auto *closure =
            static_cast<Closure *>(lua_touserdata(state, lua_upvalueindex(1)));
        try {
            if (!closure->control->engine) {
                throw ScriptException(
                    Exception::InvalidScope,
                    QStringLiteral("Binding engine has been destroyed"));
            }
            return closure->control->engine->execute(state, *closure);
        } catch (const ScriptException &error) {
            lua_settop(state, top);
            auto bytes = error.getErrorString().toUtf8();
            lua_pushlstring(state, bytes.constData(), size_t(bytes.size()));
        } catch (const std::exception &error) {
            const QByteArray message(error.what());
            lua_settop(state, top);
            lua_pushlstring(state, message.constData(), size_t(message.size()));
        } catch (...) {
            lua_settop(state, top);
            lua_pushliteral(state, "C++ binding failed");
        }
        lua_error(state);
    }

    lua_State *m_state;
    ObjectCodec m_codec;
    QThread *m_thread;
    std::shared_ptr<Control> m_control;
    QHash<ScopeId, Scope> m_scopes;
    QHash<ScopeId, int> m_leases;
    QStringList m_definitionFiles;
    ScopeId m_nextScope = 1;
};

ScriptBindingEngine::ScriptBindingEngine(lua_State *state, ObjectCodec codec)
    : m_impl(std::make_unique<Impl>(state, std::move(codec))) {}

ScriptBindingEngine::~ScriptBindingEngine() = default;

IRegistrationApi &ScriptBindingEngine::registrations() noexcept {
    return *m_impl;
}

void ScriptBindingEngine::collectGarbage() { m_impl->collectGarbage(); }

ScriptSymbolCatalog ScriptBindingEngine::symbolCatalog() const {
    return m_impl->symbolCatalog();
}

QStringList ScriptBindingEngine::definitionFiles() const {
    return m_impl->definitionFiles();
}

void ScriptBindingEngine::registerNamespace(
    const QString &name,
    const std::function<void(ScopeBuilder)> &registration) {
    m_impl->registerNamespace(name, registration);
}

void ScriptBindingEngine::removeNamespace(const QString &name) {
    m_impl->removeNamespace(name);
}

} // namespace WingScriptBind
