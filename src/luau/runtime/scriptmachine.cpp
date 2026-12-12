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

#include "scriptmachine.h"

#include "class/application/startuptrace.h"
#include "class/file/fileutilities.h"
#include "luau/plugin/scriptpluginpackage.h"
#include "luau/scriptbuild.h"
#include "scriptbundleapi.h"
#include SCRIPTMACHINE_LUAU_BINDING

#include <algorithm>
#include <optional>
#include <utility>

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QLibraryInfo>
#include <QMetaEnum>
#include <QScopeGuard>
#include <QScopedValueRollback>
#include <QTcpSocket>
#include <QVersionNumber>

#include "lua.h"
#include "lualib.h"

#include "Luau/CodeGen.h"
#include "Luau/Common.h"
#include "Luau/Compiler.h"
#include "luau/CodeGen/include/Luau/CodeGenOptions.h"

#include "LuaBridge/LuaBridge.h"

#include "class/application/applicationclock.h"
#include "class/application/applicationmode.h"
#include "class/plugin/pluginsystem.h"
#include "class/settings/languagemanager.h"
#include "class/settings/settingmanager.h"
#include "class/settings/thememanager.h"
#include "define.h"
#include "luau/lsp/luaulanguageserver.h"
#include "luau/luauinspector.h"
#include "luau/luauutil.h"
#include "luau/plugin/pluginiodevice.h"
#include "luau/textarguments.h"
#include "luau/wingluaurequire.h"
#include "scriptexecution.h"
#include "utilities.h"

extern "C" {
int luaopen_cffi(lua_State *L);
}

LUAU_FASTFLAG(LuauCyclicRequireShortCircuit)

namespace {
void pushVersion(lua_State *state, const QString &text) {
    const auto version = QVersionNumber::fromString(text);
    lua_newtable(state);
    const auto utf8 = text.toUtf8();
    lua_pushlstring(state, utf8.constData(), size_t(utf8.size()));
    lua_setfield(state, -2, "string");
    lua_pushinteger(state, version.majorVersion());
    lua_setfield(state, -2, "major");
    lua_pushinteger(state, version.minorVersion());
    lua_setfield(state, -2, "minor");
    lua_pushinteger(state, version.microVersion());
    lua_setfield(state, -2, "patch");
    lua_setreadonly(state, -1, true);
}

WingHex::StandardIcon checkedStandardIcon(int id) {
    if (ApplicationMode::headless() ||
        !qobject_cast<QApplication *>(QCoreApplication::instance())) {
        throw std::runtime_error("Standard icons require an available GUI");
    }
    const auto enumeration = QMetaEnum::fromType<WingHex::StandardIcon>();
    if (enumeration.valueToKey(id) == nullptr) {
        throw std::runtime_error("Unknown standard icon ID");
    }
    return static_cast<WingHex::StandardIcon>(id);
}

qtluau::VariantBox scriptStandardIcon(int id) {
    const auto icon = checkedStandardIcon(id);
    return {QVariant::fromValue(ThemeManager::instance().standardIcon(icon))};
}

qtluau::VariantBox scriptStandardPixmap(int id) {
    const auto icon = checkedStandardIcon(id);
    return {QVariant::fromValue(ThemeManager::instance().standardPixmap(icon))};
}

qtluau::QtArgument<QByteArray> scriptStandardIconData(int id) {
    const auto icon = checkedStandardIcon(id);
    return {ThemeManager::instance().standardIconData(icon)};
}

void watchScriptSocket(qtluau::QtArgument<QTcpSocket *> argument) {
    auto *socket = argument.value;
    if (socket != nullptr) {
        QObject::connect(socket, &QTcpSocket::disconnected, socket,
                         &QObject::deleteLater, Qt::UniqueConnection);
    }
}

qtluau::QtArgument<QUrl> scriptFileUrl(qtluau::QtArgument<QString> path) {
    return {WingHex::fileUrl(path.value)};
}

qtluau::QtArgument<QUrl> scriptDeviceUrl(qtluau::QtArgument<QString> extension,
                                         qtluau::QtArgument<QString> path) {
    return {WingHex::deviceUrl(extension.value, path.value)};
}

qtluau::QtArgument<QUrl> scriptWorkspaceUrl(qtluau::QtArgument<QString> path) {
    return {WingHex::workspaceUrl(path.value)};
}

qtluau::QtArgument<QString> decodeUtf8(qtluau::QtArgument<QByteArray> data) {
    return {QString::fromUtf8(data.value)};
}

QColor scriptGetColor(qtluau::QtArgument<QString> caption,
                      qtluau::QtArgument<QWidget *> parent) {
    return PluginSystem::instance().dlgGetColor(nullptr, caption.value,
                                                parent.value);
}

int callTextBuiltin(lua_State *state) {
    const auto &spec =
        BuiltinTextArguments[lua_tointeger(state, lua_upvalueindex(2))];
    const auto original = lua_tocfunction(state, lua_upvalueindex(1));
    // Successful assertions return every original argument, including userdata.
    if (spec.onFailure && lua_toboolean(state, 1)) {
        return original(state);
    }
    const int top = lua_gettop(state);
    const int last = spec.last ? std::min(spec.last, top) : top;
    for (int index = spec.first; index <= last; ++index) {
        if (lua_type(state, index) != LUA_TUSERDATA) {
            continue;
        }
        const auto value = luabridge::LuaRef::fromStack(state, index);
        if (value.isInstance<qtluau::QtValueRef<QString>>()) {
            const auto text = qtluau::qtFromLua<std::string>(value);
            lua_pushlstring(state, text.data(), text.size());
            lua_replace(state, index);
        }
    }
    return original(state);
}

void registerTextBuiltins(lua_State *state) {
    int index = 0;
    for (const auto &spec : BuiltinTextArguments) {
        const int top = lua_gettop(state);
        if (spec.library) {
            lua_getglobal(state, spec.library);
        }
        const int table = spec.library ? -1 : LUA_GLOBALSINDEX;
        lua_getfield(state, table, spec.function);
        // These non-yielding library functions have no captured state. Calling
        // them in the same frame preserves errors, varargs and multiple
        // results.
        if (lua_iscfunction(state, -1) && !lua_getupvalue(state, -1, 1)) {
            lua_pushinteger(state, index);
            lua_pushcclosure(state, callTextBuiltin, spec.function, 2);
            lua_setfield(state, spec.library ? -2 : LUA_GLOBALSINDEX,
                         spec.function);
        }
        lua_settop(state, top);
        ++index;
    }
}

void registerStandardLibrary(lua_State *state, WingLuauRequire &require,
                             bool ui) {
    registerTextBuiltins(state);

    luabridge::getGlobalNamespace(state)
        .beginNamespace("winghex")
        .addFunction("decode_utf8", &decodeUtf8)
        .addFunction("standard_icon", &scriptStandardIcon)
        .addFunction("standard_pixmap", &scriptStandardPixmap)
        .addFunction("standard_icon_data", &scriptStandardIconData)
        .addFunction("get_color", &scriptGetColor)
        .addFunction("file_url", &scriptFileUrl)
        .addFunction("device_url", &scriptDeviceUrl)
        .addFunction("workspace_url", &scriptWorkspaceUrl)
        .addFunction("release_socket_on_disconnect", &watchScriptSocket)
        .endNamespace();
    lua_getglobal(state, "winghex");
    lua_pushboolean(state, ui);
    lua_rawsetfield(state, -2, "guiAvailable");
    lua_newtable(state);
    lua_newtable(state);
    lua_pushliteral(state, APP_NAME);
    lua_setfield(state, -2, "name");
    lua_pushliteral(state, "wingsummer");
    lua_setfield(state, -2, "author");
    pushVersion(state, QStringLiteral(WINGHEX_VERSION));
    lua_setfield(state, -2, "version");
    lua_setreadonly(state, -1, true);
    lua_setfield(state, -2, "app");
    lua_newtable(state);
    pushVersion(state, QLibraryInfo::version().toString());
    lua_setfield(state, -2, "version");
    lua_setreadonly(state, -1, true);
    lua_setfield(state, -2, "qt");
    const auto locale =
        LanguageManager::instance().defaultLocale().bcp47Name().toUtf8();
    lua_pushlstring(state, locale.constData(), size_t(locale.size()));
    lua_setfield(state, -2, "locale");
    lua_setreadonly(state, -1, true);
    lua_rawsetfield(state, -2, "env");
    lua_newtable(state);
    const auto enumeration = QMetaEnum::fromType<WingHex::StandardIcon>();
    for (int index = 0; index < enumeration.keyCount(); ++index) {
        lua_pushinteger(state, enumeration.value(index));
        lua_setfield(state, -2, enumeration.key(index));
    }
    lua_setreadonly(state, -1, true);
    lua_rawsetfield(state, -2, "StandardIcon");
    installScriptBundleApi(state);
    lua_setreadonly(state, -1, true);
    if (!require.registerBuiltinValue("winghex")) {
        throw std::runtime_error("Cannot register winghex host module");
    }
    lua_pop(state, 1);
    lua_pushnil(state);
    lua_setglobal(state, "winghex");
}

class DbgStackPusher {
public:
    DbgStackPusher(lua_State *L) : m_state(L) {
        auto &m = ScriptMachine::instance();
        auto thd = m.contextData(m_state);
        if (thd == nullptr) {
            return;
        }
        auto bridge = thd->debugger;
        if (bridge == nullptr) {
            return;
        }
        bridge->pushThreadStack(m_state);
    }

