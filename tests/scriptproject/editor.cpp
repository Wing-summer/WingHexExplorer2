// Copyright (C) 2026 WingSummer SPDX-License-Identifier: AGPL-3.0-only
#include <algorithm>
#include <cstdio>
#include <stdexcept>

#include <QAccessible>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QCommandLineParser>
#include <QCompleter>
#include <QContextMenuEvent>
#include <QDialogButtonBox>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileDialog>
#include <QFileSystemModel>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QSortFilterProxyModel>
#include <QTabWidget>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTextBrowser>
#include <QTextCursor>
#include <QThread>
#include <QTimer>
#include <QToolButton>

#include "Qt-Advanced-Docking-System/src/AutoHideDockContainer.h"
#include "Qt-Advanced-Docking-System/src/DockAreaWidget.h"
#include "Qt-Advanced-Docking-System/src/DockManager.h"
#include "WingCodeEdit/wingsquiggleinfomodel.h"
#include <KSyntaxHighlighting/Definition>

#include "class/application/applicationmode.h"
#include "class/application/scriptenvironment.h"
#include "class/application/uiservices.h"
#include "class/settings/settingmanager.h"
#include "control/editor/scripteditor.h"
#include "control/editor/scriptprojectview.h"
#include "control/toast.h"
#include "dialog/scriptingdialog.h"
#include "dialog/scriptprojectwidgets.h"
#include "luau/lsp/luaulanguageserver.h"
#include "luau/plugin/scriptpluginpackage.h"
#include "luau/scriptbuild.h"

