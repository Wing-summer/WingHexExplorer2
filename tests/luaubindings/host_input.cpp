// Copyright (c) 2026, wingsummer
// SPDX-License-Identifier: BSD-3-Clause
// See 3rdparty/WingLuauQt/LICENSE for license information.

#include <iostream>
#include <limits>
#include <stdexcept>
#include <thread>
#include <utility>

#include <QApplication>
#include <QColorDialog>
#include <QDataStream>
#include <QDialog>
#include <QDialogButtonBox>
#include <QElapsedTimer>
#include <QEvent>
#include <QEventLoop>
#include <QFile>
#include <QFileDialog>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QMenuBar>
#include <QMessageBox>
#include <QPluginLoader>
#include <QProgressDialog>
#include <QPushButton>
#include <QScopeGuard>
#include <QStatusBar>
#include <QTemporaryDir>
#include <QTextBrowser>
#include <QTextDocument>
#include <QTimer>
#include <QToolBar>
#include <QTranslator>
#include <QTreeWidgetItemIterator>
#include <QVBoxLayout>

#include "Luau/Compiler.h"

#include "WingPlugin/binding/builder.h"
#include "WingPlugin/iwingplugin.h"
#include "qtluau/bindings.hpp"
#include "qtluau/execution.hpp"
#include "qtluau/value_conversion.hpp"

#include "class/application/inspectqtloghelper.h"
#include "class/application/uiservices.h"
#include "class/settings/settingmanager.h"
#include "control/console/scriptingconsole.h"
#include "control/objtreewidget.h"
#include "dialog/colorpickerdialog.h"
#include "dialog/renamesymboldialog.h"
#include "dialog/settingdialog.h"
#include "filesystem_checks.h"
#ifdef WINGHEX_USE_FRAMELESS
#include "widgetframe/framelesshelper.h"
#endif
#include "luau/runtime/scriptfilesystem.h"
#include "luau/runtime/scriptmachine.h"

namespace {
struct RuntimeDiagnostic {
    QtMsgType type;
    QString message;
};

QList<RuntimeDiagnostic> runtimeDiagnostics;

void captureRuntimeDiagnostic(QtMsgType type, const QMessageLogContext &,
                              const QString &message) {
    runtimeDiagnostics.append({type, message});
}

class RuntimeDiagnosticTranslator final : public QTranslator {
public:
    virtual bool isEmpty() const override { return false; }

    virtual QString translate(const char *, const char *sourceText,
                              const char *, int) const override {
        const auto source = QString::fromUtf8(sourceText);
        if (source == QStringLiteral("The script engine is not initialized") ||
            source == QStringLiteral("Code must execute on the main thread")) {
            return QStringLiteral("Unexpected translated runtime diagnostic");
        }
        return {};
    }
};

void ignoreCodeCompletion(bool) {}

void checkRuntimeLogging(ScriptMachine &machine) {
    RuntimeDiagnosticTranslator translator;
    qApp->installTranslator(&translator);
    const auto previousHandler =
        qInstallMessageHandler(captureRuntimeDiagnostic);
    auto restore = qScopeGuard([previousHandler, &translator] {
        qInstallMessageHandler(previousHandler);
        qApp->removeTranslator(&translator);
    });
    runtimeDiagnostics.clear();
    auto result = ScriptMachine::ExecutionResult::Success;
    machine.executeScriptWithResult(
        ScriptMachine::Background, QStringLiteral("not-executed.luau"), false,
        [&result](ScriptMachine::ExecutionResult value) { result = value; });
    machine.executeCode(ScriptMachine::Interactive, QStringLiteral("return"),
                        ignoreCodeCompletion);
    std::thread worker([&machine] {
        machine.executeCode(ScriptMachine::Interactive,
                            QStringLiteral("return"), ignoreCodeCompletion);
    });
    worker.join();
    if (result != ScriptMachine::ExecutionResult::Failed ||
        runtimeDiagnostics.size() != 3) {
        throw std::runtime_error("Runtime diagnostics did not use Qt logging");
    }
    for (int index = 0; index < runtimeDiagnostics.size(); ++index) {
        const auto &diagnostic = runtimeDiagnostics[index];
        const auto expected =
            index < 2 ? QStringLiteral("The script engine is not initialized")
                      : QStringLiteral("Code must execute on the main thread");
        if (diagnostic.type != QtWarningMsg || diagnostic.message != expected) {
            throw std::runtime_error(
                "Runtime diagnostics were translated or changed severity");
        }
    }
    std::cout << "Qt runtime diagnostic routing passed" << std::endl;
}

void checkQtLogRecords() {
    auto &helper = InspectQtLogHelper::instance();
    const auto previous = qInstallMessageHandler(captureRuntimeDiagnostic);
    auto restore = qScopeGuard([&helper, previous] {
        helper.destory();
        qInstallMessageHandler(previous);
    });
    helper.init();
    QTextBrowser *browser = nullptr;
    for (auto widget : QApplication::topLevelWidgets()) {
        if (widget->objectName() == QStringLiteral("inspectQtLog.output")) {
            browser = qobject_cast<QTextBrowser *>(widget);
            break;
        }
    }
    if (!browser) {
        throw std::runtime_error("Qt log inspector is missing");
    }
    browser->clear();
    qWarning().noquote() << "stream" << "message\n";
    qWarning("printf message\r\n");
    qCritical().noquote() << "<literal>&\n  second\n\n";
    std::thread worker([] { qWarning().noquote() << "worker record\n"; });
    worker.join();
    QCoreApplication::processEvents();
    const auto expected =
        QStringLiteral("[Warn] stream message\n[Warn] printf message\n"
                       "[Error] <literal>&\n  second\n[Warn] worker record");
    if (browser->toPlainText() != expected) {
        throw std::runtime_error(
            "Qt log records gained blank lines or lost plain text: " +
            browser->toPlainText().toStdString());
    }
    helper.destory();
    runtimeDiagnostics.clear();
    qWarning("restored handler");
    if (runtimeDiagnostics.size() != 1 ||
        runtimeDiagnostics.first().message !=
            QStringLiteral("restored handler")) {
        throw std::runtime_error(
            "Qt log inspector did not restore the previous handler");
    }
    std::cout << "Qt log record termination and plain-text rendering passed"
              << std::endl;
}

void finishSchedulerShutdown(ScriptMachine &machine, QEventLoop &loop,
                             bool &completed) {
    completed = true;
    machine.destoryMachine();
    loop.quit();
}

void finishSchedulerReuse(QEventLoop &loop, bool &completed, int &completions) {
    ++completions;
    completed = true;
    loop.quit();
}

void checkSchedulerLifecycle(ScriptMachine &machine,
                             const QString &scriptPath) {
    QFile script(scriptPath);
    if (!script.open(QIODevice::WriteOnly) || script.write("return\n") != 7) {
        throw std::runtime_error("Cannot create scheduler lifecycle fixture");
    }
    script.close();

    for (const auto mode :
         {ScriptMachine::Interactive, ScriptMachine::Background}) {
        int completions = 0;
        for (int attempt = 0; attempt < 3; ++attempt) {
            QEventLoop loop;
            QTimer timeout;
            timeout.setSingleShot(true);
            QObject::connect(&timeout, &QTimer::timeout, &loop,
                             &QEventLoop::quit);
            bool completed = false;
            if (mode == ScriptMachine::Interactive) {
                machine.executeCode(mode, QStringLiteral("return"),
                                    [&loop, &completed, &completions](bool) {
                                        finishSchedulerReuse(loop, completed,
                                                             completions);
                                    });
            } else {
                machine.executeScriptWithResult(
                    mode, scriptPath, false,
                    [&loop, &completed,
                     &completions](ScriptMachine::ExecutionResult) {
                        finishSchedulerReuse(loop, completed, completions);
                    });
            }
            if (!completed) {
                timeout.start(5000);
                loop.exec();
            }
            if (!completed || completions != attempt + 1) {
                throw std::runtime_error(
                    "Reused scheduler repeated a prior completion callback");
            }
        }
    }

    bool interactiveCompleted = false;
    bool fileCompleted = false;
    machine.executeCode(
        ScriptMachine::Interactive, QStringLiteral("return"),
        [&interactiveCompleted](bool) { interactiveCompleted = true; });
    machine.executeScriptWithResult(
        ScriptMachine::Background, scriptPath, false,
        [&fileCompleted](ScriptMachine::ExecutionResult) {
            fileCompleted = true;
        });
    if (!machine.isRunning(ScriptMachine::Interactive) ||
        !machine.isRunning(ScriptMachine::Background)) {
        throw std::runtime_error("Scheduler fixtures did not start");
    }
    machine.destoryMachine();
    QCoreApplication::processEvents();
    if (interactiveCompleted || fileCompleted) {
        throw std::runtime_error("A scheduler completed after VM shutdown");
    }

    for (const auto mode :
         {ScriptMachine::Interactive, ScriptMachine::Background}) {
        if (!machine.init()) {
            throw std::runtime_error(
                "Cannot reinitialize the VM after scheduler shutdown");
        }
        machine.finishScriptRegistration();
        QEventLoop loop;
        QTimer timeout;
        timeout.setSingleShot(true);
        QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
        bool completed = false;
        auto result = ScriptMachine::ExecutionResult::Success;
        if (mode == ScriptMachine::Interactive) {
            machine.executeCode(mode, QStringLiteral("return"),
                                [&machine, &loop, &completed](bool) {
                                    finishSchedulerShutdown(machine, loop,
                                                            completed);
                                });
        } else {
            machine.executeScriptWithResult(
                mode, scriptPath, false,
                [&machine, &loop, &completed,
                 &result](ScriptMachine::ExecutionResult value) {
                    result = value;
                    finishSchedulerShutdown(machine, loop, completed);
                });
        }
        if (!completed) {
            timeout.start(5000);
            loop.exec();
        }
        if (!completed || machine.isInited() ||
            result != ScriptMachine::ExecutionResult::Success) {
            throw std::runtime_error(
                "VM shutdown from a scheduler completion failed");
        }
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QCoreApplication::processEvents();
    }
    std::cout << "Scheduler ownership and VM teardown passed" << std::endl;
}
} // namespace