    ~DbgStackPusher() {
        auto &m = ScriptMachine::instance();
        auto thd = m.contextData(m_state);
        if (thd == nullptr) {
            return;
        }
        auto bridge = thd->debugger;
        if (bridge == nullptr) {
            return;
        }
        bridge->popThreadStack();
    }

private:
    lua_State *m_state;
};

} // namespace

bool ScriptMachine::init(WingScriptBind::ScriptBindingEngine::ObjectCodec codec,
                         ScriptRuntimeOptions options) {
    if (isInited()) {
        return true;
    }

    m_runtimeOptions = options;
    qRegisterMetaType<MessageInfo>();

    FFlag::LuauCyclicRequireShortCircuit.value = true;

    m_main = luaL_newstate();
    if (m_main == nullptr) {
        return false;
    }
    auto cleanup = qScopeGuard([this] { destoryMachine(); });
    try {
        if (!configureEngine(m_main, std::move(codec))) {
            return false;
        }
    } catch (const std::exception &error) {
        qCritical("Script binding initialization failed: %s", error.what());
        return false;
    } catch (...) {
        qCritical("Script binding initialization failed");
        return false;
    }

    // only REPL thread can be reused, other threads should be re-created
    // when needed
    auto interIdx = consoleModeIdx(ConsoleMode::Interactive);
    auto &l = m_ctx[interIdx];
    auto s = lua_newthread(m_main);
    if (s == nullptr) {
        return false;
    }

    auto id = lua_ref(m_main, -1);
    if (id == LUA_REFNIL) {
        return false;
    }
    lua_pop(m_main, 1);
    l.state = s;
    l.refID = id;

    for (auto i = 0; i < ConsoleModeCount; i++) {
        auto &l = m_ctx[i];
        auto d = &m_tdata[i];
        d->mode = ConsoleMode(i + 1);
        d->parent = &l;
        l.data = d;
    }

    auto d = &m_tdata[interIdx];
    lua_setthreaddata(s, d);
    luaL_sandboxthread(s);

    // config callbacks
    auto &&cbs = lua_callbacks(m_main);
    cbs->interrupt = ScriptMachine::onLuauInterrupt;
    cbs->userthread = ScriptMachine::onLuauThreadCreated;

    // init inspect options
    m_printOptions.setMode(InspectMode::Pretty);
    m_printOptions.depth = 8;
    m_printOptions.maxItems = 50;
    m_printOptions.quoteString = false;

    if (m_runtimeOptions.debugger) {
        m_debugger = new LuauDebugger;
        m_debugger->pushThreadStack(m_main);
    }

    m_regcalls.resize(ConsoleModeCount, {});

    m_inited = true;
    cleanup.dismiss();
    return true;
}

void ScriptMachine::finishScriptRegistration() {
    if (!m_inited || !m_bindings) {
        throw WingScriptBind::ScriptException(
            WingScriptBind::Exception::InvalidScope);
    }
    if (QThread::currentThread() != qApp->thread()) {
        throw WingScriptBind::ScriptException(
            WingScriptBind::Exception::WrongThread);
    }
    if (m_scriptRegistrationFinished) {
        return;
    }

    luaL_sandbox(m_main);

    if (!m_runtimeOptions.languageServer) {
        m_scriptRegistrationFinished = true;
        return;
    }

    StartupTrace::PhaseTimer startupPhases;
    // setup language server
    auto &lsp = LuauLanguageServer::instance();
    LuauLanguageServer::InitializationOptions opts;
    opts.defaultMode = Luau::Mode::Nonstrict;
    opts.pluginSymbols = m_bindings->symbolCatalog();
    const auto &ropts = m_luaReq.options();
    opts.readCfgRoots = {ropts.userRoot, ropts.systemRoot};
    opts.scriptStoreRoots = ropts.scriptStoreRoots;
    opts.userModuleRoot = ropts.userRoot;
    opts.systemModuleRoot = ropts.systemRoot;
    opts.systemModuleNames = {
#include "system_module_names.inc"
    };
    opts.definitionsFiles = ScriptMachineBindings::definitions();
    opts.pluginDefinitionFiles = m_bindings->definitionFiles();
    opts.builtinModuleFiles = builtinModuleDefinitionFiles();
    opts.symbolCatalogFile =
        QStringLiteral(":/winghex/luau/symbols/WingLuauBind_symbols.json");
    const QDir appDirectory(QCoreApplication::applicationDirPath());
    opts.symbolDefinitionDirectory = appDirectory.absoluteFilePath(
        QStringLiteral(WINGHEX_LUAU_DEFINITIONS_DIR));
    startupPhases.checkpoint("scripting.lsp_options");
    lsp.initialize(opts);
    startupPhases.checkpoint("scripting.lsp_initialize");

    m_scriptRegistrationFinished = true;
}