namespace {
void require(bool condition, const char *message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

ScriptEditor *findEditor(const QString &path) {
    const auto &editors = ScriptEditor::instances();
    const auto editor = std::find_if(
        editors.cbegin(), editors.cend(), [&path](const ScriptEditor *editor) {
            return editor->isDocumentOpen() && editor->fileName() == path;
        });
    return editor == editors.cend() ? nullptr : *editor;
}

void writeFile(const QString &path, const QByteArray &bytes) {
    QFile file(path);
    require(file.open(QIODevice::WriteOnly) &&
                file.write(bytes) == bytes.size(),
            "Cannot write fixture");
}

void verifyTypingDiagnostics(ScriptEditor *script) {
    auto *editor = script->editor();
    WingSquiggleInfoModel model(editor, nullptr);
    QEventLoop loop;
    // Allow WingCodeEdit's deferred theme refresh to finish before counting.
    QTimer::singleShot(200, &loop, &QEventLoop::quit);
    loop.exec();
    QTimer timeout;
    timeout.setSingleShot(true);
    QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    QObject::connect(&model, &QAbstractItemModel::layoutChanged, &loop,
                     &QEventLoop::quit);
    timeout.start(5000);
    while (!model.rowCount({}) && timeout.isActive()) {
        loop.exec();
    }
    timeout.stop();
    const auto errors = model.rowCount({});
    require(errors > 0, "Missing initial script diagnostics");

    int updates = 0;
    QObject::connect(&model, &QAbstractItemModel::layoutChanged, &loop,
                     [&] { ++updates; });
    editor->moveCursor(QTextCursor::Start);
    editor->insertPlainText(QStringLiteral("-"));
    require(model.rowCount({}) == errors,
            "Typing cleared existing diagnostics");
    timeout.start(150);
    loop.exec();
    require(!updates && model.rowCount({}) == errors,
            "Intermediate diagnostics flashed during typing");

    // The second dash turns the invalid fixture into a comment.
    editor->insertPlainText(QStringLiteral("-"));
    timeout.start(5000);
    loop.exec();
    require(updates == 1 && !model.rowCount({}),
            "Corrected script did not clear diagnostics in one update");
    require(script->reload(), "Cannot restore diagnostics fixture");
}

void verifyRequireStepping(const QString &project, const QString &entry,
                           const QString &module) {
    auto &machine = ScriptMachine::instance();
    auto *debugger = machine.debugger();
    debugger->setBreakPoints(entry, {{1, BreakPoint::create(1)}});
    QStringList visited;
    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);
    QObject::connect(&timeout, &QTimer::timeout, &loop, [&] {
        machine.abortDbgScript();
        loop.quit();
    });
    QObject::connect(debugger, &LuauDebugger::sigOnRunCurrentLine, &loop,
                     [&](const QString &path, int) {
                         visited.append(path);
                         QTimer::singleShot(35, &loop, [&, path] {
                             if (visited.size() == 1) {
                                 debugger->stepIn();
                             } else if (visited.size() == 2 && path == module) {
                                 debugger->stepOver();
                             } else {
                                 debugger->resume();
                             }
                         });
                     });
    auto result = ScriptMachine::ExecutionResult::Busy;
    machine.executeScriptWithResult(ScriptMachine::Scripting, project, true,
                                    [&](ScriptMachine::ExecutionResult value) {
                                        result = value;
                                        loop.quit();
                                    });
    if (result == ScriptMachine::ExecutionResult::Busy) {
        timeout.start(5000);
        loop.exec();
    }
    require(result == ScriptMachine::ExecutionResult::Success &&
                visited.size() >= 3 && visited[0] == entry &&
                visited[1] == module && visited[2] == module,
            "Debugger could not step over a line within a required module");
}

void cancelModal();

void captureProperties() {
    for (auto widget : QApplication::topLevelWidgets()) {
        if (auto dialog = qobject_cast<QDialog *>(widget);
            dialog && dialog->isVisible()) {
            auto *tabs = dialog->findChild<QTabWidget *>();
            require(tabs && tabs->count() == 5 && tabs->currentIndex() == 0 &&
                        !tabs->isTabVisible(3),
                    "Project properties are not grouped into tabs");
            dialog->grab().save("/tmp/wing-project-properties.png");
            for (int index = 1; index < tabs->count(); ++index) {
                if (tabs->isTabVisible(index)) {
                    tabs->setCurrentIndex(index);
                    dialog->grab().save(
                        QStringLiteral("/tmp/wing-project-properties-%1.png")
                            .arg(index));
                }
            }
            bool certificatePicker = false;
            for (const auto *field :
                 tabs->currentWidget()->findChildren<QComboBox *>()) {
                certificatePicker |=
                    field->isEditable() &&
                    field->accessibleName() ==
                        QStringLiteral("Certificate fingerprint") &&
                    field->itemText(0) == QStringLiteral("None");
            }
            require(certificatePicker, "Certificate dropdown is missing");

            tabs->setCurrentIndex(1);
            auto *scriptsPage = tabs->currentWidget();
            auto *entry = scriptsPage->findChild<QLineEdit *>();
            require(entry && entry->completer(),
                    "Entry autocomplete is missing");
            auto *completer = entry->completer();
            QElapsedTimer timer;
            timer.start();
            while (completer->model()->rowCount() == 0 &&
                   timer.elapsed() < 1000) {
                QApplication::processEvents();
                QThread::msleep(5);
            }
            for (auto *button : scriptsPage->findChildren<QPushButton *>()) {
                if (button->accessibleName() ==
                    QStringLiteral("Show project scripts")) {
                    button->click();
                    break;
                }
            }
            require(completer->popup()->isVisible(),
                    "Entry dropdown did not show the project scripts");
            completer->popup()->hide();
            completer->setCompletionPrefix(QStringLiteral("IPPET"));
            require(
                completer->completionCount() == 1 &&
                    completer->currentCompletion() ==
                        QStringLiteral("assets/snippet.luau"),
                "Entry search did not match the nested script by substring");
            const auto suggestion = completer->completionModel()->index(0, 0);
            require(
                !suggestion.data(Qt::DecorationRole).value<QIcon>().isNull() &&
                    suggestion.data(Qt::ToolTipRole)
                        .toString()
                        .contains(QStringLiteral("Last modified")),
                "Entry suggestion is missing its file icon or details");
            completer->setCompletionPrefix(QStringLiteral("outside"));
            require(completer->completionCount() == 0,
                    "Entry search matched a script outside the project");
#ifdef Q_OS_UNIX
            entry->setText(QStringLiteral("outside-link.luau"));
#else
            entry->setText(QStringLiteral("../outside.luau"));
#endif
            QTimer::singleShot(0, dialog, cancelModal);
            dialog->findChild<QDialogButtonBox *>()
                ->button(QDialogButtonBox::Ok)
                ->click();
            require(dialog->isVisible(),
                    "Project properties accepted an external entry script");

            auto *list = scriptsPage->findChild<QListWidget *>();
            require(list && list->count() == 1 &&
                        !list->item(0)->icon().isNull() &&
                        list->item(0)->toolTip().contains(
                            QStringLiteral("module.luau")),
                    "Explicit script is missing its icon or details");
            const auto *resources = tabs->widget(2)->findChild<QListWidget *>();
            require(resources && resources->count() == 1 &&
                        !resources->item(0)->icon().isNull() &&
                        resources->item(0)->toolTip().contains(
                            QStringLiteral("assets")),
                    "Resource directory is missing its icon or details");
            const auto height = list->height();
            dialog->resize(dialog->width(), dialog->height() + 100);
            QApplication::processEvents();
            require(list->height() > height,
                    "Explicit scripts list did not use the extra tab height");
            dialog->reject();
            return;
        }
    }
}

void captureBundle() {
    for (auto widget : QApplication::topLevelWidgets()) {
        if (auto dialog = qobject_cast<QDialog *>(widget);
            dialog && dialog->isVisible()) {
            dialog->grab().save("/tmp/wing-project-bundle-details.png");
            dialog->reject();
            return;
        }
    }
}

void dismissMessage(QMessageBox *box) {
    if (auto *cancel = box->button(QMessageBox::Cancel)) {
        cancel->click();
    } else {
        box->reject();
    }
}

void cancelModal() {
    for (auto widget : QApplication::topLevelWidgets()) {
        if (auto box = qobject_cast<QMessageBox *>(widget);
            box && box->isVisible()) {
            dismissMessage(box);
            return;
        }
        for (auto box : widget->findChildren<QMessageBox *>()) {
            if (box->isVisible()) {
                dismissMessage(box);
                return;
            }
        }
    }
}

void changeProjectEntry(const QString &entry) {
    auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
    require(dialog, "Missing project properties dialog");
    for (auto *edit : dialog->findChildren<QLineEdit *>()) {
        if (edit->accessibleName() == QStringLiteral("Entry script")) {
            edit->setText(entry);
            dialog->findChild<QDialogButtonBox *>()
                ->button(QDialogButtonBox::Ok)
                ->click();
            return;
        }
    }
    dialog->reject();
}

void editProjectDependencies() {
    QTemporaryDir directory;
    const auto path = directory.filePath("dependency-probe.wluaproj");
    writeFile(directory.filePath("main.luau"), "return {}");
    writeFile(
        path,
        R"({"id":"Probe","name":"Probe","kind":"plugin","Dependencies":["Legacy:1.2",{"Id":"OptionalVersion"}]})");
    const auto opened = ScriptBuild::openProject(path);
    require(bool(opened), "Cannot open dependency fixture");
    ProjectDialog dialog(opened.project, nullptr);
    auto *tabs = dialog.findChild<QTabWidget *>();
    auto *table = dialog.findChild<QTableWidget *>("dependencies");
    auto *add = dialog.findChild<QPushButton *>("addDependency");
    auto *remove = dialog.findChild<QPushButton *>("removeDependency");
    auto *buttons = dialog.findChild<QDialogButtonBox *>();
    auto *error = dialog.findChild<QLabel *>("dependencyError");
    require(tabs && table && add && remove && buttons && error &&
                tabs->isTabVisible(3),
            "Plugin dependency controls are missing");
    auto *ok = buttons->button(QDialogButtonBox::Ok);
    dialog.show();
    tabs->setCurrentIndex(3);
    QApplication::processEvents();
    const auto cell = [table](int row, int column) {
        auto *editor =
            qobject_cast<QLineEdit *>(table->cellWidget(row, column));
        require(editor, "Missing dependency field");
        return editor;
    };
    require(table->rowCount() == 2 && cell(0, 0)->text() == "Legacy" &&
                cell(0, 1)->text() == "1.2" &&
                cell(1, 0)->text() == "OptionalVersion" &&
                cell(1, 1)->text().isEmpty() && ok->isEnabled(),
            "Existing dependency declarations did not populate the table");
    auto *version = cell(0, 1);
    const auto tableGeometry = table->geometry();
    const auto buttonsGeometry = buttons->geometry();
    version->setText("invalid");
    QApplication::processEvents();
    require(!ok->isEnabled() && error->isVisible() &&
                version->actions().constFirst()->isVisible(),
            "Invalid version was not highlighted or did not block saving");
    require(table->geometry() == tableGeometry &&
                buttons->geometry() == buttonsGeometry,
            "Showing the validation message moved the table or buttons");
    dialog.accept();
    require(dialog.result() != QDialog::Accepted && dialog.isVisible(),
            "Direct accept saved an invalid dependency");
    version->setText("2.0");
    QApplication::processEvents();
    require(ok->isEnabled() && error->isHidden() &&
                !version->actions().constFirst()->isVisible(),
            "Fixing the version did not clear the warning");
    require(table->geometry() == tableGeometry &&
                buttons->geometry() == buttonsGeometry,
            "Hiding the validation message moved the table or buttons");
    cell(1, 0)->setFocus();
    require(table->currentRow() == 1,
            "Focusing a dependency did not select its row");
    remove->click();
    add->click();
    require(table->rowCount() == 2, "Cannot add and remove dependencies");
    auto *id = cell(1, 0);
    require(!ok->isEnabled() && error->isVisible() &&
                id->actions().constFirst()->isVisible(),
            "Missing plugin ID did not block saving");
    id->setText("invalid-id");
    require(!ok->isEnabled() && id->actions().constFirst()->isVisible(),
            "Invalid plugin ID was not highlighted");
    const auto overlongId =
        QStringLiteral("ABCDEFGHIJKLMNOPQRSTUVWXYZ01234567890");
    id->setText(overlongId);
    require(!ok->isEnabled() && id->actions().constFirst()->isVisible(),
            "Overlong plugin ID was not highlighted");
    id->setText(overlongId.chopped(1));
    require(ok->isEnabled(), "Maximum-length plugin ID was rejected");
    id->setText("Added");
    require(ok->isEnabled() && error->isHidden() &&
                !id->actions().constFirst()->isVisible(),
            "Fixing the plugin ID did not restore saving");
    ok->click();
    require(dialog.result() == QDialog::Accepted,
            "Valid dependencies could not be accepted");
    const auto saved = ScriptBuild::saveProject(dialog.project());
    require(bool(saved), "Cannot save edited dependencies");
    const auto reopened = ScriptBuild::openProject(path);
    const QJsonArray expected{QJsonObject{{"Id", "Legacy"}, {"Version", "2.0"}},
                              QJsonObject{{"Id", "Added"}}};
    require(reopened &&
                reopened.project.metadata.value("Dependencies").toArray() ==
                    expected,
            "Dependency edits did not persist");
}

void checkBuildStatus(const QProgressBar &progress, const QLabel &status) {
    require(progress.isVisible() && !progress.isTextVisible() &&
                progress.minimum() == 0 && progress.maximum() == 0,
            "The status bar did not show an indeterminate build indicator");
    QElapsedTimer elapsed;
    elapsed.start();
    while (!progress.isHidden() && elapsed.elapsed() < 5000) {
        QApplication::processEvents();
        QThread::msleep(10);
    }
    require(progress.isHidden() && status.isVisible() &&
                status.text() == QStringLiteral("Build complete") &&
                !QApplication::activeModalWidget(),
            "Build completion was not shown in the status bar");
}

void selectSourcePackage() {
    for (auto *widget : QApplication::topLevelWidgets()) {
        auto *dialog = qobject_cast<QDialog *>(widget);
        if (!dialog || !dialog->isVisible() ||
            dialog->windowTitle() != QStringLiteral("Package")) {
            continue;
        }
        auto *buttons = dialog->findChild<QDialogButtonBox *>();
        auto *mode = dialog->findChild<QCheckBox *>();
        require(buttons && mode, "Missing package format or action");
        auto *packageButton = buttons->button(QDialogButtonBox::Ok);
        if (packageButton && packageButton->isEnabled()) {
            require(mode->isChecked(),
                    "Packaging did not use the project default");
            mode->setChecked(false);
            dialog->grab().save("/tmp/wing-project-package.png");
            packageButton->click();
        }
        return;
    }
    cancelModal();
}
} // namespace