static void run(lua_State *state, const QString &source, bool succeeds = true) {
    QString error;
    if (qtluau::executeLuau(state, source, &error) != succeeds) {
        throw std::runtime_error(error.toStdString() +
                                 "\nSource: " + source.toStdString());
    }
}

static qint64 echoSigned64(qint64 value) { return value; }

static quint64 echoUnsigned64(quint64 value) { return value; }

static void checkFileSystem(lua_State *state) {
    auto &settings = SettingManager::instance();
    const auto oldOverwrite = settings.scriptFileEnableOverwrite();
    const auto oldRemove = settings.scriptFileSystemWrite();
    const auto restore = qScopeGuard([&] {
        settings.setScriptFileEnableOverwrite(oldOverwrite);
        settings.setScriptFileSystemWrite(oldRemove);
    });
    FilesystemChecks::check(state, [&](bool overwrite, bool remove) {
        settings.setScriptFileEnableOverwrite(overwrite);
        settings.setScriptFileSystemWrite(remove);
    });
}

static void checkPluginDefinitions(const QString &path,
                                   const QString &pluginDefinition) {
    auto &server = LuauLanguageServer::instance();
    const auto uri = QUrl::fromLocalFile(path);
    QVector<lsp::Diagnostic> diagnostics;
    QTextDocument document(QStringLiteral(
        "--!strict\nlocal value: boolean = NativeProbe.enabled\nlocal "
        "resource: boolean = NativeProbeResource.enabled\nprint(value, "
        "resource)\n"
        "local echoed: ustring = AutoProbe.nested.echo('Hello')\n"
        "local probeCount: number = AutoProbe.count\n"
        "print(echoed, probeCount, AutoProbe.enabled)\n"
        "local function checked(candidate: string?): string\n"
        "    assert(candidate, ustring('missing text'))\n"
        "    return candidate\n"
        "end\nprint(checked(value and 'ok' or nil))\n"
        "local qt = require('@b/qt')\n"
        "local function make_label(text: Text)\n"
        "    local unicode: ustring = ustring(text)\n"
        "    print(string.format('%s', text), unicode)\n"
        "    return qt.QLabel.new(text)\n"
        "end\n"
        "local label = make_label(ustring('title'))\n"
        "make_label('title')\n"
        "label:set_alignment(qt.Qt.AlignmentFlag.AlignCenter)\n"
        "local editor = qt.QPlainTextEdit.new()\n"
        "editor:connect_queued('text_changed', function() end)\n"
        "local doc = editor:document()\n"
        "doc:set_modified(false)\n"
        "local modified: boolean = doc:is_modified()\n"
        "local count: number = doc:character_count()\n"
        "local button = qt.QToolButton.new()\n"
        "button:set_icon(button:icon())\n"
        "button:set_shortcut(ustring('Ctrl+K'))\n"
        "print(modified, count, button:shortcut())\n"
        "local widget = qt.load_ui_widget_xml(ustring('<ui/>'))\n"
        "widget:set_property(ustring('objectName'), 'test')\n"
        "widget:find_child_widget(ustring('child'))\n"
        "variant.new(42, ustring('int'))\n"
        "local text = ustring('abc')\n"
        "local joined: string = 'a' .. text .. text\n"
        "local sub: string = string.sub(text, 1)\n"
        "local pos = string.find(text, 'b')\n"
        "local match = string.match(text, 'a')\n"
        "local formatted = string.format('%s', text)\n"
        "print(joined, sub, pos, match, formatted, utf8.len(text), "
        "string.len(text), "
        "string.gsub(text, 'b', text), table.concat({'a', 'b'}, text))\n"));
    QObject::connect(&server, &LuauLanguageServer::sigOnPublishDiagnostic,
                     &document,
                     [&](const lsp::DocumentUri &target,
                         const QVector<lsp::Diagnostic> &items) {
                         if (target == uri) {
                             diagnostics = items;
                         }
                     });
    server.onOpenDocument(uri, &document);
    QCoreApplication::sendPostedEvents(&document, QEvent::MetaCall);
    if (!diagnostics.isEmpty()) {
        throw std::runtime_error(
            "Plugin file/resource declarations were not loaded: " +
            diagnostics.front().message.toStdString());
    }
    const auto definition = server.gotoDefinition(
        {uri,
         {2,
          static_cast<uint>(
              QStringLiteral("local resource: boolean = NativeProbeResource.")
                  .size() +
              1)}},
        nullptr);
    if (definition.empty() ||
        definition.front().uri.toLocalFile() !=
            QStringLiteral(":/wingluau_test/native_probe_resource.d.luau")) {
        throw std::runtime_error(
            "Plugin resource definition navigation failed");
    }
    document.setPlainText(QStringLiteral("--!strict\nNativeProbe."));
    server.onUpdateDocument(uri, &document);
    const auto completion = server.completion(
        {uri,
         {1, static_cast<uint>(QStringLiteral("NativeProbe.").size())},
         std::nullopt},
        nullptr);
    bool found = false;
    for (const auto &item : completion) {
        found |= item.label == QStringLiteral("enabled");
    }
    if (!found) {
        throw std::runtime_error("Plugin definition completion failed");
    }
    if (!pluginDefinition.isEmpty()) {
        document.setPlainText(QStringLiteral(
            "--!strict\nlocal result: number = TestPlugin.testAdd(2, 3)\n"
            "local text: ustring = TestPlugin.definition_echo('text')\n"
            "local object = TestPlugin.TestObj.new(7)\nobject.value = 9\n"
            "local value: number = object:getV()\nprint(result, text, "
            "value)\n"));
        server.onUpdateDocument(uri, &document);
        QCoreApplication::sendPostedEvents(&document, QEvent::MetaCall);
        if (!diagnostics.isEmpty()) {
            throw std::runtime_error("TestPlugin declarations failed: " +
                                     diagnostics.front().message.toStdString());
        }
        const auto target = server.gotoDefinition(
            {uri,
             {1,
              static_cast<uint>(
                  QStringLiteral("local result: number = TestPlugin.").size() +
                  1)}},
            nullptr);
        if (target.empty() ||
            target.front().uri.toLocalFile() != pluginDefinition) {
            throw std::runtime_error("TestPlugin definition navigation failed");
        }
        document.setPlainText(QStringLiteral("--!strict\nTestPlugin."));
        server.onUpdateDocument(uri, &document);
        const auto pluginCompletion = server.completion(
            {uri,
             {1, static_cast<uint>(QStringLiteral("TestPlugin.").size())},
             std::nullopt},
            nullptr);
        bool foundEcho = false;
        for (const auto &item : pluginCompletion) {
            foundEcho |= item.label == QStringLiteral("definition_echo");
        }
        if (!foundEcho) {
            throw std::runtime_error(
                "TestPlugin definitions did not provide completion");
        }
        bool foundMethod = false;
        for (const auto &root : server.builtinSymbols()) {
            if (root.item.label != QStringLiteral("TestPlugin")) {
                continue;
            }
            for (const auto &child : server.symbolChildren(root)) {
                if (child.item.label != QStringLiteral("TestObj")) {
                    continue;
                }
                for (const auto &method : server.symbolChildren(child)) {
                    if (method.item.label == QStringLiteral("getV")) {
                        foundMethod = method.overloads.size() == 1 &&
                                      method.fullDeclaration.contains(
                                          QStringLiteral("number"));
                    }
                }
            }
        }
        if (!foundMethod) {
            throw std::runtime_error(
                "Plugin class methods did not use parsed declarations");
        }
    }
    diagnostics.clear();
    document.setPlainText(
        QStringLiteral("--!strict\nlocal qt = require('@b/qt')\n"
                       "local doc = qt.QPlainTextEdit.new():document()\n"
                       "local invalid: string = doc:is_modified()\n"
                       "local text: Text = 42\n"
                       "print(invalid, text)\n"));
    server.onUpdateDocument(uri, &document);
    QCoreApplication::sendPostedEvents(&document, QEvent::MetaCall);
    bool rejectedDocumentResult = false;
    bool rejectedText = false;
    for (const auto &diagnostic : std::as_const(diagnostics)) {
        rejectedDocumentResult |= diagnostic.range.start.line == 3;
        rejectedText |= diagnostic.range.start.line == 4;
    }
    if (!rejectedDocumentResult || !rejectedText) {
        throw std::runtime_error("Missing QTextDocument or Text type checks");
    }
    server.onCloseDocument(uri);
}