void ScriptMachine::registerPluginNamespace(WingHex::IWingPluginBase *plugin,
                                            const QString &id) {
    m_bindings->registerNamespace(id,
                                  [plugin](WingScriptBind::ScopeBuilder scope) {
                                      plugin->onRegisterScriptService(scope);
                                  });
    if (m_runtimeOptions.languageServer) {
        LuauLanguageServer::instance().setDevelopmentDefinitions(
            m_bindings->definitionFiles(), m_bindings->symbolCatalog());
    }
}

void ScriptMachine::removePluginNamespace(const QString &id) {
    m_bindings->removeNamespace(id);
    if (m_runtimeOptions.languageServer) {
        LuauLanguageServer::instance().setDevelopmentDefinitions(
            {}, m_bindings->symbolCatalog());
    }
}

void ScriptMachine::finishPluginSession(const QString &fileName,
                                        const QString &error) {
    const auto result = m_pluginStopRequested ? ExecutionResult::Aborted
                        : error.isEmpty()     ? ExecutionResult::Success
                                              : ExecutionResult::Failed;
    MessageInfo info;
    info.mode = Scripting;
    info.section = fileName;
    info.type = result == ExecutionResult::Failed ? MessageType::Error
                                                  : MessageType::ExecInfo;
    info.message = result == ExecutionResult::Failed ? error
                   : result == ExecutionResult::Aborted
                       ? tr("Plugin stopped.")
                       : tr("Plugin finished.");
    outputMessage(info);
    m_pluginSession = false;
    m_pluginDebug = false;
    auto finished = std::exchange(m_pluginFinished, {});
    if (finished) {
        finished(result);
    }
    Q_EMIT sigOnPluginSessionStopped();
}

bool ScriptMachine::isInited() const { return m_inited; }

bool ScriptMachine::scriptRegistrationFinished() const noexcept {
    return m_scriptRegistrationFinished;
}

WingScriptBind::IScriptEngine *ScriptMachine::scriptEngine() const noexcept {
    return m_bindings.get();
}

bool ScriptMachine::isRunning(ConsoleMode mode) const {
    Q_ASSERT(mode > Console_Begin && mode < Console_End);
    if (mode == Scripting && m_pluginSession) {
        return true;
    }
    return mode == Background ? activeBackgroundTasks() > 0
                              : context(mode)->isRunning;
}

bool ScriptMachine::configureEngine(
    lua_State *L, WingScriptBind::ScriptBindingEngine::ObjectCodec codec) {
    if (L == nullptr) {
        return false;
    }

    qtluau::LuaCallbackHooks hooks;
    hooks.schedule = [this](qtluau::LuaCallbackInvocation invocation) {
        auto execution = m_executions.value(invocation.context);
        if (!execution) {
            return false;
        }
        execution->enqueueCallback(std::move(invocation));
        return true;
    };
    hooks.end = [this](const QString &error) {
        if (!error.isEmpty() && m_callbackFailure) {
            m_callbackFailure(error);
        }
    };
    qtluau::setLuaCallbackHooks(L, std::move(hooks));
    qtluau::setLuaContextResolver(L, [](lua_State *state) -> const void * {
        auto *data = lua_getthreaddata(state);
        return data ? data : state;
    });

    WingLuauRequire::Options ropts;
    ropts.configurationRoot = [](lua_State *state) {
        const auto *data = contextData(state);
        if (!data) {
            return QString();
        }
        if (const auto *bundle = data->bundle()) {
            return bundle->rootPath();
        }
        const auto *project = data->project();
        return project ? project->root : QString();
    };
    ropts.onChunkLoaded = &ScriptMachine::compileNativeChunk;
    ropts.compilationOptions = [](lua_State *state) {
        return sourceCompileOptions(state);
    };
    ropts.readonlyBuiltins = m_runtimeOptions.retainContext;
    ropts.moduleCacheKey = [this](lua_State *thread, const QString &key) {
        auto *data = contextData(thread);
        if (data && data->execution) {
            return data->execution->moduleCacheKey(key);
        }
        m_consoleModuleCacheKeys.insert(key.toUtf8());
        return key;
    };
    ropts.awaitModule = [](lua_State *parent, lua_State *module) {
        auto *data = contextData(parent);
        if (!data || !data->execution) {
            return false;
        }
        data->execution->awaitModule(parent, module);
        return true;
    };
    auto lualib = QStringLiteral(WINGHEX_LUAULIB_DIR);

    QDir appDir(QApplication::applicationDirPath());
    ropts.systemRoot = appDir.absoluteFilePath(lualib);
    QDir usrDir(Utilities::getAppDataPath());
    ropts.userRoot = usrDir.absoluteFilePath(QStringLiteral("luaulib"));
    ropts.scriptStoreRoots = {
        appDir.absoluteFilePath(QStringLiteral("scripts")),
        usrDir.absoluteFilePath(QStringLiteral("scripts"))};
    ropts.onLuauFileLoading = &ScriptMachine::onModuleLoading;
    ropts.onLuauFileLoaded = &ScriptMachine::onModuleLoaded;

    if (!m_luaReq.initRequire(L, ropts)) {
        return false;
    }

    luabridge::registerMainThread(L);

    luaL_openlibs(L);

    // register cffi module
    luaopen_cffi(L);
    auto b = m_luaReq.registerBuiltinValue("cffi");
    WING_ASSERT(b);
    lua_pop(L, 1);
    m_luaReq.installRequire();
    m_luaReq.installProxyRequire();

    luabridge::enableExceptions(L);

    m_pluginIoService = std::make_unique<PluginIOService>(
        std::make_shared<PluginIOContext>(), nullptr);
    codec = ScriptMachineBindings::initialize(
        L, std::move(codec), m_luaReq, m_runtimeOptions.ui, *m_pluginIoService);

    registerStandardLibrary(L, m_luaReq, m_runtimeOptions.ui);

    PluginSystem::instance().installAPI(L);

    m_bindings = std::make_unique<WingScriptBind::ScriptBindingEngine>(
        L, std::move(codec));

    if (Luau::CodeGen::isSupported()) {
        Luau::CodeGen::create(L);
    }
    return true;
}

LuauThreadData *ScriptMachine::contextData(lua_State *l) {
    return l ? static_cast<LuauThreadData *>(lua_getthreaddata(l)) : nullptr;
}

