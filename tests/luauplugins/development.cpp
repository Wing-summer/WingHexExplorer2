// Copyright (C) 2026 WingSummer SPDX-License-Identifier: AGPL-3.0-only
#include <algorithm>
#include <cstdio>
#include <stdexcept>

#include <QAbstractButton>
#include <QApplication>
#include <QCommandLineParser>
#include <QDialog>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPointer>
#include <QSplitter>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <QToolButton>

#include "QWingRibbon/ribbon.h"
#include "WingPlugin/binding/builder.h"

#include "class/application/applicationmode.h"
#include "class/application/uiservices.h"
#include "class/plugin/pluginsystem.h"
#include "control/editor/scripteditor.h"
#include "dialog/mainwindow.h"
#include "dialog/scriptingdialog.h"
#include "dialog/settingdialog.h"
#include "luau/plugin/scriptplugin.h"
#include "luau/runtime/scriptmachine.h"
#include "luau/scriptbuild.h"
#include "model/idbtreemodel.h"
#include "settings/diffsettingdialog.h"
#include "settings/editorsettingdialog.h"
#include "settings/lspsettingdialog.h"
#include "settings/othersettingsdialog.h"
#include "settings/qeditconfig.h"
#include "settings/scriptsettingdialog.h"

namespace {
void require(bool condition, const char *message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

void writeFile(const QString &path, const QByteArray &source) {
    QFile file(path);
    require(file.open(QIODevice::WriteOnly) &&
                file.write(source) == source.size(),
            "Cannot write fixture");
}

bool waitUntil(const std::function<bool()> &condition) {
    QElapsedTimer timer;
    timer.start();
    while (!condition() && timer.elapsed() < 8000) {
        QApplication::processEvents();
        QThread::msleep(5);
    }
    return condition();
}

void dismissDialogs() {
    for (auto *widget : QApplication::topLevelWidgets()) {
        if (auto *dialog = qobject_cast<QDialog *>(widget);
            dialog && dialog->isVisible()) {
            dialog->reject();
        }
    }
}

void verifyMergedSettings(MainWindow *host, SettingDialog *settings,
                          QListWidget *pages) {
    Q_ASSERT(host);
    Q_ASSERT(settings);
    Q_ASSERT(pages);
    const QStringList scriptPages{
        ScriptSettingDialog::PageId, QEditConfig::EditorPageId,
        QEditConfig::ConsolePageId, LspSettingDialog::PageId};
    const auto ids = settings->pageIds();
    const auto first = ids.indexOf(scriptPages.first());
    require(first >= 0 && ids.mid(first, scriptPages.size()) == scriptPages,
            "Application settings do not contain the script pages together");

    auto *ribbon = host->findChild<Ribbon *>();
    require(ribbon, "Host Ribbon is missing");
    QWidget *settingsTab = nullptr;
    for (int index = 0; index < ribbon->count(); ++index) {
        if (ribbon->tabText(index) == MainWindow::tr("Settings")) {
            settingsTab = ribbon->widget(index);
            break;
        }
    }
    require(settingsTab, "Host settings Ribbon tab is missing");
    const auto hostButtons = settingsTab->findChildren<QToolButton *>();
    for (const auto &shortcut : {qMakePair(EditorSettingDialog::pageTitle(),
                                           EditorSettingDialog::PageId),
                                 qMakePair(DiffSettingDialog::pageTitle(),
                                           DiffSettingDialog::PageId)}) {
        const auto button = std::find_if(
            hostButtons.cbegin(), hostButtons.cend(),
            [&shortcut](const QToolButton *candidate) {
                return candidate->accessibleName() == shortcut.first;
            });
        require(button != hostButtons.cend(),
                "Hex settings shortcut is missing");
        QTimer::singleShot(50, host, dismissDialogs);
        (*button)->click();
        require(host->findChildren<SettingDialog *>().size() == 1 &&
                    ids.value(pages->currentRow()) == shortcut.second,
                "Hex settings shortcut did not select the shared page");
    }

    require(QMetaObject::invokeMethod(host, "on_scriptwindow"),
            "Cannot open the hosted script editor");
    auto *editor = host->findChild<ScriptingDialog *>();
    require(editor, "Hosted script editor is missing");
    const auto buttons = editor->findChildren<QToolButton *>();
    const QStringList shortcuts{QEditConfig::editorPageTitle(),
                                QStringLiteral("Console"),
                                QStringLiteral("Luau")};
    for (qsizetype i = 0; i < shortcuts.size(); ++i) {
        auto found =
            std::find_if(buttons.cbegin(), buttons.cend(),
                         [&shortcuts, i](const QToolButton *button) {
                             return button->accessibleName() == shortcuts.at(i);
                         });
        require(found != buttons.cend(), "Script settings shortcut is missing");
        QTimer::singleShot(50, host, dismissDialogs);
        (*found)->click();
        require(host->findChildren<SettingDialog *>().size() == 1 &&
                    pages->currentRow() == first + i + 1,
                "Script settings shortcut did not select the shared page");
    }
    delete editor;
}

void verifyMergedVariables() {
    auto *state = luaL_newstate();
    {
        lua_newtable(state);
        lua_pushnumber(state, 42);
        lua_setfield(state, -2, "value");
        lua_pushvalue(state, -1);
        lua_setglobal(state, "firstAlias");
        lua_setglobal(state, "secondAlias");

        LuauVariableRegistry registry;
        registry.fetchGlobals(state);
        const auto local = LuauVariableRegistry::getLocalScope(state, 0);
        const auto upvalue = LuauVariableRegistry::getUpvalueScope(state, 0);
        const auto global = LuauVariableRegistry::getGlobalScope(state);
        auto localVariables = LuauVariableList::create();
        auto upvalues = LuauVariableList::create();
        lua_pushnumber(state, 1);
        localVariables->append(
            registry.createVariable(state, QStringLiteral("same"), 0));
        lua_pop(state, 1);
        lua_pushnumber(state, 2);
        upvalues->append(
            registry.createVariable(state, QStringLiteral("same"), 0));
        lua_pop(state, 1);
        registry.registerOrUpdateVariables(local, localVariables);
        registry.registerOrUpdateVariables(upvalue, upvalues);

        IDBTreeModel model;
        model.setVariableScopes(&registry, local, upvalue, global);
        require(model.columnCount({}) == 3 && model.rowCount({}) >= 4 &&
                    model.index(0, 0, {}).data().toString() ==
                        QStringLiteral("same") &&
                    model.index(1, 0, {}).data().toString() ==
                        QStringLiteral("same") &&
                    model.index(0, 2, {}).data().toString() ==
                        IDBTreeModel::tr("Local") &&
                    model.index(1, 2, {}).data().toString() ==
                        IDBTreeModel::tr("Upvalue"),
                "Merged debugger scopes lost shadowed variables");
        QModelIndex first;
        QModelIndex second;
        for (int row = 2; row < model.rowCount({}); ++row) {
            const auto index = model.index(row, 0, {});
            const auto name = index.data().toString();
            if (name == QStringLiteral("firstAlias")) {
                first = index;
            } else if (name == QStringLiteral("secondAlias")) {
                second = index;
            }
        }
        require(first.isValid() && second.isValid(),
                "Merged debugger globals are missing");
        const auto firstChild = model.index(0, 0, first);
        const auto secondChild = model.index(0, 0, second);
        require(firstChild.isValid() && secondChild.isValid() &&
                    firstChild != secondChild && firstChild.parent() == first &&
                    secondChild.parent() == second,
                "Shared table fields resolved to the wrong debugger tree path");

        model.setPageSize(1);
        const auto page = model.index(1, 0, {});
        const auto next = model.index(0, 0, page);
        require(model.isProxyNode(page) && next.parent() == page &&
                    next.siblingAtColumn(2).data().toString() ==
                        IDBTreeModel::tr("Upvalue"),
                "Merged debugger pagination lost the variable scope");
        model.resetRoot();
        require(model.rowCount({}) == 0,
                "Debug variables remained after reset");
    }
    lua_close(state);
}

void verifyRegistration() {
    auto *state = luaL_newstate();
    luaL_openlibs(state);
    {
        WingScriptBind::ScriptBindingEngine engine(state);
        luaL_sandbox(state);
        engine.registerNamespace(QStringLiteral(" Session "),
                                 [](WingScriptBind::ScopeBuilder scope) {
                                     scope.addFunction(" value ",
                                                       [] { return 42; });
                                 });
        auto loaded = loadScriptChunk(state, "return Session.value", "=retain",
                                      ScriptChunkFormat::Source);
        require(bool(loaded) && lua_pcall(state, 0, 1, 0) == LUA_OK,
                "Dynamic registration failed");
        engine.removeNamespace(QStringLiteral("Session"));
        require(lua_pcall(state, 0, 1, 0) != LUA_OK,
                "Retained function survived namespace removal");
        lua_settop(state, 0);
        require(lua_getreadonly(state, LUA_GLOBALSINDEX),
                "Global sandbox was not restored");
        bool rolledBack = false;
        try {
            engine.registerNamespace(
                QStringLiteral("Rollback"),
                [](WingScriptBind::ScopeBuilder scope) {
                    scope.addFunction("value", [] { return 1; });
                    throw std::runtime_error("registration failed");
                });
        } catch (const std::runtime_error &) {
            rolledBack = true;
        }
        require(rolledBack, "Failed registration did not propagate");
        lua_getglobal(state, "Rollback");
        require(lua_isnil(state, -1),
                "Failed registration left a global behind");
        lua_pop(state, 1);
    }
    lua_close(state);
}
} // namespace

int main(int argc, char **argv) {
    QTemporaryDir directory;
    qputenv("XDG_CONFIG_HOME", directory.filePath("config").toUtf8());
    qputenv("XDG_DATA_HOME", directory.filePath("data").toUtf8());
    QApplication app(argc, argv);
    app.setOrganizationName("WingDevelopmentPluginProbe");
    app.setApplicationName("DevelopmentPluginProbe");
    QCommandLineParser parser;
    StartupOptions::configureParser(parser);
    ApplicationMode::initialize(StartupOptions::parse(parser, {"probe"}));
    initializeUiServices(true);
    verifyRegistration();
    verifyMergedVariables();
    auto &machine = ScriptMachine::instance();
    using Result = ScriptMachine::ExecutionResult;
    const auto standalone =
        directory.filePath(QStringLiteral("standalone.luau"));
    writeFile(standalone, "return 42");
    std::optional<Result> scriptResult;
    const auto recordResult = [&](Result value) { scriptResult = value; };
    machine.executeScriptWithResult(ScriptMachine::Scripting, standalone, false,
                                    recordResult);
    require(scriptResult == Result::Failed,
            "Execution accepted before VM initialization");

    MainWindow host(nullptr);
    host.show();
    QTimer::singleShot(50, &host, dismissDialogs);
    require(QMetaObject::invokeMethod(&host, "on_settingGeneral"),
            "Cannot initialize host settings");
    require(QMetaObject::invokeMethod(&host, "on_newfile"),
            "Cannot create host editor");
    auto *settingsDialog = host.findChild<SettingDialog *>();
    require(settingsDialog, "Host settings dialog is missing");
    auto *settingsSplitter = settingsDialog->findChild<QSplitter *>(
        QStringLiteral("splitter"), Qt::FindDirectChildrenOnly);
    require(settingsSplitter, "Host settings splitter is missing");
    auto *settingsList = settingsSplitter->widget(0)->findChild<QListWidget *>(
        QStringLiteral("listWidget"), Qt::FindDirectChildrenOnly);
    require(settingsList, "Host settings page list is missing");
    settingsList->setCurrentRow(1);
    QTimer::singleShot(50, &host, dismissDialogs);
    settingsDialog->showConfig(QStringLiteral("unknown-settings-page"));
    require(settingsList->currentRow() == 0,
            "An unknown settings ID did not return to the first page");
    verifyMergedSettings(&host, settingsDialog, settingsList);
    auto &plugins = PluginSystem::instance();
    const auto initialPlugins = plugins.plugins().size();
    require(machine.isInited(), "Host VM is not initialized");
    machine.abortDbgScript(); // An idle stop must not cancel the next run.
    for (bool debug : {false, true}) {
        require(!machine.contextState(ScriptMachine::Scripting),
                "Idle scripting console unexpectedly has a Lua thread");
        scriptResult.reset();
        machine.executeScriptWithResult(ScriptMachine::Scripting, standalone,
                                        debug, recordResult);
        require(waitUntil([&] { return scriptResult.has_value(); }) &&
                    scriptResult == Result::Success,
                "Standalone source failed to start from an idle console");
    }
    const auto path = directory.filePath("development.wluaproj");
    writeFile(path, QJsonDocument(QJsonObject{{"id", "DevelopmentProbe"},
                                              {"name", "Development probe"},
                                              {"version", "1.0.0"},
                                              {"kind", "plugin"}})
                        .toJson());
    writeFile(directory.filePath("module.luau"), R"(local module = {}
function module.hit(self)
    self.count += 1
    self.button:set_text("Clicked")
end
return module
)");
    writeFile(directory.filePath("main.luau"), R"(local qt = require("@b/qt")
local plugin = require("@b/plugin")
local Demo = plugin.Plugin:extend()
function Demo:plugin_name() return "Development probe" end
function Demo:plugin_comment() return "Development fixture" end
function Demo:plugin_icon() return nil end
function Demo:on_register_events()
    assert(self.ready == 0 and not self.events_registered)
    self.events_registered = true
    return 1
end
function Demo:event_ready()
    self.ready = self.ready + 1
    plugin.settings.set("ready", self.ready)
    self.button:set_tool_tip("ready:" .. tostring(plugin.settings.get("ready")))
end
function Demo:init()
    self.count = 0
    self.ready = 0
    return true
end
function Demo:on_register_host_service()
    assert(self.events_registered and not self.button)
    self.button = qt.QToolButton.new()
    self.button:set_text("Development action")
    self.button:connect("clicked", function()
        local module = require("./module")
        module.hit(self)
    end)
    local menu = qt.QMenu.new()
    menu:set_title("Development menu")
    return {
        ribbon_tools = {{category="DevelopmentProbe", display_name="Development probe",
            toolboxes={{name="Probe", tools={self.button}}}}},
        dock_widgets = {{id="  DevelopmentPanel  ", name="Development panel", widget=qt.QWidget.new()}},
        setting_pages = {{id="  DevelopmentSettings  ", name="Development settings", show_in_ribbon=true,
            widget=qt.QWidget.new()}},
        editor_view_widgets = {{id="  DevelopmentView  ", name="Development view",
            create=function() return {widget=qt.QWidget.new()} end}},
        hex_context_menu = menu,
    }
end
plugin.service.export({
    count = function(self) return self.count end,
})
return Demo:new()
)");
    {
        ScriptingDialog window(ScriptingDialog::CloseBehavior::CloseEditors);
        window.initConsole();
        require(window.openProject(path), "Cannot open plugin project");
        ScriptEditor *moduleEditor = nullptr;
        const auto debugButton = [&window](const QString &name) {
            for (auto *button : window.findChildren<QToolButton *>()) {
                if (button->accessibleName() == name) {
                    return button;
                }
            }
            throw std::runtime_error("Missing debug button");
        };
        auto *start = debugButton(QStringLiteral("Debug"));
        auto *pause = debugButton(QStringLiteral("Pause"));
        auto *stop = debugButton(QStringLiteral("Stop"));
        bool shownOnBreak = false;
        bool paused = false;
        bool responsive = false;
        bool blocked = false;
        bool editable = false;
        bool controlsSuspended = false;
        bool warned = false;
        bool mapped = false;
        QPointer<QToolButton> button;
        QObject::connect(
            machine.debugger(), &LuauDebugger::sigOnRunCurrentLine, &window,
            [&](const QString &source, int line) {
                std::fprintf(stderr, "Break: %s:%d frames=%lld\n",
                             qPrintable(source), line,
                             static_cast<long long>(
                                 machine.debugger()->stackFrames().size()));
                paused = true;
                mapped = source == directory.filePath("module.luau") &&
                         line == 3 &&
                         !machine.debugger()->stackFrames().isEmpty();
                editable = !moduleEditor->editor()->isReadOnly();
                moduleEditor->editor()->appendPlainText(
                    "-- edited during debugging");
                for (auto *console :
                     window.findChildren<ScriptingConsole *>()) {
                    warned = warned ||
                             console->toPlainText().contains(QStringLiteral(
                                 "source changed during debugging"));
                }
                for (auto *plugin : plugins.plugins()) {
                    if (plugins.getPluginID(plugin) ==
                        QStringLiteral("DevelopmentProbe")) {
                        auto *runtime = scriptPluginRuntime(plugin);
                        QVariant value;
                        blocked = !runtime->invokeExport("count", {}, value) &&
                                  runtime->active();
                        button->click(); // Same-VM Qt callback must not reenter
                                         // or deactivate it.
                        blocked = blocked && runtime->active();
                    }
                }
                QTimer::singleShot(20, &window, [&] {
                    responsive = true;
                    shownOnBreak = window.isVisible();
                    controlsSuspended = button && !button->isEnabled();
                    stop->click();
                });
            });
        start->click();
        require(!start->isEnabled() && pause->isEnabled() && stop->isEnabled(),
                "Debug controls did not switch to an active session");
        const bool installed = waitUntil([&] {
            for (auto *candidate : host.findChildren<QToolButton *>()) {
                if (candidate->text() == QStringLiteral("Development action")) {
                    button = candidate;
                    return true;
                }
            }
            return false;
        });
        if (!installed) {
            for (auto *console : window.findChildren<ScriptingConsole *>()) {
                std::fprintf(stderr, "Console: %s\n",
                             qPrintable(console->toPlainText()));
            }
            std::fprintf(stderr, "Session=%d plugins=%lld\n",
                         machine.hasPluginSession(),
                         static_cast<long long>(plugins.plugins().size()));
        }
        require(installed,
                "Plugin Ribbon button was not installed in the real host");
        require(waitUntil([&] {
                    return button &&
                           button->toolTip() == QStringLiteral("ready:1");
                }),
                "AppReady was not delivered with working development settings");
        plugins.dispatchAppReadyEvent();
        QApplication::processEvents();
        require(button->toolTip() == QStringLiteral("ready:1"),
                "AppReady was delivered twice");
        require(machine.isRunning(ScriptMachine::Scripting),
                "Plugin session ended after initialization");
        require(!start->isEnabled() && pause->isEnabled() && stop->isEnabled(),
                "Loading the plugin lost the active debug controls");
        const auto modulePath = directory.filePath("module.luau");
        require(!machine.debugger()->findLoadedLuauFile(modulePath),
                "Fixture unexpectedly loaded the callback module at startup");
        require(window.openDocument(modulePath),
                "Cannot open dependency source");
        for (auto *editor : ScriptEditor::instances()) {
            if (editor->isDocumentOpen() && editor->fileName() == modulePath) {
                moduleEditor = editor;
                break;
            }
        }
        require(moduleEditor, "Cannot find the opened dependency editor");
        Q_EMIT moduleEditor->sigOnToggleMark(3);
        const auto pending = machine.debugger()->findLoadedLuauFile(modulePath);
        require(pending && pending->findBreakPoint(3),
                "Setting a breakpoint after startup did not register it");
        const auto settingPages = settingsDialog->pageIds();
        const auto settingsRow =
            settingPages.indexOf(QStringLiteral("DevelopmentSettings"));
        require(settingsRow >= 0 &&
                    settingsRow <
                        settingPages.indexOf(OtherSettingsDialog::PageId),
                "Development settings were not inserted before the final page");
        QPointer<QToolButton> settingsButton;
        for (auto *candidate : host.findChildren<QToolButton *>()) {
            if (candidate->text() == QStringLiteral("Development settings")) {
                settingsButton = candidate;
                break;
            }
        }
        require(settingsButton,
                "Development settings Ribbon button is missing");
        auto *pluginList =
            settingsDialog->findChild<QListWidget *>(QStringLiteral("plglist"));
        require(pluginList, "Plugin settings list is missing");
        const auto developmentRows = pluginList->findItems(
            QStringLiteral("Development probe"), Qt::MatchStartsWith);
        require(
            developmentRows.size() == 1 &&
                !developmentRows.first()->flags().testFlag(
                    Qt::ItemIsUserCheckable) &&
                !developmentRows.first()->data(Qt::CheckStateRole).isValid(),
            "Development plugin was given an enable checkbox");
        require(
            !EditorView::instances().isEmpty() &&
                !EditorView::instances()
                     .first()
                     ->editorViewWidgets({QStringLiteral("DevelopmentView")})
                     .isEmpty(),
            "Development view was not installed in the existing editor");
        auto *editor = EditorView::instances().first();
        editor->switchView(QStringLiteral("DevelopmentView"));
        require(editor->currentView() == QStringLiteral("DevelopmentView"),
                "Current view lost the registered ID");
        editor->switchView({});
        button->click();
        const bool stopped = waitUntil(
            [&] { return !machine.isRunning(ScriptMachine::Scripting); });
        if (!stopped) {
            for (auto *console : window.findChildren<ScriptingConsole *>()) {
                std::fprintf(stderr, "Console: %s\n",
                             qPrintable(console->toPlainText()));
            }
        }

        std::fprintf(
            stderr,
            "paused=%d mapped=%d editable=%d responsive=%d blocked=%d\n",
            paused, mapped, editable, responsive, blocked);
        require(paused && shownOnBreak && mapped && editable && responsive &&
                    blocked && controlsSuspended && warned,
                "Paused plugin did not preserve source mapping, editing, UI "
                "responsiveness and reentry protection");
        require(stopped, "Stopping a paused callback did not finish");
        const auto consoles = window.findChildren<ScriptingConsole *>();
        require(std::any_of(consoles.cbegin(), consoles.cend(),
                            [](const ScriptingConsole *console) {
                                return console->toPlainText().count(
                                           ScriptMachine::tr(
                                               "Plugin stopped.")) == 1;
                            }),
                "Expected one plugin stop message in the script console");
        require(start->isEnabled() && !pause->isEnabled() && !stop->isEnabled(),
                "Debug controls did not reset after plugin unload");
        require(button.isNull() && !plugins.hasDevelopmentPlugin() &&
                    plugins.plugins().size() == initialPlugins,
                "Stopping left plugin objects or changed unrelated plugins");
        require(!settingsDialog->pageIds().contains(
                    QStringLiteral("DevelopmentSettings")) &&
                    settingsButton.isNull(),
                "Stopped plugin left a settings page or Ribbon button behind");
        require(pluginList
                    ->findItems(QStringLiteral("Development probe"),
                                Qt::MatchStartsWith)
                    .isEmpty(),
                "Stopped plugin remained in plugin settings");
        require(EditorView::instances()
                    .first()
                    ->editorViewWidgets({QStringLiteral("DevelopmentView")})
                    .isEmpty(),
                "Stopped plugin left an editor view behind");
        // An explicit new run reloads saved code after the previous session
        // ends.
        require(QMetaObject::invokeMethod(&window, "on_runscript"),
                "Cannot run project");
        require(waitUntil([&] {
                    for (auto *candidate : host.findChildren<QToolButton *>()) {
                        if (candidate->text() ==
                            QStringLiteral("Development action")) {
                            button = candidate;
                            return true;
                        }
                    }
                    return false;
                }),
                "A new run could not register the same project again");
        require(!machine.isDebugMode(),
                "Normal project run enabled the debugger");
        auto *runtime = scriptPluginRuntime(plugins.plugins().last());
        QVariant count;
        require(runtime && runtime->invokeExport("count", {}, count) &&
                    count.toInt() == 0,
                "Development service did not run");
        for (const auto answer : {QMessageBox::No, QMessageBox::Yes}) {
            bool answered = false;
            QTimer::singleShot(20, &window, [&] {
                for (auto *widget : QApplication::allWidgets()) {
                    auto *box = qobject_cast<QMessageBox *>(widget);
                    if (box && box->isVisible() && box->button(answer)) {
                        answered = true;
                        box->button(answer)->click();
                        return;
                    }
                }
            });
            require(QMetaObject::invokeMethod(&window, "on_closeproject"),
                    "Could not close running project");
            require(
                answered,
                "Stopping after a service call did not ask for confirmation");
            if (answer == QMessageBox::No) {
                require(machine.hasPluginSession() && button,
                        "Cancel unloaded the plugin");
            }
        }
        require(waitUntil([&] {
                    return !machine.hasPluginSession() && button.isNull();
                }),
                "Closing the project did not unload the plugin");
        require(window.about2Close(), "Cannot close stopped project");
    }
    QList<ScriptMachine::MessageInfo> messages;
    ScriptMachine::RegCallBacks callbacks;
    callbacks.printMsgFn =
        [&messages](const ScriptMachine::MessageInfo &message) {
            messages.append(message);
        };
    machine.registerCallBack(ScriptMachine::Scripting, callbacks);
    machine.executeScriptWithResult(ScriptMachine::Scripting, path, false,
                                    recordResult);
    machine.abortDbgScript();
    require(
        waitUntil([&] { return !machine.hasPluginSession(); }) &&
            scriptResult == Result::Aborted && messages.size() == 1 &&
            messages.first().message == ScriptMachine::tr("Plugin stopped."),
        "Stopping before plugin initialization did not report cancellation");
    messages.clear();
    writeFile(directory.filePath("main.luau"),
              "error('startup probe failure')");
    machine.executeScriptWithResult(ScriptMachine::Scripting, path, false,
                                    recordResult);
    require(waitUntil([&] { return !machine.hasPluginSession(); }) &&
                scriptResult == Result::Failed && !messages.isEmpty() &&
                messages.last().type == ScriptMachine::MessageType::Error &&
                messages.last().message.contains(
                    QStringLiteral("startup probe failure")),
            "Plugin initialization error was not reported to the console");
    machine.registerCallBack(ScriptMachine::Scripting, {});
    const auto repository =
        QDir(QFileInfo(QString::fromUtf8(__FILE__)).absolutePath())
            .absoluteFilePath(QStringLiteral("../.."));
    const auto ordinaryProject =
        QDir(repository)
            .filePath(QStringLiteral("examples/plugins/hello/hello.wluaproj"));
    machine.executeScriptWithResult(ScriptMachine::Scripting, ordinaryProject,
                                    false, recordResult);
    require(waitUntil([&] {
                return plugins.hasDevelopmentPlugin() &&
                       plugins.plugins().size() == initialPlugins + 1;
            }),
            "Ordinary example plugin was not loaded");
    auto *consoleState = machine.contextState(ScriptMachine::Interactive);
    const auto runConsole = [consoleState](const QByteArray &code) {
        const auto chunk = loadScriptChunk(
            consoleState, code, QStringLiteral("=example service probe"),
            ScriptChunkFormat::Source);
        require(bool(chunk), qPrintable(chunk.message));
        const auto status = lua_pcall(consoleState, 0, 0, 0);
        if (status != LUA_OK) {
            const auto *message = lua_tostring(consoleState, -1);
            throw std::runtime_error(message ? message
                                             : "Example service failed");
        }
    };
    runConsole(R"(
local qt = require("@b/qt")
local ok, result = service.invoke_service(
    "LuauByteInspector", "byte_summary", qt.QMetaType.new(qt.QMetaType.Type.QVariant), {"A\0B"})
assert(ok, "byte_summary invocation failed")
assert(service.invoke_service("LuauByteInspector?[PLG]", "byte_summary", qt.QMetaType.new(qt.QMetaType.Type.QVariant), {"A"}))
assert(not service.invoke_service("LuauByteInspector?[EXT]", "byte_summary", qt.QMetaType.new(qt.QMetaType.Type.QVariant), {"A"}))
assert(result.length == 3 and result.zeros == 1, "byte_summary returned unexpected values")
)");
    require(plugins.developmentPluginHandledServiceCall(),
            "Example service was not invoked");
    machine.abortDbgScript();
    require(waitUntil([&] { return !machine.hasPluginSession(); }),
            "Ordinary example plugin did not unload");

    runConsole(R"(
local qt = require("@b/qt")
assert(not service.exists_service_host("LuauByteInspector"))
local ok = service.invoke_service(
    "LuauByteInspector", "byte_summary", qt.QMetaType.new(qt.QMetaType.Type.QVariant), {"A"})
assert(not ok)
)");

    QAction *devicePlaceholder = nullptr;
    for (auto *menu : host.findChildren<QMenu *>()) {
        for (auto *action : menu->actions()) {
            if (action->text() == MainWindow::tr("No extensions")) {
                devicePlaceholder = action;
                break;
            }
        }
        if (devicePlaceholder) {
            break;
        }
    }
    require(devicePlaceholder && !devicePlaceholder->isEnabled(),
            "Device placeholder is missing or enabled");
    const bool initiallyEmpty = plugins.devices().isEmpty();
    require(devicePlaceholder->isVisible() == initiallyEmpty,
            "Device placeholder disagrees with the installed devices");
    const auto deviceProject =
        QDir(repository)
            .filePath(
                QStringLiteral("examples/plugins/device/device.wluaproj"));
    auto result = ScriptMachine::ExecutionResult::Busy;
    machine.executeScriptWithResult(
        ScriptMachine::Scripting, deviceProject, true,
        [&](ScriptMachine::ExecutionResult value) { result = value; });
    require(waitUntil([&] {
                return qobject_cast<IWingDevice *>(
                           plugins.developmentPlugin()) != nullptr;
            }),
            "Development driver was not loaded");
    require(!devicePlaceholder->isVisible(),
            "Device placeholder remained visible after loading");
    auto *driver = qobject_cast<IWingDevice *>(plugins.developmentPlugin());
    const auto samplePath = directory.filePath(QStringLiteral("sample.bin"));
    writeFile(samplePath, QByteArray(4096, 'A') + "Tail");
    EditorView *deviceEditor = nullptr;
    require(host.openExtFile(QStringLiteral("LuauTailWindow"), samplePath,
                             &deviceEditor) == WingHex::ErrFile::Success &&
                deviceEditor,
            "Development driver could not open a host document");
    require(deviceEditor->hexEditor()->document()->read(4092, 4) ==
                QByteArrayLiteral("Tail"),
            "Device did not expose the last 4096 bytes");
    const auto refused = plugins.stopDevelopmentPlugin();
    require(!refused && refused.error == ScriptPluginError::Resource &&
                machine.isRunning(ScriptMachine::Scripting) &&
                EditorView::instances().contains(deviceEditor),
            "Driver unload invalidated an open document");
    const auto other = std::find_if(
        EditorView::instances().cbegin(), EditorView::instances().cend(),
        [deviceEditor](const auto *view) {
            return view != deviceEditor && !view->isClosed();
        });
    require(other != EditorView::instances().cend(),
            "Other host editor is missing");
    const QPointer<EditorView> otherEditor(*other);
    const QPointer<EditorView> deviceView(deviceEditor);
    const QPointer<EditorView> clone(deviceEditor->clone());
    require(clone, "Cannot clone a development device document");
    require(deviceEditor->hexEditor()->document()->AddBookMark(
                0, QStringLiteral("Unsaved bookmark")) &&
                !deviceEditor->isSaved(),
            "Cannot mark the device document as modified");

    const auto answerStop = [&host,
                             &machine](QMessageBox::StandardButton answer) {
        bool answered = false;
        QTimer timer;
        timer.setSingleShot(true);
        QObject::connect(&timer, &QTimer::timeout, &host, [&] {
            for (auto *widget : QApplication::allWidgets()) {
                auto *box = qobject_cast<QMessageBox *>(widget);
                if (box && box->isVisible() && box->button(answer)) {
                    answered = true;
                    box->button(answer)->click();
                    break;
                }
            }
        });
        timer.start(0);
        const auto stopped = ScriptingDialog::requestStop(machine, &host);
        require(answered && stopped == (answer == QMessageBox::Yes),
                "Device stop confirmation did not respect the answer");
    };

    answerStop(QMessageBox::No);
    require(machine.hasPluginSession() && !deviceEditor->isClosed() &&
                !clone->isClosed(),
            "Cancelling device stop closed its session or documents");

    bool pausedStop = false;
    QObject::connect(
        machine.debugger(), &LuauDebugger::sigOnPullVariables, &host,
        [&] {
            QTimer::singleShot(0, &host, [&] {
                pausedStop = machine.debugger()->isDebugBreak();
                answerStop(QMessageBox::Yes);
            });
        },
        Qt::SingleShotConnection);
    machine.debugger()->pause();
    driver->onOpenFileBegin();

    require(pausedStop, "Device callback did not pause");
    require(waitUntil(
                [&] { return !machine.isRunning(ScriptMachine::Scripting); }) &&
                result == ScriptMachine::ExecutionResult::Aborted &&
                (!deviceView || deviceView->isClosed()) &&
                (!clone || clone->isClosed()) && otherEditor &&
                !otherEditor->isClosed(),
            "Confirmed stop did not close just the paused driver's documents");
    require(devicePlaceholder->isVisible() == initiallyEmpty,
            "Device placeholder was not restored after unloading");
    QFile sample(samplePath);
    require(sample.open(QIODevice::ReadOnly) &&
                sample.readAll() == QByteArray(4096, 'A') + "Tail",
            "Stopping development debugging wrote to the device");
    std::puts("Development plugin registration, host UI, dependency "
              "breakpoint, editing, reentry and deferred cleanup passed");
}