static void checkSymbolTree(lua_State *state, bool testPlugin) {
    QElapsedTimer timer;
    timer.start();
    ObjTreeWidget tree;
    const auto creationTime = timer.nsecsElapsed() / 1000;
    bool nativeSymbols = false;
    for (QTreeWidgetItemIterator it(&tree); *it; ++it) {
        if ((*it)->text(0) == QStringLiteral("NativeProbe")) {
            (*it)->setExpanded(true);
            nativeSymbols =
                (*it)->childCount() == 1 &&
                (*it)->child(0)->text(0) == QStringLiteral("enabled");
            break;
        }
    }
    if (!nativeSymbols) {
        throw std::runtime_error("Typed plugin symbol index lost its child");
    }
    if (testPlugin) {
        bool foundOverloads = false;
        for (QTreeWidgetItemIterator it(&tree); *it; ++it) {
            if ((*it)->text(0) != QStringLiteral("TestPlugin")) {
                continue;
            }
            (*it)->setExpanded(true);
            int overloads = 0;
            for (int i = 0; i < (*it)->childCount(); ++i) {
                const auto *child = (*it)->child(i);
                if (child->text(0) == QStringLiteral("definition_echo")) {
                    ++overloads;
                }
            }
            foundOverloads = overloads == 2;
            break;
        }
        if (!foundOverloads) {
            throw std::runtime_error(
                "Plugin definition overloads were not parsed by the tree");
        }
    }
    auto find = [&tree](const QString &id) -> QTreeWidgetItem * {
        for (QTreeWidgetItemIterator it(&tree); *it; ++it) {
            if ((*it)->data(0, Qt::UserRole).toString() == id) {
                return *it;
            }
        }
        return nullptr;
    };
    auto *network = find(QStringLiteral("module:network"));
    auto *networkCategory = find(QStringLiteral("category:network"));
    if (!network || !networkCategory || network->childCount() != 0) {
        throw std::runtime_error(
            "Network browser category is missing or eager");
    }
    QElapsedTimer networkTimer;
    networkTimer.start();
    network->setExpanded(true);
    auto *tcp = find(QStringLiteral("module:network/tcp_socket"));
    if (!tcp || tcp->childCount() != 0) {
        throw std::runtime_error("Network branch expanded recursively");
    }
    tcp->setExpanded(true);
    bool foundConnect = false;
    for (int index = 0; index < tcp->childCount(); ++index) {
        const auto *child = tcp->child(index);
        foundConnect |= child->text(0) == QStringLiteral("connect_to_host");
        if (child->text(0) == QStringLiteral("connectToHost") ||
            child->text(1).contains(QStringLiteral("_qt_"))) {
            throw std::runtime_error(
                "Network tree exposes native/internal names in " +
                child->text(0).toStdString() + " " +
                child->text(1).toStdString());
        }
    }
    if (!foundConnect) {
        throw std::runtime_error("Network symbols lost inherited methods");
    }
    std::cout << "Network browser expansion: "
              << networkTimer.nsecsElapsed() / 1000 << "us\n";
    auto *qt = find(QStringLiteral("module:qt"));
    if (!qt || qt->childCount() != 0) {
        throw std::runtime_error("Qt browser initialized eagerly");
    }
    timer.restart();
    qt->setExpanded(true);
    auto *dialog = find(QStringLiteral("module:qt/QDialog"));
    if (!dialog || dialog->childCount() != 0) {
        throw std::runtime_error("Qt branch expanded recursively");
    }
    dialog->setExpanded(true);
    if (dialog->childCount() == 0) {
        throw std::runtime_error("Dialog methods missing from symbol index");
    }
    tree.setCurrentItem(dialog);
    const auto expansionTime = timer.nsecsElapsed() / 1000;
    tree.refresh();
    if (!tree.currentItem() ||
        tree.currentItem()->data(0, Qt::UserRole).toString() !=
            QStringLiteral("module:qt/QDialog") ||
        !find(QStringLiteral("module:qt"))->isExpanded()) {
        throw std::runtime_error(
            "Browser refresh lost stable selection/expansion");
    }
    auto *messageBox = find(QStringLiteral("module:qt/QMessageBox"));
    if (!messageBox) {
        throw std::runtime_error("Message box symbol missing");
    }
    messageBox->setExpanded(true);
    int warnings = 0;
    QString selectedOverload;
    for (int i = 0; i < messageBox->childCount(); ++i) {
        auto *child = messageBox->child(i);
        if (child->text(0) == QStringLiteral("warning")) {
            ++warnings;
            selectedOverload = child->data(0, Qt::UserRole).toString();
            tree.setCurrentItem(child);
        }
    }
    if (warnings < 2) {
        throw std::runtime_error("Overloads were not displayed separately");
    }
    tree.refresh();
    if (!tree.currentItem() ||
        tree.currentItem()->data(0, Qt::UserRole).toString() !=
            selectedOverload) {
        throw std::runtime_error("Overload selection was lost on refresh");
    }
    for (const auto &language :
         {QStringLiteral("zh_CN"), QStringLiteral("zh_TW")}) {
        QTranslator translator;
        const auto path =
            QCoreApplication::applicationDirPath() +
            QStringLiteral("/.tmp/lang/%1/winghex_%1.qm").arg(language);
        if (!translator.load(path)) {
            throw std::runtime_error("Cannot load browser translation");
        }
        QCoreApplication::installTranslator(&translator);
        tree.refresh();
        const auto expected = language == QStringLiteral("zh_CN")
                                  ? QStringLiteral("标准库")
                                  : QStringLiteral("標準函式庫");
        if (!find(QStringLiteral("category:standard")) ||
            find(QStringLiteral("category:standard"))->text(0) != expected) {
            throw std::runtime_error("Browser category was not translated");
        }
        QCoreApplication::removeTranslator(&translator);
    }
    lua_getfield(state, LUA_REGISTRYINDEX, "qtluau.registration.states");
    lua_getfield(state, -1, "base.widgets");
    const bool untouched = lua_isnil(state, -1);
    lua_pop(state, 2);
    if (!untouched) {
        throw std::runtime_error("Browsing registered the Qt runtime");
    }
    std::cout << "Object tree creation: " << creationTime
              << "us; Qt and dialog expansion: " << expansionTime << "us\n";
}