constexpr int ScriptMachine::consoleModeIdx(ConsoleMode mode) {
    return mode - 1;
}

int ScriptMachine::__output(MessageType type, lua_State *L) {
    return __outputsep(type, L, ' ');
}

int ScriptMachine::__outputln(MessageType type, lua_State *L) {
    return __outputsep(type, L, '\n');
}

int ScriptMachine::__outputsep(MessageType type, lua_State *L, QChar sep) {
    int n = lua_gettop(L);

    QString msg;
    msg.reserve(256);
    for (int i = 1; i <= n; i++) {
        msg.append(LuauInspector::inspect(L, i, m_printOptions));
        if (i > 1 || sep == '\n') {
            msg.append(sep);
        }
    }

    MessageInfo info;
    info.type = type;
    info.mode = ConsoleMode(contextData(L)->mode);
    info.taskId = contextData(L)->taskId;
    info.message = msg;
    ScriptMachine::instance().outputMessage(info);
    return 0;
}

LuauScheduler *ScriptMachine::createScheduler(LuauThread *context) {
    auto &scheduler =
        m_consoleSchedulers[consoleModeIdx(ConsoleMode(context->data->mode))];
    if (!scheduler) {
        scheduler = std::make_unique<LuauScheduler>(*this, context);
    }
    return scheduler.get();
}

int ScriptMachine::resumeThread(LuauThread *thread, int arguments) {
    Q_ASSERT(!m_executing);
    const QScopedValueRollback executing(m_executing, true);
    auto *execution = thread->data->execution;
    return execution ? execution->resumeThread(thread->state, arguments)
                     : lua_resume(thread->state, nullptr, arguments);
}

void ScriptMachine::destoryMachine() {
    m_pluginSession = false;
    m_pluginDebug = false;
    m_pluginFinished = {};
    m_callbackFailure = {};
    m_backgroundInput = {};
    m_consoleModuleCacheKeys.clear();
    m_inited = false;
    m_scriptRegistrationFinished = false;
    const auto executions = std::exchange(m_executions, {});
    for (auto execution : executions) {
        delete execution;
    }
    for (auto &scheduler : m_consoleSchedulers) {
        scheduler.reset();
    }
    delete m_debugger;
    m_debugger = nullptr;
    for (auto &c : m_ctx) {
        c.destory();
    }
    if (m_main) {
        qtluau::clearLuaCallbacks(m_main);
    }
    m_bindings.reset();
    if (m_main) {
        lua_close(m_main);
    }
    m_main = nullptr;
    m_pluginIoService.reset();
}

QVector<lua_State *> ScriptMachine::getThreadAncestors(lua_State *L) const {
    if (L == nullptr) {
        return {};
    }
    auto thd = contextData(L);
    if (thd) {
        // The LuauDebugger tracks coroutine nesting (m_threadStack), so when a
        // debugger is attached we let it build the chain: running coroutine
        // first, then its resumer, up to the main thread.  This is what the
        // variable registry walks to resolve locals/upvalues.
        auto dbg = thd->debugger;
        if (dbg) {
            return dbg->getThreadAncestors(L);
        }
    }
    return {L, m_main};
}

int ScriptMachine::print(lua_State *L) {
    return __output(MessageType::Print, L);
}

int ScriptMachine::println(lua_State *L) {
    return __outputln(MessageType::Print, L);
}

int ScriptMachine::warnprint(lua_State *L) {
    return __output(MessageType::Warn, L);
}

int ScriptMachine::warnprintln(lua_State *L) {
    return __outputln(MessageType::Warn, L);
}

int ScriptMachine::errprint(lua_State *L) {
    return __output(MessageType::Error, L);
}

int ScriptMachine::errprintln(lua_State *L) {
    return __outputln(MessageType::Error, L);
}

int ScriptMachine::infoprint(lua_State *L) {
    return __output(MessageType::Info, L);
}

int ScriptMachine::infoprintln(lua_State *L) {
    return __outputln(MessageType::Info, L);
}

int ScriptMachine::cowrap(lua_State *L) {
    if (auto *data = contextData(L); data && data->execution) {
        return data->execution->wrapCoroutine(L);
    }
    int top = lua_gettop(L);
    lua_checkstack(L, 1 + top);
    lua_pushvalue(L, lua_upvalueindex(1));
    for (int i = 1; i <= top; ++i) {
        lua_pushvalue(L, i);
    }
    lua_call(L, top, 1);

    if (auto *cl = LuauUtil::getCFunction(L, -1)) {
        (void)cl;
        lua_checkstack(L, 1);
        lua_pushcclosurek(
            L,
            [](lua_State *L) {
                DbgStackPusher _(L);
                return forward(L, lua_upvalueindex(1));
            },
            nullptr, 1, &ScriptMachine::forwardContinuation);
    }
    return 1;
}

int ScriptMachine::coresume(lua_State *L) {
    if (auto *data = contextData(L); data && data->execution) {
        return data->execution->resumeCoroutine(L, lua_upvalueindex(1));
    }
    DbgStackPusher _(L);
    return forward(L, lua_upvalueindex(1));
}

int ScriptMachine::forwardContinuation(lua_State *L, int status) {
    if (status != LUA_OK) {
        lua_error(L);
    }
    return lua_gettop(L);
}

int ScriptMachine::forward(lua_State *L, int index) {
    const int count = lua_gettop(L);
    lua_checkstack(L, 1);
    lua_pushvalue(L, index);
    lua_insert(L, 1);
    lua_call(L, count, LUA_MULTRET);
    return lua_gettop(L);
}

int ScriptMachine::input(lua_State *L) {
    if (ApplicationMode::headless()) {
        luaL_error(L, "Standard input is unavailable in headless mode");
    }
    auto *data = contextData(L);
    luaL_argcheck(
        L, data && data->mode > Console_Begin && data->mode < Console_End, 1,
        "Input requires a script context");
    auto &machine = instance();
    const auto mode = ConsoleMode(data->mode);
    const auto callback =
        machine.m_regcalls.value(consoleModeIdx(mode)).getInputFn;
    QString result;
    try {
        if (data->execution) {
            data->execution->setWaitingInput(true);
        }
        result = data->taskId && machine.m_backgroundInput
                     ? machine.m_backgroundInput(data->taskId)
                 : callback ? callback()
                            : QString();
        if (data->execution) {
            data->execution->setWaitingInput(false);
        }
    } catch (const std::exception &error) {
        luaL_error(L, "%s", error.what());
    }
    if (data->parent && data->parent->requestStop) {
        luaL_error(L, "Script execution was aborted");
    }
    luabridge::LuaRef(L, qtluau::QtValueRef<QString>(result)).push();
    return 1;
}

int ScriptMachine::stringify(lua_State *L) {
    luaL_checkany(L, 1);
    luabridge::LuaRef(L, qtluau::QtValueRef<QString>(
                             LuauInspector::inspect(L, 1, m_printOptions)))
        .push();
    return 1;
}

