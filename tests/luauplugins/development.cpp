// Copyright (C) 2026 WingSummer SPDX-License-Identifier: AGPL-3.0-only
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
#include <QMessageBox>
#include <QPointer>
#include <QSplitter>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <QToolButton>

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

void verifyRegistration() {
    auto *state = luaL_newstate();
    luaL_openlibs(state);
    {
        WingScriptBind::ScriptBindingEngine engine(state);
        luaL_sandbox(state);
        engine.registerNamespace(
            QStringLiteral("Session"), [](WingScriptBind::ScopeBuilder scope) {
                scope.addFunction("value", [] { return 42; });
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
    auto &plugins = PluginSystem::instance();
    const auto initialPlugins = plugins.plugins().size();
    require(machine.isInited(), "Host VM is not initialized");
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
                                              {"kind", "plugin"},
                                              {"SDK", SDKVERSION}})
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
function Demo:registered_events() return 1 end
function Demo:event_ready()
    self.ready = self.ready + 1
    plugin.settings.set("ready", self.ready)
    self.button:set_tool_tip("ready:" .. tostring(plugin.settings.get("ready")))
end
function Demo:init()
    self.count = 0
    self.ready = 0
    self.button = qt.QToolButton()
    self.button:set_text("Development action")
    self.button:connect("clicked", function()
        local module = require("./module")
        module.hit(self)
    end)
    return true
end
function Demo:registered_ribbon_tools()
    return {{category="DevelopmentProbe", display_name="Development probe",
        toolboxes={{name="Probe", tools={self.button}}}}}
end
function Demo:registered_dock_widgets()
    return {{id="DevelopmentPanel", name="Development panel", widget=qt.QWidget()}}
end
function Demo:registered_setting_pages()
    return {{id="DevelopmentSettings", name="Development settings", show_in_ribbon=true,
        widget=qt.QWidget()}}
end
function Demo:registered_editor_view_widgets()
    return {{id="DevelopmentView", name="Development view",
        create=function() return {widget=qt.QWidget()} end}}
end
function Demo:registered_hex_context_menu()
    local menu = qt.QMenu()
    menu:set_title("Development menu")
    return menu
end
plugin.service.export({
    count = function(self) return self.count end,
})
return Demo:new()
)");
    auto *settings = createScriptSettingsDialog(nullptr);
    {
        ScriptingDialog window(settings,
                               ScriptingDialog::CloseBehavior::CloseEditors);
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
        moduleEditor = window.openFile(modulePath);
        require(moduleEditor, "Cannot open dependency source");
        Q_EMIT moduleEditor->sigOnToggleMark(3);
        const auto pending = machine.debugger()->findLoadedLuauFile(modulePath);
        require(pending && pending->findBreakPoint(3),
                "Setting a breakpoint after startup did not register it");
        const auto settingPages = settingsDialog->pageIds();
        const auto settingsRow =
            settingPages.indexOf(QStringLiteral("DevelopmentSettings"));
        require(settingsRow >= 0 && settingsRow < settingPages.indexOf(
                                                      QStringLiteral("Others")),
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
    delete settings;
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
    "LuauByteInspector", "byte_summary", qt.QMetaType(qt.QMetaType.Type.QVariant), {"A\0B"})
assert(ok, "byte_summary invocation failed")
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
    "LuauByteInspector", "byte_summary", qt.QMetaType(qt.QMetaType.Type.QVariant), {"A"})
assert(not ok)
)");

    const auto deviceProject =
        QDir(repository)
            .filePath(
                QStringLiteral("examples/plugins/device/device.wluaproj"));
    auto result = ScriptMachine::ExecutionResult::Busy;
    machine.executeScriptWithResult(
        ScriptMachine::Scripting, deviceProject, false,
        [&](ScriptMachine::ExecutionResult value) { result = value; });
    require(waitUntil([&] {
                return plugins.hasDevelopmentPlugin() &&
                       !plugins.devices().isEmpty();
            }),
            "Development driver was not loaded");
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
    require(host.closeEditor(deviceEditor, false) == WingHex::ErrFile::Success,
            "Cannot close development device document");
    machine.abortDbgScript();
    require(waitUntil(
                [&] { return !machine.isRunning(ScriptMachine::Scripting); }) &&
                result == ScriptMachine::ExecutionResult::Aborted,
            "Driver did not stop after its document closed");
    std::puts("Development plugin registration, host UI, dependency "
              "breakpoint, editing, reentry and deferred cleanup passed");
}