#ifdef WINGHEX_USE_FRAMELESS
static void checkDialogFrames(bool native) {
    auto &settings = SettingManager::instance();
    const bool filePreference = settings.useNativeFileDialog();
    const auto restore = qScopeGuard([&settings, filePreference] {
        settings.setUseNativeFileDialog(filePreference);
    });
    QWidget window;
    auto *layout = new QVBoxLayout(&window);
    auto *child = new QLabel;
    layout->addWidget(child);
    window.show();
    const auto *title =
        window.findChild<QWK::WindowBar *>(Qt::FindDirectChildrenOnly);
    if ((title != nullptr) == native || child->findChild<QWK::WindowBar *>() ||
        (title && child->y() < title->height())) {
        throw std::runtime_error("Unexpected top-level widget decoration");
    }
    settings.setUseNativeFileDialog(true);
    if (fileDialogOptions(QFileDialog::ShowDirsOnly) !=
        QFileDialog::ShowDirsOnly) {
        throw std::runtime_error(
            "Native file dialog preference was overridden");
    }
    settings.setUseNativeFileDialog(false);
    QInputDialog input;
    QMessageBox message;
    QColorDialog color;
    QProgressDialog progress(QStringLiteral("Working"),
                             QStringLiteral("Cancel"), 0, 100);
    QFileDialog file;
    file.setOptions(fileDialogOptions());
    if (!file.testOption(QFileDialog::DontUseNativeDialog) ||
        message.testOption(QMessageBox::Option::DontUseNativeDialog) ||
        color.testOption(QColorDialog::DontUseNativeDialog)) {
        throw std::runtime_error("File dialog ignored host preference");
    }
    ColorPickerDialog picker;
    SettingDialog preferences({}, QStringLiteral("Settings"));
    int closing = 0;
    QObject::connect(&preferences, &SettingDialog::sigOnClosing, &preferences,
                     [&closing]() { ++closing; });
    const QList<QDialog *> dialogs{&input,    &message, &color,      &file,
                                   &progress, &picker,  &preferences};
    for (auto *dialog : dialogs) {
        dialog->show();
        dialog->hide();
        dialog->open();
        const auto bars =
            dialog->findChildren<QWK::WindowBar *>(Qt::FindDirectChildrenOnly);
        if (!dialog->isWindow() || !dialog->isVisible() ||
            bars.size() != (native ? 0 : 1)) {
            throw std::runtime_error(
                "Unexpected dialog frame or window identity");
        }
        if (!native) {
            auto *bar = bars.first();
            dialog->setWindowTitle(QStringLiteral("Updated"));
            if (!bar->isVisible() || bar->text() != dialog->windowTitle() ||
                bar->width() != dialog->width()) {
                throw std::runtime_error(
                    "Title bar lost window geometry or title");
            }
            if (dialog == &progress) {
                auto *label =
                    progress.findChild<QLabel *>(Qt::FindDirectChildrenOnly);
                if (!label || label == bar ||
                    label->contentsRect().top() < bar->height()) {
                    throw std::runtime_error(
                        "Progress text overlaps the title bar");
                }
            } else if (dialog->contentsMargins().top() < bar->height()) {
                throw std::runtime_error(
                    "Dialog content overlaps the title bar");
            }
        }
        dialog->reject();
    }
    preferences.show();
    if (!preferences.close() || closing != 2) {
        throw std::runtime_error(
            "Settings close and reject must each notify once");
    }
}
#endif