int ScriptMachine::assertX(lua_State *L) {
    if (!lua_toboolean(L, 1)) {
        const auto text =
            qtluau::qtFromLua<QString>(luabridge::LuaRef::fromStack(L, 2))
                .toUtf8();
        luaL_error(L, "%s", text.constData());
    }
    return 0;
}

int ScriptMachine::debugBreak(lua_State *L) {
    auto *data = contextData(L);
    if (!data || data->mode != Scripting || !data->debugger) {
        luaL_error(L, "debug.set_break requires an active scripting debugger");
    }
    data->debugger->pause();
    return 0;
}

int ScriptMachine::debugElapsedTime(lua_State *L) {
    const auto *data = contextData(L);
    const auto elapsed =
        data ? ApplicationClock::elapsed() - data->startTime : 0;
    qtluau::qtToLua(L, elapsed).push();
    return 1;
}

void ScriptMachine::onLuauInterrupt(lua_State *L, int gc) {
    Q_UNUSED(gc);
    if (L == nullptr) {
        return;
    }

    if (gc >= 0) {
        // we should not interrupt the thread when gc is running, because it may
        // cause crash
        return;
    }

    auto d = contextData(L);
    if (d == nullptr) {
        LuauUtil::throwError(L, "Thread context data not found");
        return;
    }

    if (d->execution) {
        d->execution->interrupt(L);
        return;
    }

    constexpr const auto invalidContextError = "Thread context data is invalid";

    auto lastTime = d->lastInteruptTime;
    if (lastTime < d->startTime) {
        LuauUtil::throwError(L, invalidContextError);
        return;
    }
    auto &sm = instance();
    if ((sm.m_interruptionCheck && sm.m_interruptionCheck()) ||
        (d->parent && d->parent->requestStop)) {
        LuauUtil::throwError(L, "Script execution was aborted");
        return;
    }
    auto nowTime = ApplicationClock::elapsed();
    if (nowTime < lastTime) {
        LuauUtil::throwError(L, invalidContextError);
        return;
    }

    // Only the scheduler invocation can yield for a time slice. A module
    // loaded by synchronous require() runs on a child with the same context.
    if (d->parent && d->parent->state == L && lua_isyieldable(L)) {
        constexpr auto TimeSliceMs = 10;
        if (nowTime - lastTime >= TimeSliceMs) {
            lua_yield(L, 0);
        }
        d->lastInteruptTime = nowTime;
    }
}

void ScriptMachine::onLuauThreadCreated(lua_State *lp, lua_State *L) {
    if (lp) {
        // create
        auto pd = reinterpret_cast<LuauThreadData *>(lua_getthreaddata(lp));
        if (pd) {
            lua_setthreaddata(L, pd);
        }
        luaL_sandboxthread(L);
    } else {
        // destroy
        lua_setthreaddata(L, nullptr);
    }
}

void ScriptMachine::outputMessage(const MessageInfo &info) {
    const auto index = consoleModeIdx(info.mode);
    if (index < 0 || index >= m_regcalls.size()) {
        return;
    }
    // A callback may replace itself while processing UI events.
    const auto print = m_regcalls.at(index).printMsgFn;
    if (print) {
        print(info);
    }
}

void ScriptMachine::outputError(ConsoleMode mode, const QString &message,
                                const QString &section) {
    MessageInfo info;
    info.type = MessageType::Error;
    info.mode = mode;
    info.section = section;
    info.message = message;
    outputMessage(info);
}

void ScriptMachine::executeScript(ConsoleMode mode, const QString &fileName,
                                  bool isInDebug,
                                  const std::function<void(bool)> &onFinished) {
    executeScriptWithResult(mode, fileName, isInDebug,
                            [onFinished](ExecutionResult result) {
                                onFinished(result != ExecutionResult::Busy &&
                                           result != ExecutionResult::Capacity);
                            });
}

namespace {
std::shared_ptr<const LuauProjectContext>
makeProjectContext(const ScriptProject &project,
                   ScriptProjectFiles &&collected) {
    return std::make_shared<LuauProjectContext>(LuauProjectContext{
        project.root, project.metadata, project.options,
        std::move(collected.modules), std::move(collected.resources)});
}

struct ScriptEntry {
    QString path;
    ScriptFileResult file;
};

ScriptEntry readEntry(LuauThreadData &data, const QString &path,
                      const ScriptProjectResult *opened = nullptr) {
    data.scriptContext = std::monostate{};
    const auto kind = ScriptFiles::kind(path);
    if (kind == ScriptFiles::Kind::ScriptBundle) {
        auto bundle = std::make_shared<ScriptPluginPackage>();
        const auto loaded = bundle->load(path);
        if (!loaded) {
            return {path, {{ScriptChunkError::Read, loaded.message, {}}}};
        }
        const auto entry = bundle->entryPath();
        auto file = readScriptFile(entry);
        if (file) {
            data.scriptContext = std::move(bundle);
        }
        return {entry, std::move(file)};
    }
    if (kind == ScriptFiles::Kind::Project) {
        Q_ASSERT(opened);
        if (!*opened || opened->project.kind != QStringLiteral("script")) {
            const auto message =
                *opened ? QStringLiteral("Plugin projects must be packaged")
                        : opened->message;
            return {path, {{ScriptChunkError::Read, message, {}}}};
        }
        const auto &project = opened->project;
        auto collected = ScriptBuild::collect(project);
        if (!collected) {
            return {path, {{ScriptChunkError::Read, collected.message, {}}}};
        }
        auto source = collected.files.take(project.entry);
        data.scriptContext = makeProjectContext(project, std::move(collected));
        return {FileUtilities::filePath(project.root, project.entry),
                {{ScriptChunkError::None, {}, std::move(source)}}};
    }
    if (scriptChunkFormat(path) != ScriptChunkFormat::Source) {
        return {path,
                {{ScriptChunkError::Format,
                  QStringLiteral("Run source files or .wscr bundles; loose "
                                 "bytecode is not executable"),
                  {}}}};
    }
    return {path, readScriptFile(path)};
}
} // namespace

ScriptMachine::ScriptLoadResult
ScriptMachine::loadScript(lua_State *thread, const QString &path,
                          ConsoleMode mode, bool debug, bool native) {
    const auto opened = ScriptFiles::isProject(path)
                            ? std::optional(ScriptBuild::openProject(path))
                            : std::nullopt;
    const auto entry =
        readEntry(*contextData(thread), path, opened ? &*opened : nullptr);
    if (!entry.file) {
        return {ExecutionResult::FileError, {}, entry.file.message};
    }
    return loadChunk(thread, entry.file.bytes, entry.path, entry.file.format,
                     mode, debug, native);
}