int main(int argc, char **argv) {
    qputenv("WINGHEX_CERT_SKIP", "1");
    QTemporaryDir workspace;
    QDir directory(workspace.filePath("project"));
    require(QDir().mkpath(directory.absolutePath()), "Cannot create project");
    qputenv("XDG_CONFIG_HOME", workspace.filePath("config").toUtf8());
    qputenv("XDG_DATA_HOME", workspace.filePath("data").toUtf8());
    QApplication app(argc, argv);
    app.setOrganizationName("WingProjectProbe");
    app.setApplicationName("ProjectProbe");
    QCommandLineParser parser;
    StartupOptions::configureParser(parser);
    ApplicationMode::initialize(
        StartupOptions::parse(parser, {"probe", "--script"}));
    const auto project = directory.filePath("example.wluaproj");
    initializeUiServices(true);
    ScriptEnvironment environment;
    environment.loadPlugins();
    require(ScriptEnvironment::initializeMachine() &&
                ScriptEnvironment::finishRegistration(),
            "Cannot initialize host");
    auto &manager = SettingManager::instance();
    writeFile(
        project,
        R"({"id":"Example","name":"Example","entry":"main.luau","resources":["assets"],"scripts":["module.luau"]})");
    QDir().mkpath(directory.filePath("assets"));
    writeFile(directory.filePath("assets/README.md"),
              "# Example\n\nPackage documentation\n");
    writeFile(directory.filePath("assets/LICENSE"), "Example license text");
    const auto luaResource = directory.filePath("assets/snippet.luau");
    writeFile(luaResource, "# Example input");
    const auto binaryResource = directory.filePath("assets/blob.bin");
    writeFile(binaryResource, QByteArray(64, '\0'));
    writeFile(directory.filePath("main.luau"), "return require('./module')");
    editProjectDependencies();
    writeFile(directory.filePath("module.luau"),
              "local value = {}\nreturn value");
    writeFile(directory.filePath("unused.luau"), "return {}");
    writeFile(directory.filePath(".luaurc"), "{}");
    const auto outside = workspace.filePath("outside.luau");
    writeFile(outside, "return {}");
    const auto direct = workspace.filePath("direct.luau");
    writeFile(direct, "return {}");
    const auto picked = workspace.filePath("picked.luau");
    writeFile(picked, "return {}");
    const auto legacy = workspace.filePath("legacy.luau");
    writeFile(legacy, "-- Recent file fixture\nreturn {}");
    RecentFileManager::RecentInfo legacyHistory;
    legacyHistory.url = QUrl::fromLocalFile(legacy);
    legacyHistory.cursorRow = 1;
    legacyHistory.cursorCol = 4;
    const QPair<qsizetype, qsizetype> savedLegacyPosition{0, 5};
    auto moduleHistory = legacyHistory;
    moduleHistory.url = QUrl::fromLocalFile(directory.filePath("module.luau"));
    manager.setRecentScriptFiles({legacyHistory, moduleHistory});
#ifdef Q_OS_UNIX
    require(QFile::link(outside, directory.filePath("outside-link.luau")),
            "Cannot link external entry fixture");
#endif
    {
        ScriptingDialog window(ScriptingDialog::CloseBehavior::CloseEditors);
        window.initConsole();
        window.resize(1400, 900);
        window.show();
        app.processEvents();
        const auto *projectDock = window.findChild<ads::CDockWidget *>(
            QStringLiteral("ScriptProject"));
        require(projectDock && projectDock->isAutoHide(),
                "Project sidebar is not available without a project");
        auto *manager = window.findChild<ads::CDockManager *>();
        require(manager, "Missing dock manager");
        const auto dock = [manager](const char *name) {
            auto *widget = manager->findDockWidget(QString::fromLatin1(name));
            require(widget,
                    qPrintable(QStringLiteral("Missing expected dock: %1")
                                   .arg(QString::fromLatin1(name))));
            return widget;
        };
        auto *variables = dock("Variables");
        auto *watch = dock("WatchVars");
        auto *diagnostics = dock("Diagnosis");
        require(
            variables->dockAreaWidget() == dock("Symbol")->dockAreaWidget() &&
                watch->dockAreaWidget() ==
                    dock("StackTrace")->dockAreaWidget() &&
                diagnostics->dockAreaWidget() ==
                    dock("ConsoleOutput")->dockAreaWidget() &&
                variables->dockAreaWidget()->currentDockWidget() == variables &&
                watch->dockAreaWidget()->currentDockWidget() == watch &&
                diagnostics->dockAreaWidget()->currentDockWidget() ==
                    diagnostics,
            "Incorrect default dock groups or initial tabs");
        const auto position = [manager](ads::CDockWidget *widget) {
            return widget->dockAreaWidget()->mapTo(manager, QPoint());
        };
        auto *central = dock("CentralWidget");
        require(position(variables).x() > position(central).x() &&
                    position(watch).x() == position(variables).x() &&
                    position(watch).y() > position(variables).y() &&
                    position(diagnostics).x() == position(central).x() &&
                    position(diagnostics).y() > position(central).y(),
                "Incorrect default dock geometry");
        const double rightFraction =
            double(variables->dockAreaWidget()->width()) / manager->width();
        const double outputFraction =
            double(diagnostics->dockAreaWidget()->height()) / manager->height();
        require(rightFraction > 0.32 && rightFraction < 0.47 &&
                    outputFraction > 0.32 && outputFraction < 0.47,
                "Default pane proportions are unreadable");
        require(window.openDocument(luaResource),
                "Cannot open standalone Lua source");
        auto *snippet = findEditor(luaResource);
        require(snippet && snippet->isScriptMode(),
                "Standalone Lua source did not use Luau mode");
        verifyTypingDiagnostics(snippet);
        const auto entryUrl =
            QUrl::fromLocalFile(directory.filePath("main.luau"));
        bool entryAnalyzed = false;
        QObject::connect(&LuauLanguageServer::instance(),
                         &LuauLanguageServer::sigOnDocumentAnalyzed, &window,
                         [&](const QUrl &uri, quint64,
                             const QVector<SemanticToken> &tokens) {
                             if (uri == entryUrl) {
                                 entryAnalyzed = !tokens.isEmpty();
                             }
                         });
        require(window.openDocumentWithHistory(project), "Cannot open project");
        require(window.openDocument(outside) && window.openDocument(legacy) &&
                    window.openDocumentWithHistory(direct),
                "Cannot open standalone script fixtures");
        auto *standaloneEditor = findEditor(legacy);
        require(standaloneEditor, "Cannot find the standalone script");
        standaloneEditor->setCursorPos(savedLegacyPosition);
        QTimer::singleShot(50, &window, [&] {
            auto *modal = QApplication::activeModalWidget();
            auto *picker = qobject_cast<QFileDialog *>(modal);
            require(picker, "Missing script file picker");
            require(picker->directory().absolutePath() == workspace.path(),
                    "The script picker did not use the last opened directory");
            auto *fileName =
                picker->findChild<QLineEdit *>(QStringLiteral("fileNameEdit"));
            require(fileName, "Missing script file name field");
            fileName->setText(picked);
            QTimer::singleShot(500, picker, &QFileDialog::reject);
            require(QMetaObject::invokeMethod(picker, "accept"),
                    "Cannot confirm the script file picker");
        });
        require(QMetaObject::invokeMethod(&window, "on_openfile"),
                "Cannot open a script from the file picker");
        const auto actions = window.findChildren<QAction *>();
        require(
            std::any_of(actions.cbegin(), actions.cend(),
                        [](const QAction *action) {
                            return action->text() ==
                                   QStringLiteral("picked.luau");
                        }),
            "The script opened from the picker is missing from Recent files");
        require(!snippet->isScriptMode() && !snippet->editor()->completer(),
                "Project Lua resource kept language analysis and completion");
        auto view = window.findChild<ScriptProjectView *>();
        require(view && view->project().path == project,
                "Missing active project");
        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < 600) {
            app.processEvents();
            QThread::msleep(10);
        }
        require(entryAnalyzed, "Project entry did not receive semantic tokens");
        auto *proxy = qobject_cast<QSortFilterProxyModel *>(view->model());
        require(proxy, "Missing project inventory filter");
        auto *model = qobject_cast<QFileSystemModel *>(proxy->sourceModel());
        require(model, "Missing project filesystem model");
        require(proxy->columnCount(view->rootIndex()) == 2 &&
                    proxy->headerData(1, Qt::Horizontal).toString() ==
                        QStringLiteral("Build status"),
                "Project model should expose only the name and build status");
        const auto entryIndex =
            proxy->mapFromSource(model->index(directory.filePath("main.luau")));
        const auto moduleIndex = proxy->mapFromSource(
            model->index(directory.filePath("module.luau")));
        require(entryIndex.isValid() && moduleIndex.isValid(),
                "Missing project scripts for the history test");
        view->doubleClicked(entryIndex);
        view->doubleClicked(moduleIndex);
        require(proxy->mapFromSource(
                         model->index(directory.filePath("module.luau")))
                        .isValid() &&
                    !proxy
                         ->mapFromSource(
                             model->index(directory.filePath("unused.luau")))
                         .isValid() &&
                    !proxy->mapFromSource(model->index(project)).isValid(),
                "Project tree shows a file outside the build inventory");
        const auto config = directory.filePath(".luaurc");
        const auto configIndex = proxy->mapFromSource(model->index(config));
        require(configIndex.isValid(),
                "Project tree omitted an included hidden configuration file");
        view->doubleClicked(configIndex);
        auto *configEditor = findEditor(config);
        require(configEditor && !configEditor->isScriptMode() &&
                    configEditor->editor()->syntaxDefinition().name() ==
                        QStringLiteral("JSON"),
                "Project tree cannot open the configuration for JSON editing");
        QTextCursor configCursor(configEditor->editor()->document());
        configCursor.movePosition(QTextCursor::End);
        configCursor.insertText(QStringLiteral("\n"));
        require(configEditor->save(), "Cannot save the project configuration");
        const auto resource = directory.filePath("assets/README.md");
        const auto resourceIndex = proxy->mapFromSource(model->index(resource));
        require(resourceIndex.isValid() && window.openDocument(resource),
                "Project text resource cannot be opened");
        auto *resourceEditor = findEditor(resource);
        require(
            resourceEditor && !resourceEditor->isScriptMode() &&
                !resourceEditor->editor()->completer() &&
                resourceEditor->editor()->syntaxDefinition().name() ==
                    QStringLiteral("Markdown"),
            "Project text resource did not use default Markdown highlighting");
        auto *resourceDocument = resourceEditor->editor()->document();
        QTextCursor cursor(resourceDocument);
        cursor.movePosition(QTextCursor::End);
        cursor.insertText(QStringLiteral("Edited in resource mode\n"));
        require(resourceEditor->save(), "Cannot save text resource");
        QFile savedResource(resource);
        require(
            savedResource.open(QIODevice::ReadOnly) &&
                savedResource.readAll().endsWith("Edited in resource mode\n"),
            "Resource edits did not reach the original file");
        require(!window.openDocument(binaryResource) &&
                    !findEditor(binaryResource),
                "Binary resource entered the text editor");
        auto *sidebar = projectDock->autoHideDockContainer();
        sidebar->collapseView(false);
        app.processEvents();
        require(view->width() >= 410, "Project sidebar opens too narrow");
        view->expand(resourceIndex.parent());
        const auto resourcePosition = view->visualRect(resourceIndex).center();
        const auto blankPosition =
            view->viewport()->rect().bottomRight() - QPoint(2, 2);
        require(view->indexAt(resourcePosition) == resourceIndex &&
                    !view->indexAt(blankPosition).isValid(),
                "Cannot locate the resource row and project tree background");
        const auto showInShell = ScriptProjectView::tr("Show in file manager");
        const auto copyPath = ScriptProjectView::tr("Copy path");
        const auto copyRelativePath =
            ScriptProjectView::tr("Copy relative path");
        const auto inspectProjectMenu = [&](const QPoint &position,
                                            const QString &actionText) {
            QStringList labels;
            QTimer inspectMenu;
            inspectMenu.setSingleShot(true);
            QObject::connect(&inspectMenu, &QTimer::timeout, view, [&] {
                if (auto *menu = qobject_cast<QMenu *>(
                        QApplication::activePopupWidget())) {
                    for (auto *action : menu->actions()) {
                        if (action->isEnabled() && !action->isSeparator()) {
                            labels.append(action->text());
                            if (action->text() == actionText) {
                                action->trigger();
                            }
                        }
                    }
                    menu->close();
                }
            });
            inspectMenu.start(0);
            QContextMenuEvent event(QContextMenuEvent::Mouse, position,
                                    view->viewport()->mapToGlobal(position));
            QApplication::sendEvent(view->viewport(), &event);
            return labels;
        };
        require(inspectProjectMenu(resourcePosition, copyPath) ==
                        QStringList{ScriptProjectView::tr("Open file"),
                                    showInShell, copyPath, copyRelativePath} &&
                    QApplication::clipboard()->text() ==
                        QDir::toNativeSeparators(resource),
                "Project file menu cannot copy the absolute path");
        const auto toasts = window.findChildren<Toast *>();
        require(
            std::any_of(toasts.cbegin(), toasts.cend(),
                        [](const Toast *toast) { return toast->isVisible(); }),
            "Copying a project path did not show a Toast");
        inspectProjectMenu(resourcePosition, copyRelativePath);
        require(QApplication::clipboard()->text() ==
                    QStringLiteral("assets/README.md"),
                "Project file menu cannot copy the relative path");
        require(inspectProjectMenu(blankPosition, copyPath) ==
                        QStringList{showInShell, copyPath} &&
                    QApplication::clipboard()->text() ==
                        QDir::toNativeSeparators(directory.absolutePath()),
                "Project background menu cannot copy the project root");
        sidebar->collapseView(true);
        verifyRequireStepping(project, directory.filePath("main.luau"),
                              directory.filePath("module.luau"));
        require(window.windowTitle().contains("Example"),
                "Missing project title");
        for (const auto &text :
             {QStringLiteral("New project"),
              QStringLiteral("Project properties"), QStringLiteral("Compile"),
              QStringLiteral("Package")}) {
            bool found = false;
            for (auto button : window.findChildren<QToolButton *>()) {
                found = found || button->text() == text;
            }
            require(found, "Missing project action");
        }
        cursor.insertText(QStringLiteral("Unsaved resource edit\n"));
        QTimer::singleShot(50, &window, [] {
            changeProjectEntry(QStringLiteral("./module.luau"));
        });
        require(QMetaObject::invokeMethod(&window, "on_projectproperties"),
                "Cannot open project properties");
        const auto saved = ScriptBuild::openProject(project);
        require(saved && saved.project.entry == QStringLiteral("module.luau") &&
                    view->project().entry == saved.project.entry,
                "Confirming project properties did not persist the entry");

        require(resourceEditor->isModified(),
                "Confirming project properties saved a resource editor");
        QTimer cancelTimer;
        QObject::connect(&cancelTimer, &QTimer::timeout, &window, cancelModal);
        cancelTimer.start(25);
        require(!window.closeProject(), "Cancel closed the project");
        cancelTimer.stop();
        require(resourceEditor->isModified() && !view->rootPath().isEmpty(),
                "Cancel lost the unsaved project file");
        require(resourceEditor->save(), "Cannot save project resource");
        writeFile(directory.filePath("assets/entry.luau"), "return {}");
        auto changed = view->project();
        changed.entry = QStringLiteral("assets/entry.luau");
        require(bool(ScriptBuild::saveProject(changed)),
                "Cannot save resource conflict fixture");
        view->reloadProject();
        timer.restart();
        while (timer.elapsed() < 800) {
            app.processEvents();
            QThread::msleep(10);
        }
        require(model &&
                    model
                        ->data(model->index(
                                   directory.filePath("assets/entry.luau")),
                               Qt::ToolTipRole)
                        .toString()
                        .contains(QStringLiteral("Resource/script conflict")),
                "Entry lost its resource conflict marker");
        require(model
                    ->data(model->index(directory.filePath("assets")),
                           Qt::ToolTipRole)
                    .toString()
                    .contains(QStringLiteral("Resource/script conflict")),
                "Resource directory lost its conflict marker");
        changed.entry = QStringLiteral("module.luau");
        changed.packageBytecode = true;
        require(bool(ScriptBuild::saveProject(changed)),
                "Cannot restore project entry");
        view->reloadProject();
        QTimer::singleShot(50, &window, captureProperties);
        require(QMetaObject::invokeMethod(&window, "on_projectproperties"),
                "Cannot open project properties");
        QTemporaryDir artifacts;
        const auto bundle = artifacts.filePath("example.wscr");
        require(bool(ScriptBuild::build(project, bundle, true)),
                "Cannot build details fixture");
        QTimer::singleShot(50, &window, captureBundle);
        require(window.openDocument(bundle), "Cannot open bundle details");
        ScriptPluginPackage packaged;
        require(
            bool(packaged.load(bundle)) &&
                packaged.metadata().value(QStringLiteral("mode")).toString() ==
                    QStringLiteral("bytecode"),
            "Packaging ignored the saved project bytecode preference");
        auto *buildProgress =
            window.findChild<QProgressBar *>(QStringLiteral("buildProgress"));
        auto *buildStatus =
            window.findChild<QLabel *>(QStringLiteral("buildStatus"));
        require(buildProgress && buildStatus && buildProgress->isHidden(),
                "The build indicator should be hidden before packaging");
        auto *operation = window.findChild<QLabel *>(
            QStringLiteral("script.operationStatus"));
        require(operation && operation->text().isEmpty(),
                "Missing idle operation status");
        auto *accessible = QAccessible::queryAccessibleInterface(buildProgress);
        require(accessible && accessible->role() == QAccessible::ProgressBar &&
                    accessible->text(QAccessible::Name) ==
                        QStringLiteral("Script build progress"),
                "Build progress is missing its accessible role or name");
        bool cancelledWhileChoosing = false;
        QTimer::singleShot(50, &window, [&] {
            auto *picker =
                qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
            require(picker, "Missing compile output directory picker");
            cancelledWhileChoosing =
                operation->text() == QStringLiteral("Choose build output");
            picker->reject();
        });
        require(QMetaObject::invokeMethod(&window, "on_compilescript") &&
                    cancelledWhileChoosing && operation->text().isEmpty() &&
                    buildProgress->isHidden(),
                "Compile output cancellation left an incorrect status");
        QTimer packagingTimer;
        QObject::connect(&packagingTimer, &QTimer::timeout, &window,
                         selectSourcePackage);
        packagingTimer.start(25);
        require(QMetaObject::invokeMethod(&window, "on_packageproject"),
                "Cannot open package dialog");
        packagingTimer.stop();
        require(operation->text().isEmpty(),
                "Output selection status persisted after build submission");
        checkBuildStatus(*buildProgress, *buildStatus);
        ScriptPluginPackage sourcePackage;
        require(bool(sourcePackage.load(workspace.filePath("example.wscr"))) &&
                    sourcePackage.metadata().value("mode").toString() ==
                        QStringLiteral("source"),
                "Package dialog could not override the bytecode default");
        require(ScriptBuild::openProject(project).project.packageBytecode,
                "Package dialog changed the saved project default");
        QTimer::singleShot(50, &window, [&artifacts] {
            auto *picker =
                qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
            require(picker, "Missing compile output directory picker");
            auto *fileName =
                picker->findChild<QLineEdit *>(QStringLiteral("fileNameEdit"));
            require(fileName, "Missing compile output directory field");
            fileName->setText(artifacts.path());
            QTimer::singleShot(500, picker, &QFileDialog::reject);
            require(QMetaObject::invokeMethod(picker, "accept"),
                    "Cannot confirm the compile output folder");
        });
        require(QMetaObject::invokeMethod(&window, "on_compilescript"),
                "Cannot start project compilation");
        require(operation->text().isEmpty(),
                "Output selection status persisted after build submission");
        checkBuildStatus(*buildProgress, *buildStatus);
        require(QFile::exists(artifacts.filePath(
                    "example.wluaproj-compiled/module.luauc")),
                "Project compilation did not publish the entry bytecode");
        app.processEvents();
        window.grab().save("/tmp/wing-project-editor.png");
        timer.restart();
        while (buildStatus->isVisible() && timer.elapsed() < 7000) {
            app.processEvents();
            QThread::msleep(10);
        }
        require(buildStatus->isHidden(), "The build status did not disappear");
        require(window.closeProject(), "Cannot close saved project");
        require(window.about2Close(), "Cannot close editors");
        require(window.close(), "Cannot close the script window");
        require(SettingManager::instance().lastUsedScriptPath() ==
                    artifacts.path(),
                "The script window did not save the last opened directory");
    }
    const auto projectUrl = QUrl::fromLocalFile(project);
    const auto history = manager.recentScriptProjects();
    const auto fileHistory = manager.recentScriptFiles();
    require(fileHistory.size() == 4 &&
                fileHistory[0].url == QUrl::fromLocalFile(picked) &&
                fileHistory[1].url == QUrl::fromLocalFile(direct) &&
                fileHistory[2].url == legacyHistory.url &&
                fileHistory[2].cursorRow == savedLegacyPosition.first &&
                fileHistory[2].cursorCol == savedLegacyPosition.second &&
                fileHistory[3].url == moduleHistory.url &&
                fileHistory[3].cursorRow == moduleHistory.cursorRow &&
                fileHistory[3].cursorCol == moduleHistory.cursorCol,
            "Closing a script should update its existing history entry");
    require(!history.isEmpty() && history.front().url == projectUrl &&
                history.front().isWorkSpace,
            "The project was not saved to workspace history");
    const QPair<qsizetype, qsizetype> moved{0, 2};
    {
        ScriptingDialog window(
            ScriptingDialog::CloseBehavior::HideWithOpenEditors);
        window.initConsole();
        QAction *projectAction = nullptr;
        QAction *scriptAction = nullptr;
        for (auto *action : window.findChildren<QAction *>()) {
            if (action->text() == QStringLiteral("example.wluaproj")) {
                projectAction = action;
            } else if (action->text() == QStringLiteral("legacy.luau")) {
                scriptAction = action;
            }
        }
        require(scriptAction, "Missing recent script action");
        scriptAction->trigger();
        auto *legacyEditor = findEditor(legacy);
        require(legacyEditor &&
                    legacyEditor->cursorPosValue() == savedLegacyPosition,
                "Reopening a recent script did not restore its cursor");
        legacyEditor->setCursorPos(moved);
        scriptAction->trigger();
        require(findEditor(legacy) == legacyEditor &&
                    legacyEditor->cursorPosValue() == moved,
                "Reopening an active script moved its cursor");
        require(legacyEditor->save(direct), "Cannot save a recent script as");
        require(projectAction && projectAction->font().underline(),
                "The recent menu did not present the project as a workspace");
        auto *projectMenu = qobject_cast<QMenu *>(projectAction->parent());
        require(projectMenu, "Missing project history menu");
        bool verifiedDetails = false;
        for (auto *action : projectMenu->actions()) {
            if (action->text() == QStringLiteral("Remove item")) {
                QTimer::singleShot(50, &window, [&] {
                    auto *dialog = qobject_cast<QDialog *>(
                        QApplication::activeModalWidget());
                    require(dialog, "Missing history dialog");
                    const auto *browser = dialog->findChild<QTextBrowser *>();
                    require(browser, "Missing history details");
                    const auto text = browser->toPlainText();
                    verifiedDetails =
                        text.contains(QDir::toNativeSeparators(project)) &&
                        text.contains(QStringLiteral("File size")) &&
                        text.contains(QStringLiteral("Last modified")) &&
                        text.contains(QStringLiteral("Entry script")) &&
                        text.contains(QStringLiteral("module.luau"));
                    dialog->reject();
                });
                action->trigger();
                break;
            }
        }
        require(verifiedDetails, "Project history details are incomplete");
        projectAction->trigger();
        const auto *view = window.findChild<ScriptProjectView *>();
        require(view && view->project().path == project &&
                    window.windowTitle().contains(QStringLiteral("Example")),
                "The recent menu did not reopen the project");
        const auto entryPath = view->entryPath();
        auto *entryEditor = findEditor(entryPath);
        require(entryEditor, "Cannot open the restored entry");
        projectAction->trigger();
        require(findEditor(entryPath) == entryEditor,
                "Selecting the active project replaced its open editor");
        require(window.about2Close(), "Cannot close reopened editors");
    }
    const auto updatedHistory = manager.recentScriptFiles();
    require(updatedHistory.size() == fileHistory.size() &&
                updatedHistory[1].url == fileHistory[1].url &&
                updatedHistory[1].cursorRow == moved.first &&
                updatedHistory[1].cursorCol == moved.second &&
                updatedHistory[2].url == fileHistory[2].url &&
                updatedHistory[2].cursorRow == savedLegacyPosition.first &&
                updatedHistory[2].cursorCol == savedLegacyPosition.second,
            "Closing a renamed script should update its current path only");
    std::puts("Project actions, resource editing and history passed");
}