static void checkRenameSymbolDialog() {
    RenameSymbolDialog dialog(QStringLiteral("before"), {},
                              {{QStringLiteral("test.luau"), 1}});
    dialog.open();
    auto *edit = dialog.findChild<QLineEdit *>(QStringLiteral("name"));
    auto *buttons = dialog.findChild<QDialogButtonBox *>();
    auto *rename = buttons ? buttons->button(QDialogButtonBox::Ok) : nullptr;
    if (!edit || !rename || rename->isEnabled()) {
        throw std::runtime_error("Unexpected initial rename controls");
    }
    edit->setText(QStringLiteral("after"));
    rename->click();
    if (dialog.result() != QDialog::Accepted ||
        dialog.newName() != QStringLiteral("after")) {
        throw std::runtime_error("Rename dialog lost its input or connection");
    }
}

static void checkHostWindows() {
#ifdef WINGHEX_USE_FRAMELESS
    FramelessHelper::initialize();
#endif
    auto &settings = SettingManager::instance();
    for (const bool native : {true, false}) {
#ifndef WINGHEX_USE_FRAMELESS
        // A build without frameless support always uses the native title bar.
        if (!native) {
            continue;
        }
#endif
        settings.setUseNativeTitleBar(native);
        checkRenameSymbolDialog();
#ifdef WINGHEX_USE_FRAMELESS
        checkDialogFrames(native);
#endif
        QString error;
        const QByteArray xml =
            R"XML(<ui version="4.0"><class>Window</class><widget class="QMainWindow" name="Window"><widget class="QWidget" name="centralwidget"><layout class="QVBoxLayout" name="layout"><item><widget class="QPushButton" name="button"/></item></layout></widget><widget class="QMenuBar" name="menubar"/><widget class="QStatusBar" name="statusbar"/><widget class="QToolBar" name="toolbar"/></widget><resources/><connections/></ui>)XML";
        auto *root = qtluau::loadUiWidgetXmlNative(xml, &error);
        auto *window = qobject_cast<QMainWindow *>(root);
        if (!window || !window->centralWidget() ||
            !window->findChild<QToolBar *>(QStringLiteral("toolbar")) ||
            !window->findChild<QStatusBar *>(QStringLiteral("statusbar"))) {
            delete root;
            throw std::runtime_error("Qt UI assembly failed: " +
                                     error.toStdString());
        }
        QPointer<QMenuBar> menu =
            window->findChild<QMenuBar *>(QStringLiteral("menubar"));
        if (!menu) {
            delete root;
            throw std::runtime_error("UI menu was lost");
        }
        window->show();
        auto *content = window->takeCentralWidget();
        window->setCentralWidget(new QWidget);
        delete content;
        if (!menu || window->menuWidget() != menu) {
            delete root;
            throw std::runtime_error("Content replacement damaged the menu");
        }
        auto *replacement = new QMenuBar(window);
        replacement->addMenu(QStringLiteral("Test"));
        window->setMenuBar(replacement);
        window->layout()->activate();
        if (window->menuWidget() != replacement ||
            replacement->y() < window->contentsMargins().top()) {
            delete root;
            throw std::runtime_error(
                "Menu replacement lost the title bar inset");
        }
#ifdef WINGHEX_USE_FRAMELESS
        const auto *bar =
            window->findChild<QWK::WindowBar *>(Qt::FindDirectChildrenOnly);
        if ((bar != nullptr) == native || (bar && !bar->isVisible())) {
            delete root;
            throw std::runtime_error("Menu replacement changed the title bar");
        }
#endif
        delete root;
        const QByteArray dialogXml =
            R"XML(<ui version="4.0"><class>Dialog</class><widget class="QDialog" name="Dialog"><layout class="QVBoxLayout" name="layout"><item><widget class="QLabel" name="label"/></item></layout></widget><resources/><connections/></ui>)XML";
        root = qtluau::loadUiWidgetXmlNative(dialogXml, &error);
        auto *dialog = qobject_cast<QDialog *>(root);
        if (!dialog || !dialog->layout()) {
            delete root;
            throw std::runtime_error("Qt dialog assembly failed");
        }
        delete root;
        const QByteArray absoluteXml =
            R"XML(<ui version="4.0"><class>Absolute</class><widget class="QDialog" name="Absolute"><property name="geometry"><rect><x>11</x><y>13</y><width>426</width><height>243</height></rect></property><widget class="QLabel" name="absolute_label"><property name="geometry"><rect><x>12</x><y>23</y><width>100</width><height>30</height></rect></property></widget></widget><resources/><connections/></ui>)XML";
        root = qtluau::loadUiWidgetXmlNative(absoluteXml, &error);
        auto *label =
            root ? root->findChild<QWidget *>(QStringLiteral("absolute_label"))
                 : nullptr;
        if (!root || !label || root->size() != QSize(426, 243) ||
            label->parentWidget() != root) {
            delete root;
            throw std::runtime_error(
                "UI geometry/absolute child assembly was lost");
        }
        root->show();
        if (label->y() != 23 + root->contentsMargins().top()) {
            delete root;
            throw std::runtime_error("Absolute child lost its title bar inset");
        }
        delete root;
    }
}