ScriptMachine::ScriptLoadResult
ScriptMachine::loadChunk(lua_State *thread, const QByteArray &source,
                         const QString &path, ScriptChunkFormat format,
                         ConsoleMode mode, bool debug, bool native) {
    if (debug && format == ScriptChunkFormat::Bytecode) {
        return {ExecutionResult::Failed,
                {},
                QStringLiteral("Source debugging is unavailable for bytecode")};
    }
    const auto options = sourceCompileOptions(thread, debug);
    const auto loaded = loadScriptChunk(
        thread, source, QStringLiteral("@") + path, format, options);
    if (!loaded) {
        return {ExecutionResult::Failed, {}, loaded.message};
    }
    if (native && Luau::CodeGen::isSupported()) {
        compileNativeChunk(thread);
    }
    return {ExecutionResult::Success, source, {}};
}

bool ScriptMachine::canExecuteScript(ConsoleMode mode, bool debug) const {
    if (!qApp || QThread::currentThread() != qApp->thread()) {
        qWarning("Code must execute on the main thread");
        return false;
    }
    if (!m_main || !m_scriptRegistrationFinished) {
        qWarning("The script engine is not initialized");
        return false;
    }
    if (mode != Scripting && mode != Background) {
        return false;
    }
    if (mode == Scripting && (!context(mode)->data || (debug && !m_debugger))) {
        qWarning("The requested script execution context is unavailable");
        return false;
    }
    return true;
}

void ScriptMachine::executeScriptWithResult(
    ConsoleMode mode, const QString &fileName, bool isInDebug,
    const std::function<void(ExecutionResult)> &onFinished) {
    if (!canExecuteScript(mode, isInDebug)) {
        onFinished(ExecutionResult::Failed);
        return;
    }
    if (mode == Background) {
        const auto created = createBackgroundExecution(
            fileName, ScriptExecution::Lifetime::OneShot);
        if (!created.execution) {
            onFinished(created.result);
            return;
        }
        auto *execution = created.execution;
        observeBackgroundCompletion(execution, onFinished);
        execution->start();
        return;
    }
    if (isRunning(mode)) {
        onFinished(ExecutionResult::Busy);
        return;
    }
    const auto opened = ScriptFiles::isProject(fileName)
                            ? std::optional(ScriptBuild::openProject(fileName))
                            : std::nullopt;
    if (opened) {
        const auto &project = *opened;
        if (project && project.project.kind != QStringLiteral("script")) {
            auto package = std::make_shared<ScriptPluginPackage>();
            const auto loaded = package->loadProject(project.project);
            if (!loaded) {
                outputError(mode, loaded.message, fileName);
                onFinished(ExecutionResult::FileError);
                return;
            }
            m_pluginStopRequested = false;
            m_pluginSession = true;
            m_pluginDebug = isInDebug;
            m_pluginFinished = onFinished;
            // Startup callbacks may pause. Return to the UI first.
            QTimer::singleShot(0, this, [this, package, isInDebug, fileName] {
                if (!m_inited || !m_pluginSession) {
                    return;
                }
                if (m_pluginStopRequested) {
                    finishPluginSession(fileName, {});
                    return;
                }
                auto &plugins = PluginSystem::instance();
                const auto loaded = plugins.startDevelopmentPlugin(
                    package, isInDebug ? m_debugger : nullptr);
                QString startupError;
                if (!loaded) {
                    startupError = loaded.message.isEmpty()
                                       ? tr("Plugin failed.")
                                       : loaded.message;
                    if (!plugins.hasDevelopmentPlugin()) {
                        finishPluginSession(fileName, startupError);
                        return;
                    }
                }
                // Polling starts on the next event loop turn, including cleanup
                // after partial initialization. Prefer the actual Lua error.
                connect(
                    &plugins, &PluginSystem::sigOnDevelopmentPluginStopped,
                    this,
                    [this, fileName, startupError](const QString &error) {
                        finishPluginSession(
                            fileName, error.isEmpty() ? startupError : error);
                    },
                    Qt::SingleShotConnection);
                if (loaded && !m_pluginStopRequested) {
                    MessageInfo info;
                    info.type = MessageType::Info;
                    info.mode = Scripting;
                    info.section = fileName;
                    info.message =
                        !isInDebug
                            ? tr("Plugin loaded.")
                            : tr("Plugin loaded for debugging. Trigger a "
                                 "plugin action to reach a breakpoint.");
                    outputMessage(info);
                }
            });
            return;
        }
    }
    const auto entry =
        readEntry(*context(mode)->data, fileName, opened ? &*opened : nullptr);
    if (!entry.file) {
        outputError(mode, entry.file.message, entry.path);
        onFinished(ExecutionResult::FileError);
        return;
    }
    executeChunkWithResult(mode, entry.file.bytes, entry.path,
                           entry.file.format, isInDebug, onFinished);
}

void ScriptMachine::executeChunk(ConsoleMode mode, const QByteArray &bytes,
                                 const QString &name, ScriptChunkFormat format,
                                 bool debug,
                                 const std::function<void(bool)> &finished) {
    executeChunkWithResult(mode, bytes, name, format, debug,
                           [finished](ExecutionResult result) {
                               finished(result != ExecutionResult::Busy &&
                                        result != ExecutionResult::Capacity);
                           });
}

void ScriptMachine::executeChunkWithResult(
    ConsoleMode mode, const QByteArray &bytes, const QString &fileName,
    ScriptChunkFormat format, bool isInDebug,
    const std::function<void(ExecutionResult)> &onFinished) {
    Q_ASSERT(onFinished);
    if (!canExecuteScript(mode, isInDebug) || fileName.isEmpty()) {
        onFinished(ExecutionResult::Failed);
        return;
    }

    if (mode == Background) {
        const auto created = createBackgroundExecution(
            fileName, ScriptExecution::Lifetime::OneShot);
        if (!created.execution) {
            onFinished(created.result);
            return;
        }
        observeBackgroundCompletion(created.execution, onFinished);
        created.execution->startChunk(bytes, format);
        return;
    }

    auto ctx = context(mode);
    if (isRunning(mode)) {
        onFinished(ExecutionResult::Busy);
        return;
    }

    auto T = lua_newthread(m_main);
    if (T == nullptr) {
        onFinished(ExecutionResult::Failed);
        return;
    }
    auto refID = lua_ref(m_main, -1);
    if (refID == LUA_REFNIL) {
        lua_pop(m_main, 1);
        onFinished(ExecutionResult::Failed);
        return;
    }
    lua_pop(m_main, 1);

    ctx->state = T;
    ctx->refID = refID;
    lua_setthreaddata(T, ctx->data);
    luaL_sandboxthread(T);

    const auto loaded =
        loadChunk(T, bytes, fileName, format, mode, isInDebug, !isInDebug);
    if (loaded.result != ExecutionResult::Success) {
        outputError(mode, loaded.message, fileName);
        ctx->destory();
        onFinished(loaded.result);
        return;
    }
    const auto &source = loaded.source;

    if (mode == Scripting) {
        MessageInfo info;
        info.mode = mode;
        info.section = fileName;
        info.message =
            isInDebug ? tr("Debugging started.") : tr("Script started.");
        outputMessage(info);
    }

    auto d = ctx->data;
    Q_ASSERT(d);
    d->startTime = ApplicationClock::elapsed();
    d->lastInteruptTime = d->startTime;

    if (isInDebug) {
        d->debugger = m_debugger;
        m_debugger->attach(T);
        m_debugger->onLuaFileLoaded(T, fileName, source);
    }

    // collect the handle info
    auto &api = PluginSystem::instance();
    auto handles = api.scriptHandles(T);

    auto runner = createScheduler(ctx);
    QObject::connect(
        runner, &LuauScheduler::sigOnFinished, runner,
        [this, runner, mode, fileName, handles, onFinished](int status) {
            auto &R = m_ctx[consoleModeIdx(mode)];
            auto T = R.state;

            const bool stopped = R.requestStop;
            MessageInfo info;
            info.mode = mode;
            info.section = fileName;
            info.type = MessageType::ExecInfo;
            if (stopped) {
                info.message = tr("Script stopped.");
            } else if (status != LUA_OK) {
                info.type = MessageType::Error;
                info.message = runner->executeError();
                if (info.message.isEmpty()) {
                    info.message =
                        tr("Script failed with status %1.").arg(status);
                }
            } else {
                info.message = tr("Script finished.");
            }
            outputMessage(info);

            auto &dbg = R.data->debugger;
            if (dbg) {
                dbg->detach();
            }

            if (!m_runtimeOptions.retainContext) {
                // Release this execution's handles while its state is alive.
                PluginSystem::instance().cleanScriptHandles(T, handles);
                R.destory();
                // Console contexts retain their existing shared cache policy,
                // without invalidating independently running Background tasks.
                for (const auto &key :
                     std::as_const(m_consoleModuleCacheKeys)) {
                    m_luaReq.clearRequireCacheEntry(key.constData());
                }
                m_consoleModuleCacheKeys.clear();
            }

            onFinished(stopped            ? ExecutionResult::Aborted
                       : status == LUA_OK ? ExecutionResult::Success
                                          : ExecutionResult::Failed);
        },
        Qt::SingleShotConnection);
    runner->start();
}

void ScriptMachine::abortDbgScript(bool discardDeviceDocuments) {
    if (m_pluginSession) {
        m_pluginStopRequested = true;
        const auto stopped = PluginSystem::instance().stopDevelopmentPlugin(
            discardDeviceDocuments);
        if (!stopped) {
            m_pluginStopRequested = false;
            outputError(Scripting, stopped.message, {});
        }
        return;
    }
    if (m_debugger) {
        m_debugger->terminate();
    }
    abortScript(ConsoleMode::Scripting);
}

void ScriptMachine::abortScript(ConsoleMode mode) {
    if (mode == Background) {
        const auto executions = m_executions.values();
        for (auto *execution : executions) {
            execution->stop();
        }
        return;
    }
    auto *thread = context(mode);
    if (!thread->isRunning || thread->requestStop) {
        return;
    }
    thread->requestStop = true;
    qtluau::clearLuaContext(thread->state);
    Q_EMIT sigOnInputCancelled(mode);
}

ScriptMachine &ScriptMachine::instance() {
    static ScriptMachine ins;
    return ins;
}

ScriptMachine::ScriptMachine() {}

ScriptExecution *ScriptMachine::createExecution(const QString &path) {
    return createBackgroundExecution(path, ScriptExecution::Lifetime::Resident)
        .execution;
}

ScriptMachine::BackgroundCreationResult
ScriptMachine::createBackgroundExecution(const QString &path,
                                         ScriptExecution::Lifetime lifetime) {
    if (!m_scriptRegistrationFinished || !m_main || path.isEmpty() ||
        QThread::currentThread() != qApp->thread()) {
        return {};
    }
    if (activeBackgroundTasks() >= MaxBackgroundTasks) {
        return {ExecutionResult::Capacity, nullptr};
    }
    auto *execution =
        new ScriptExecution(*this, path, ++m_nextBackgroundTaskId, lifetime);
    const auto key = execution->contextKey();
    m_executions.insert(key, execution);
    connect(execution, &ScriptExecution::sigOnExecutionStateChanged, this,
            [this, execution](ScriptExecution::State state) {
                Q_EMIT sigOnBackgroundTaskStateChanged(execution->taskId(),
                                                       state);
                Q_EMIT sigOnBackgroundTasksChanged();
            });
    connect(execution, &QObject::destroyed, this, [this, key] {
        m_executions.remove(key);
        Q_EMIT sigOnBackgroundTasksChanged();
    });
    Q_EMIT sigOnBackgroundTasksChanged();
    return {ExecutionResult::Success, execution};
}

int ScriptMachine::activeBackgroundTasks() const {
    int count = 0;
    for (const auto *execution : m_executions) {
        if (execution->active()) {
            ++count;
        }
    }
    return count;
}

ScriptExecution *ScriptMachine::backgroundTask(quint64 taskId) const {
    for (auto *execution : m_executions) {
        if (execution->taskId() == taskId) {
            return execution;
        }
    }
    return nullptr;
}

void ScriptMachine::abortBackgroundTask(quint64 taskId) {
    if (auto *execution = backgroundTask(taskId)) {
        execution->stop();
    }
}

void ScriptMachine::setBackgroundInputHandler(
    std::function<QString(quint64)> handler) {
    m_backgroundInput = std::move(handler);
}

void ScriptMachine::observeBackgroundCompletion(
    ScriptExecution *execution,
    const std::function<void(ExecutionResult)> &onFinished) {
    connect(execution, &ScriptExecution::sigOnExecutionCompleted, execution,
            [execution, onFinished] {
                onFinished(ExecutionResult::Success);
                execution->deleteLater();
            });
    connect(execution, &ScriptExecution::sigOnExecutionStopped, execution,
            [execution, onFinished] {
                onFinished(ExecutionResult::Aborted);
                execution->deleteLater();
            });
    connect(execution, &ScriptExecution::sigOnExecutionFailed, execution,
            [execution, onFinished](ScriptFailure failure, const QString &) {
                onFinished(failure == ScriptFailure::FileError
                               ? ExecutionResult::FileError
                               : ExecutionResult::Failed);
                execution->deleteLater();
            });
}

bool ScriptMachine::registerBuiltin(
    const QString &name, const std::function<void(lua_State *)> &push) {
    if (!m_main || m_scriptRegistrationFinished) {
        return false;
    }
    push(m_main);
    const auto registered = m_luaReq.registerBuiltinValue(name);
    lua_pop(m_main, 1);
    return registered;
}

LuauThread *ScriptMachine::context(ConsoleMode mode) const {
    Q_ASSERT(mode > Console_Begin && mode < Console_End);
    return &m_ctx[consoleModeIdx(mode)];
}