int main(int argc, char **argv) {
    QTemporaryDir directory;
    qputenv("XDG_CONFIG_HOME", directory.path().toUtf8());
    qputenv("XDG_DATA_HOME", directory.path().toUtf8());
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    QApplication::setOrganizationName(QStringLiteral("WingLuauProbe"));
    QApplication::setApplicationName(QStringLiteral("HostInputProbe"));
    auto &machine = ScriptMachine::instance();
    QPluginLoader testPluginLoader;
    const bool testPlugin =
        app.arguments().contains(QStringLiteral("--test-plugin"));
    try {
        checkRuntimeLogging(machine);
        if (!machine.init()) {
            throw std::runtime_error("Cannot initialize real host bindings");
        }
        if (app.arguments().contains(QStringLiteral("--dialogs"))) {
            checkHostWindows();
            machine.destoryMachine();
            std::cout << "Host windows and dialogs passed" << std::endl;
            return 0;
        }
        auto *interactive = machine.contextState(ScriptMachine::Interactive);
        // These tests call helpers directly, outside AppManager's scheduler.
        lua_callbacks(interactive)->interrupt = nullptr;
        QFile definitionFile(directory.filePath("native_probe.d.luau"));
        if (!definitionFile.open(QIODevice::WriteOnly)) {
            throw std::runtime_error("Cannot create plugin definition fixture");
        }
        definitionFile.write("declare NativeProbe: { enabled: boolean }\n");
        definitionFile.close();
        {
            auto scope = machine.scriptEngine()->global().beginNamespace(
                QStringLiteral("NativeProbe"));
            auto strings = machine.scriptEngine()->global().beginNamespace(
                QStringLiteral("StringProbe"));
            strings.addFunction("mixed_text", [](const QString &text,
                                                 const std::string &bytes) {
                auto result = text.toStdString();
                result += bytes;
                return result;
            });
            strings.addFunction("raw_size", [](const QByteArray &bytes) {
                return bytes.size();
            });
            strings.addFunction(
                "overload", [](const std::string &) { return 1; },
                [](const QString &) { return 2; });
            auto integers = machine.scriptEngine()->global().beginNamespace(
                QStringLiteral("IntegerProbe"));
            integers.addFunction("signed64", &echoSigned64)
                .addFunction("unsigned64", &echoUnsigned64)
                .addConstant("minimum64", std::numeric_limits<qint64>::min())
                .addConstant("maximum64", std::numeric_limits<qint64>::max())
                .addConstant("unsigned_maximum64",
                             std::numeric_limits<quint64>::max());
            run(interactive, QStringLiteral(R"(
local low = int64("-9223372036854775808")
local high = int64("9223372036854775807")
local unsignedHigh = uint64("18446744073709551615")
assert(IntegerProbe.minimum64 == low)
assert(IntegerProbe.maximum64 == high)
assert(IntegerProbe.unsigned_maximum64 == unsignedHigh)
assert(IntegerProbe.signed64(low) == low)
assert(IntegerProbe.signed64(high) == high)
assert(IntegerProbe.unsigned64(unsignedHigh) == unsignedHigh)
assert(not pcall(IntegerProbe.signed64, unsignedHigh))
assert(not pcall(IntegerProbe.unsigned64, low))
assert(StringProbe.mixed_text("中文😀", "a\0b") == "中文😀a\0b")
assert(StringProbe.mixed_text(ustring("中文😀"), "") == "中文😀")
assert(StringProbe.mixed_text("中文😀", ustring("a\0b")) == "中文😀a\0b")
assert(StringProbe.mixed_text(ustring("中文😀"), ustring("a\0b")) == "中文😀a\0b")
assert(StringProbe.mixed_text("", "a\0\255") == "a\0\255")
assert(StringProbe.raw_size("a\0b") == 3)
assert(not pcall(StringProbe.raw_size, ustring("a\0b")))
assert(StringProbe.overload("text") == 1)
assert(StringProbe.overload(ustring("text")) == 2)
local text = ustring("a\0中文😀")
assert(text .. "!" == "a\0中文😀!")
assert("!" .. text == "!a\0中文😀")
assert(text .. ustring("!") == "a\0中文😀!")
assert(string.len(text) == #"a\0中文😀")
assert(string.sub(text, 3) == "中文😀")
assert(string.find(text, ustring("中文"), 1, true) == 3)
assert(string.match(text, "中文") == "中文")
assert(string.gsub(text, ustring("中文"), ustring("ok")) == "a\0ok😀")
assert(string.split(text, ustring("中文"))[2] == "😀")
assert(string.format(ustring("%s"), text) == "a\0中文😀")
assert(string.format("%s:%d", ustring("文"), 42) == "文:42")
assert(string.upper(ustring("abc")) == "ABC")
assert(utf8.len(text) == 5)
assert(utf8.codepoint(text, 3) == 0x4e2d)
assert(tonumber(ustring("2A"), 16) == 42)
assert(table.concat({"a", "b"}, ustring("分")) == "a分b")
assert(not pcall(string.len, bytearray.new("abc")))
assert(not pcall(string.len, {}))
local message = ustring("读取失败 😀")
local value, preserved, extra = assert(42, message, "extra")
assert(value == 42 and rawequal(preserved, message) and extra == "extra")
local ok, failure = pcall(function() assert(false, message) end)
assert(not ok and string.find(failure, message, 1, true))
ok, failure = pcall(assert, false, "ordinary message")
assert(not ok and string.find(failure, "ordinary message", 1, true))
ok, failure = pcall(assert, false)
assert(not ok and string.find(failure, "assertion failed!", 1, true))
)"));
            scope.addConstant("enabled", true)
                .addDefinitionFile(definitionFile.fileName())
                .addDefinitionFile(definitionFile.fileName());
            bool rejected = false;
            try {
                scope.addDefinitionFile(
                    QStringLiteral("relative_missing.d.luau"));
            } catch (const WingScriptBind::ScriptException &error) {
                rejected = error.getError() ==
                           WingScriptBind::Exception::InvalidArgument;
            }
            if (!rejected) {
                throw std::runtime_error(
                    "Invalid definition path was accepted");
            }
            auto resource = machine.scriptEngine()->global().beginNamespace(
                QStringLiteral("NativeProbeResource"));
            resource.addConstant("enabled", true)
                .addDefinitionFile(QStringLiteral(
                    ":/wingluau_test/native_probe_resource.d.luau"));
        }
        if (static_cast<WingScriptBind::ScriptBindingEngine *>(
                machine.scriptEngine())
                ->definitionFiles()
                .size() != 2) {
            throw std::runtime_error(
                "Definition registration was not deduplicated");
        }
        auto *engine = static_cast<WingScriptBind::ScriptBindingEngine *>(
            machine.scriptEngine());
        {
            auto probe = engine->global().beginNamespace("AutoProbe");
            probe.addConstant("enabled", true)
                .addProperty("count", []() -> int {
                    throw std::runtime_error("Definition invoked a getter");
                });
            probe.beginNamespace("nested").addFunction(
                "echo", [](const QString &value) { return value; });
            probe.finalizeDefinitionFile().finalizeDefinitionFile();
            if (engine->definitionFiles().size() != 3) {
                throw std::runtime_error("Expected one generated definition");
            }
        }
        const auto transient = QStringLiteral("TransientProbe");
        engine->registerNamespace(
            transient, [](WingScriptBind::ScopeBuilder scope) {
                scope.addConstant("active", true).finalizeDefinitionFile();
            });
        const auto path = engine->definitionFiles().last();
        if (!path.startsWith(QStringLiteral(":/winghex-memory/")) ||
            !QFile::exists(path)) {
            throw std::runtime_error("Generated definition was not mounted");
        }
        engine->removeNamespace(transient);
        if (QFile::exists(path) || engine->definitionFiles().contains(path)) {
            throw std::runtime_error("Generated definition survived unload");
        }
        QString pluginDefinition;
        if (testPlugin) {
            testPluginLoader.setFileName(
                QCoreApplication::applicationDirPath() +
                QStringLiteral("/plugin/TestPlugin.wingplg"));
            auto *plugin = qobject_cast<WingHex::IWingPlugin *>(
                testPluginLoader.instance());
            if (!plugin) {
                throw std::runtime_error(
                    testPluginLoader.errorString().toStdString());
            }
            plugin->onRegisterScriptService(
                engine->global().beginNamespace("TestPlugin"));
            const auto files = engine->definitionFiles();
            if (files.size() != 4) {
                throw std::runtime_error("Missing TestPlugin definition");
            }
            pluginDefinition = files.last();
        }
        const auto snapshot = engine->symbolCatalog();
        bool foundConstant = false;
        for (const auto &symbol : snapshot) {
            foundConstant |=
                symbol.label == QStringLiteral("enabled") &&
                symbol.kind == WingScriptBind::ScriptSymbol::Kind::Constant &&
                !symbol.parent.isEmpty();
        }
        if (!foundConstant) {
            throw std::runtime_error(
                "Typed native symbol snapshot lost a registration");
        }
        machine.finishScriptRegistration();
        bool lateDefinitionRejected = false;
        try {
            machine.scriptEngine()->global().addDefinitionFile(
                definitionFile.fileName());
        } catch (const WingScriptBind::ScriptException &error) {
            lateDefinitionRejected =
                error.getError() ==
                WingScriptBind::Exception::RegistrationFailed;
        }
        if (!lateDefinitionRejected) {
            throw std::runtime_error(
                "Definition registration remained open after initialization");
        }
        checkPluginDefinitions(directory.filePath("plugin_usage.luau"),
                               pluginDefinition);
        if (testPlugin) {
            run(interactive, QStringLiteral(R"LUA(
assert(TestPlugin.testAdd(2, 3) == 5)
assert(TestPlugin.testAdd(int64(-2), uint64(3)) == 1)
assert(TestPlugin.definition_echo(7) == 7)
assert(TestPlugin.definition_echo(int64(-7)) == -7)
assert(TestPlugin.definition_echo("中文 😀"):to_utf8() == "中文 😀")
local object = TestPlugin.TestObj.new(uint64(7))
assert(object:getV() == 7)
object.value = 9
assert(object:getV() == 9)
local ok, err = pcall(TestPlugin.raiseScriptException)
assert(not ok and string.find(err, "raiseScriptException", 1, true))
)LUA"));
            std::cout
                << "Real TestPlugin runtime and generated definitions passed\n";
        }
        // Check lazy registration before the widget tests load @b/qt.
        checkSymbolTree(interactive, testPlugin);
        run(interactive, QStringLiteral(R"LUA(
local qt = require("@b/qt")
local align = qt.Qt.AlignmentFlag
local label = qt.QLabel.new()
label:set_alignment(align.AlignCenter)
assert(label:alignment() == align.AlignCenter)
local right = bit32.bor(align.AlignRight, align.AlignVCenter)
label:set_alignment(right)
assert(label:alignment() == right)
local slider = qt.QSlider.new()
slider:set_orientation(qt.Qt.Orientation.Horizontal)
assert(slider:orientation() == qt.Qt.Orientation.Horizontal)
assert(not pcall(function() slider:set_orientation(99) end))
local editor = qt.QPlainTextEdit.new()
local document = editor:document()
local changed = false
editor:connect_queued("text_changed", function() changed = true end)
editor:set_plain_text("中文")
assert(not changed)
assert(document:character_count() == 3)
document:set_modified(true)
assert(document:is_modified())
local clone = qt.QPlainTextEdit.new()
clone:set_document(document)
clone:document():set_modified(false)
assert(not document:is_modified())
local button = qt.QToolButton.new()
button:set_icon(button:icon())
button:set_shortcut(ustring("Ctrl+K"))
assert(button:shortcut():equals("Ctrl+K"))
)LUA"));
        checkFileSystem(interactive);
        ScriptingConsole console;
        console.init();
        console.show();
        for (auto mode : {ScriptMachine::Interactive, ScriptMachine::Scripting,
                          ScriptMachine::Background}) {
            auto *context = machine.context(mode);
            if (!context->state) {
                context->state = lua_newthread(interactive);
                context->refID = lua_ref(interactive, -1);
                lua_pop(interactive, 1);
                lua_setthreaddata(context->state, context->data);
            }
            ScriptMachine::RegCallBacks callbacks;
            QString output;
            callbacks.printMsgFn =
                [&output](const ScriptMachine::MessageInfo &message) {
                    output += message.message;
                };
            callbacks.getInputFn = [&console, mode] {
                return console.getInput(mode);
            };
            machine.registerCallBack(mode, callbacks);
            QTimer::singleShot(0, &console, [&console] {
                console.insertPlainText(QStringLiteral("hello world"));
                QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return,
                                Qt::NoModifier);
                QApplication::sendEvent(&console, &enter);
            });
            run(context->state, QStringLiteral("print(input())"));
            if (output != QStringLiteral("hello world")) {
                throw std::runtime_error(
                    "print(input()) did not print its text");
            }
            output.clear();
            for (const auto &text : {QString::fromUtf8("  中文 😀  "),
                                     QStringLiteral("  "), QString()}) {
                QTimer::singleShot(0, &console, [&console, text] {
                    console.insertPlainText(text);
                    QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return,
                                    Qt::NoModifier);
                    QApplication::sendEvent(&console, &enter);
                });
                const QString quoted =
                    text.isEmpty() ? QStringLiteral("\"\"") : '"' + text + '"';
                run(context->state,
                    QStringLiteral("local value = input(); print(value); "
                                   "assert(tostring(value) == ") +
                        quoted +
                        "); assert(value:to_std_string() == " + quoted + ')');
                if (output != text) {
                    throw std::runtime_error(
                        "Input output lost Unicode text: " +
                        output.toStdString());
                }
                output.clear();
            }
            QTimer::singleShot(0, &console, [&console] {
                console.insertPlainText(QString::fromUtf8("协程 😀"));
                QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return,
                                Qt::NoModifier);
                QApplication::sendEvent(&console, &enter);
            });
            run(context->state,
                QStringLiteral("local wrapped = coroutine.wrap(function(value) "
                               "coroutine.yield(value); return "
                               "input():to_std_string() end)\n"
                               "assert(wrapped(7) == 7)\n"
                               "assert(wrapped() == '协程 😀')"));
            QTimer::singleShot(0, &console,
                               [&machine, mode] { machine.abortScript(mode); });
            run(context->state, QStringLiteral("input()"), false);
            context->requestStop = false;
            QTimer::singleShot(0, &console, [&console] { console.hide(); });
            run(context->state,
                QStringLiteral("assert(input():to_std_string() == '')"));
            console.show();
            QTimer::singleShot(0, &console, [&console] { console.close(); });
            run(context->state,
                QStringLiteral("assert(input():to_std_string() == '')"));
            console.show();
            if (console.mode() != QConsoleWidget::Output) {
                throw std::runtime_error(
                    "Console input state was not restored");
            }
            // No input provider is a valid empty ustring, including in a child
            // coroutine with inherited LuauThreadData.
            machine.registerCallBack(mode, {});
            run(context->state,
                QStringLiteral("local co = coroutine.create(function() "
                               "assert(input():to_std_string() == '') end)\n"
                               "assert(coroutine.resume(co))"));
        }
        for (auto mode : {ScriptMachine::Interactive, ScriptMachine::Scripting,
                          ScriptMachine::Background}) {
            auto *context = machine.context(mode);
            run(context->state, QStringLiteral(R"LUA(
local network = require("@network")
_network_owned = network.tcp_socket.new()
local child = coroutine.create(function() return network.tcp_socket.new() end)
local ok, value = coroutine.resume(child)
assert(ok)
_network_child = value
)LUA"));
            machine.abortScript(mode);
            context->requestStop = false;
            run(context->state, QStringLiteral(R"LUA(
assert(not pcall(function() return _network_owned:state() end))
assert(not pcall(function() return _network_child:state() end))
)LUA"));
        }
        std::cout << "Host network abort and coroutine ownership passed\n";
        run(interactive,
            QStringLiteral(
                "assert(type(stringify({x = 1}):to_std_string()) == "
                "'string')\n"
                "assert_x(true, ustring('中文'))\n"
                "local ok, err = pcall(assert_x, false, "
                "ustring('中文'))\n"
                "assert(not ok and string.find(err, '中文', 1, true))"));
        if (app.arguments().contains(QStringLiteral("--network"))) {
            QFile socketScript(
                directory.filePath(QStringLiteral("network-scheduler.luau")));
            if (!socketScript.open(QIODevice::WriteOnly)) {
                throw std::runtime_error(
                    "Cannot create network scheduler fixture");
            }
            socketScript.write(R"LUA(
local network = require("@network")
local socket = network.udp_socket.new()
local done = false
local data = "A" .. string.char(0, 255) .. "B"
assert(socket:bind(network.host_address.new("127.0.0.1"), 0))
socket:connect("ready_read", function()
    while socket:has_pending_datagrams() do
        assert(socket:receive_datagram():data() == data)
        done = true
    end
    local child = coroutine.create(function() return network.tcp_socket.new() end)
    local ok, value = coroutine.resume(child)
    assert(ok and value:state() == network.abstract_socket.SocketState.UnconnectedState)
    done = true
end)
socket:write_datagram(data, network.host_address.new("127.0.0.1"), socket:local_port())
while not done do coroutine.yield() end
print("network-scheduler-complete")
)LUA");
            socketScript.close();
            for (auto mode :
                 {ScriptMachine::Scripting, ScriptMachine::Background}) {
                auto *context = machine.context(mode);
                context->reset();
                if (!socketScript.open(QIODevice::ReadOnly)) {
                    throw std::runtime_error("Cannot read scheduler fixture");
                }
                const auto source = socketScript.readAll();
                socketScript.close();
                const auto bytecode = Luau::compile(source.toStdString());
                if (luau_load(context->state, "=network-scheduler-probe",
                              bytecode.data(), bytecode.size(), 0) != LUA_OK) {
                    throw std::runtime_error("Cannot load scheduler fixture");
                }
                QString messages;
                bool finished = false;
                bool timedOut = false;
                QEventLoop loop;
                QTimer timeout;
                timeout.setSingleShot(true);
                QObject::connect(&timeout, &QTimer::timeout, &loop, [&] {
                    timedOut = true;
                    machine.abortScript(mode);
                });
                ScriptMachine::RegCallBacks callbacks;
                callbacks.printMsgFn =
                    [&](const ScriptMachine::MessageInfo &message) {
                        messages += message.message;
                    };
                machine.registerCallBack(mode, callbacks);
                const auto resetCallbacks = qScopeGuard(
                    [&machine, mode] { machine.registerCallBack(mode, {}); });
                timeout.start(5000);
                LuauScheduler scheduler(machine, context);
                auto *runner = &scheduler;
                QObject::connect(runner, &LuauScheduler::sigOnFinished, &loop,
                                 [&](int status) {
                                     messages += runner->executeError();
                                     if (status != LUA_OK) {
                                         timedOut = true;
                                     }
                                     context->reset();
                                     finished = true;
                                     loop.quit();
                                 });
                runner->start();
                if (!finished) {
                    loop.exec();
                }
                timeout.stop();
                if (timedOut ||
                    !messages.contains(
                        QStringLiteral("network-scheduler-complete")) ||
                    context->isRunning) {
                    throw std::runtime_error("Host network scheduler failed: " +
                                             messages.toStdString());
                }
            }
            std::cout << "Host scheduled socket callbacks and normal-exit "
                         "cleanup passed\n";
        }
        checkHostWindows();
        checkQtLogRecords();
        checkSchedulerLifecycle(machine, directory.filePath(QStringLiteral(
                                             "scheduler-lifecycle.luau")));
        machine.destoryMachine();
        std::cout << "Host input and helper checks passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        machine.destoryMachine();
        return 1;
    }
}