lua_State *ScriptMachine::contextState(ConsoleMode mode) const {
    Q_ASSERT(mode > Console_Begin && mode < Console_End);
    return m_ctx[consoleModeIdx(mode)].state;
}

LuauThreadData *ScriptMachine::contextData(ConsoleMode mode) const {
    auto ctx = contextState(mode);
    return contextData(ctx);
}

void ScriptMachine::registerCallBack(ConsoleMode mode,
                                     const RegCallBacks &callbacks) {
    m_regcalls[consoleModeIdx(mode)] = callbacks;
}

bool ScriptMachine::isDebugMode(ConsoleMode mode) {
    if (mode == Scripting && m_pluginSession) {
        return m_pluginDebug;
    }
    if (mode == Scripting) {
        auto thd = contextData(mode);
        if (thd) {
            return thd->debugger;
        }
    }

    return false;
}

LuauDebugger *ScriptMachine::debugger() const { return m_debugger; }

void ScriptMachine::executeCode(ConsoleMode mode, const QString &code,
                                const std::function<void(bool)> &onFinished) {

    if (QThread::currentThread() != qApp->thread()) {
        qWarning("Code must execute on the main thread");
        onFinished(true);
        return;
    }

    if (m_main == nullptr || !m_scriptRegistrationFinished) {
        qWarning("The script engine is not initialized");
        onFinished(true);
        return;
    }

    if (code.isEmpty()) {
        onFinished(true);
        return;
    }

    if (mode == Background) {
        executeChunk(mode, code.toUtf8(), QStringLiteral("stdin.luau"),
                     ScriptChunkFormat::Source, false, onFinished);
        return;
    }

    auto ctx = context(mode);

    if (isRunning(mode)) {
        onFinished(true);
        return;
    }

    auto T = ctx->state;
    const auto source = code.toUtf8();
    const auto loaded = loadScriptChunk(T, source, QStringLiteral("=stdin"),
                                        ScriptChunkFormat::Source);

    if (!loaded) {
        const auto error = loaded.message;
        if (error.endsWith(QLatin1String("<eof>"))) {
            onFinished(false);
            return;
        }
        outputError(mode, error);
        onFinished(true);
        return;
    }

    auto d = contextData(mode);
    Q_ASSERT(d);
    d->startTime = ApplicationClock::elapsed();
    d->lastInteruptTime = d->startTime;

    auto runner = createScheduler(ctx);
    QObject::connect(
        runner, &LuauScheduler::sigOnFinished, runner,
        [this, runner, mode, onFinished](int status) {
            auto &&R = m_ctx[consoleModeIdx(mode)];
            auto T = R.state;
            if (status == LUA_OK) {
                int n = lua_gettop(T);
                if (n) {
                    luaL_checkstack(T, LUA_MINSTACK,
                                    "too many results to print");
                    lua_getglobal(T, "_PRETTYPRINT");
                    // If _PRETTYPRINT is nil, then use the
                    // standard print function instead
                    if (lua_isnil(T, -1)) {
                        lua_pop(T, 1);
                        lua_getglobal(T, "print");
                    }
                    lua_insert(T, 1);
                    lua_pcall(T, n, 0, 0);
                }
            } else {
                auto error = runner->executeError();
                if (!error.isEmpty()) {
                    error += QStringLiteral("\nstack backtrace:\n");
                    error += QString::fromUtf8(lua_debugtrace(T));
                    outputError(mode, error);
                }
            }
            R.reset();
            onFinished(true);
        },
        Qt::SingleShotConnection);

    runner->start();
}

QHash<QString, QString> ScriptMachine::builtinModuleDefinitionFiles() {
    auto files = bindings::moduleFiles();
    const QDir appDir(QCoreApplication::applicationDirPath());
    const QDir directory(
        appDir.absoluteFilePath(QStringLiteral(WINGHEX_LUAU_DEFINITIONS_DIR)));
#include "host_module_definitions.inc"
    return files;
}

void ScriptMachine::installStandardLibrary(lua_State *state,
                                           WingLuauRequire &require, bool ui) {
    registerStandardLibrary(state, require, ui);
}

Luau::CompileOptions ScriptMachine::sourceCompileOptions(lua_State *state,
                                                         bool debug) {
    Luau::CompileOptions options;
    const auto *data = contextData(state);
    if (data) {
        if (const auto *project = data->project()) {
            options = project->options;
        } else if (const auto *bundle = data->bundle()) {
            const auto build =
                bundle->metadata().value(QStringLiteral("build")).toObject();
            options.optimizationLevel =
                build.value(QStringLiteral("optimizationLevel")).toInt(1);
            options.debugLevel =
                build.value(QStringLiteral("debugLevel")).toInt(1);
        }
    }
    if (debug || (data && data->debugger)) {
        options.optimizationLevel = 1;
        options.debugLevel = 2;
    }
    return options;
}

void ScriptMachine::compileNativeChunk(lua_State *state) {
    const auto *data = contextData(state);
    if ((data && data->debugger) || !Luau::CodeGen::isSupported()) {
        return;
    }
    Luau::CodeGen::CompilationOptions options;
    options.flags = Luau::CodeGen::CodeGen_OnlyNativeModules;
    const auto result = Luau::CodeGen::compile(state, -1, options);
    if (result.result != Luau::CodeGen::CodeGenCompilationResult::Success &&
        result.result !=
            Luau::CodeGen::CodeGenCompilationResult::NotNativeModule &&
        result.result !=
            Luau::CodeGen::CodeGenCompilationResult::NothingToCompile) {
        qWarning("Native compilation failed; using the interpreter");
    }
}

void ScriptMachine::onModuleLoaded(lua_State *module, const QString &path,
                                   const QByteArray &source) {
    const auto *data = contextData(module);
    if (data && data->debugger) {
        data->debugger->onLuaFileLoaded(module, path, source);
    }
}

bool ScriptMachine::onModuleLoading(lua_State *caller, lua_State *module,
                                    const QString &path,
                                    const QByteArray &source,
                                    ScriptChunkFormat format) {

    Q_UNUSED(source);
    auto data = contextData(caller);
    if (data == nullptr) {
        return false;
    }

    // set the thread data for the new thread
    lua_setthreaddata(module, data);

    if (const auto *bundle = data->bundle()) {
        const auto root = bundle->rootPath();
        if (FileUtilities::containsPath(root, path)) {
            return bundle->isModule(
                FileUtilities::relativeFilePath(root, path));
        }
        return format != ScriptChunkFormat::Bytecode;
    }
    if (format == ScriptChunkFormat::Bytecode) {
        return false;
    }
    if (const auto *project = data->project();
        project && FileUtilities::containsPath(project->root, path)) {
        return project->modules.contains(
            FileUtilities::relativeFilePath(project->root, path));
    }
    return true;
}
