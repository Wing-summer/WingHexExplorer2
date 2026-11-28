// Copyright (C) 2026 WingSummer SPDX-License-Identifier: AGPL-3.0-only

#include <cstdio>
#include <stdexcept>

#include <QElapsedTimer>
#include <QFileDevice>
#include <QKeyEvent>
#include <QMessageBox>
#include <QProcess>
#include <QProcessEnvironment>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTimer>

#include "QConsoleWidget/commandhistorymanager.h"

#include "class/application/appmanager.h"
#include "class/file/fileutilities.h"
#include "class/settings/settingmanager.h"
#include "control/console/scriptingconsole.h"
#include "settings/scriptsettingdialog.h"
#include "utilities.h"

namespace {
const QString OldCommand = QStringLiteral("local x = 1\nreturn x");
const QString OlderCommand = QStringLiteral("return 0");
const QString NewCommand = QStringLiteral("local history_probe = 42");

void require(bool condition, const char *message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

void keyPress(QWidget &widget, Qt::Key key) {
    QKeyEvent event(QEvent::KeyPress, key, Qt::NoModifier);
    QApplication::sendEvent(&widget, &event);
}

void setInput(ScriptingConsole &console, const QString &draft) {
    console.setMode(QConsoleWidget::Input);
    auto cursor = console.textCursor();
    cursor.movePosition(QTextCursor::End);
    cursor.insertText(draft);
    cursor.setPosition(console.currentHeaderPos());
    console.setTextCursor(cursor);
}

bool confirmClear(QPushButton &button, QMessageBox::StandardButton choice,
                  QMessageBox::Icon resultIcon = QMessageBox::NoIcon) {
    bool defaultIsCancel = false;
    auto observedIcon = QMessageBox::NoIcon;
    QTimer timer;
    QObject::connect(&timer, &QTimer::timeout, &button, [&] {
        auto *modal = QApplication::activeModalWidget();
        auto *box = modal ? modal->findChild<QMessageBox *>() : nullptr;
        if (!box) {
            return;
        }
        if (box->icon() == QMessageBox::Question) {
            defaultIsCancel =
                box->defaultButton() == box->button(QMessageBox::Cancel);
            box->button(choice)->click();
        } else {
            observedIcon = box->icon();
            box->button(QMessageBox::Ok)->click();
        }
    });
    timer.start(10);
    button.click();
    return defaultIsCancel && observedIcon == resultIcon;
}

void clearHistory(MainWindow &window) {
    auto *mainConsole = window.findChild<ScriptingConsole *>();
    require(mainConsole, "Missing main window console");
    require(QMetaObject::invokeMethod(&window, "on_scriptwindow"),
            "Cannot open script window");
    auto *scriptWindow = window.findChild<ScriptingDialog *>();
    require(scriptWindow, "Missing script window");
    auto *scriptConsole = scriptWindow->findChild<ScriptingConsole *>();
    require(scriptConsole && scriptConsole != mainConsole,
            "Missing independent script window console");

    ScriptSettingDialog settings(&window);
    settings.show();
    auto *clear =
        settings.findChild<QPushButton *>(QStringLiteral("clearInputHistory"));
    require(clear && clear->isEnabled(), "Missing clear action");
    require(!settings.containUnsavedChanges(), "Unexpected pending settings");

    const auto mainOutput = mainConsole->toPlainText();
    const auto scriptOutput = scriptConsole->toPlainText();
    const auto mainDraft = QStringLiteral("local draft = 1\nreturn draft");
    const auto scriptDraft = QStringLiteral("local another = 2");
    setInput(*mainConsole, mainDraft);
    setInput(*scriptConsole, scriptDraft);
    keyPress(*mainConsole, Qt::Key_Up);
    require(mainConsole->getCommandLine() == OldCommand,
            "Multiline recall failed");
    keyPress(*mainConsole, Qt::Key_Up);
    require(mainConsole->getCommandLine() == OlderCommand,
            "History order changed");
    auto cursor = mainConsole->textCursor();
    cursor.movePosition(QTextCursor::End);
    mainConsole->setTextCursor(cursor);
    keyPress(*mainConsole, Qt::Key_Down);
    require(mainConsole->getCommandLine() == OldCommand,
            "Down did not recall the newer command");

    keyPress(*scriptConsole, Qt::Key_Up);
    require(scriptConsole->getCommandLine() == OldCommand &&
                mainConsole->getCommandLine() == OldCommand,
            "Browsing in one console changed the other");
    auto scriptCursor = scriptConsole->textCursor();
    scriptCursor.movePosition(QTextCursor::End);
    scriptConsole->setTextCursor(scriptCursor);
    keyPress(*scriptConsole, Qt::Key_Down);
    require(mainConsole->getCommandLine() == OldCommand &&
                scriptConsole->getCommandLine() == scriptDraft,
            "Down did not restore the second console's own draft");
    scriptCursor = scriptConsole->textCursor();
    scriptCursor.setPosition(scriptConsole->currentHeaderPos());
    scriptConsole->setTextCursor(scriptCursor);
    keyPress(*scriptConsole, Qt::Key_Up);
    require(scriptConsole->getCommandLine() == OldCommand,
            "Cannot resume browsing in the second console");

    const auto path = FileUtilities::filePath(
        Utilities::getAppDataPath(), QStringLiteral(".command_history.lst"));
    const auto expectedDisk = QStringList{OlderCommand, OldCommand};
    require(confirmClear(*clear, QMessageBox::Cancel),
            "Cancel was not the default action");
    require(CommandHistoryManager::load() == expectedDisk &&
                mainConsole->getCommandLine() == OldCommand &&
                scriptConsole->getCommandLine() == OldCommand,
            "Cancel changed disk or console history");

    const auto backup = path + QStringLiteral(".backup");
    require(FileUtilities::renamePath(path, backup) &&
                FileUtilities::ensureDirectory(path),
            "Cannot set up blocked history path");
    require(confirmClear(*clear, QMessageBox::Yes, QMessageBox::Critical),
            "Save failure was not reported");
    require(FileUtilities::removeEmptyDirectory(path) &&
                FileUtilities::renamePath(backup, path),
            "Cannot restore the history path");
    require(CommandHistoryManager::load() == expectedDisk &&
                QConsoleWidget::history() ==
                    QStringList{OldCommand, OlderCommand} &&
                mainConsole->getCommandLine() == OldCommand &&
                scriptConsole->getCommandLine() == OldCommand,
            "A failed clear changed history or active input");

    require(confirmClear(*clear, QMessageBox::Yes, QMessageBox::Information),
            "Successful clear was not reported");
    const auto stored = FileUtilities::readData(path, 1024);
    require(stored && stored.bytes.isEmpty() &&
                CommandHistoryManager::load().isEmpty() &&
                QConsoleWidget::history().isEmpty(),
            "Confirmed clear did not persist immediately");
    require(mainConsole->toPlainText().left(mainConsole->currentHeaderPos()) ==
                    mainOutput &&
                scriptConsole->toPlainText().left(
                    scriptConsole->currentHeaderPos()) == scriptOutput &&
                mainConsole->getCommandLine() == mainDraft &&
                scriptConsole->getCommandLine() == scriptDraft,
            "Clear changed output or lost a draft");
    for (auto *console : {mainConsole, scriptConsole}) {
        const auto text = console->toPlainText();
        keyPress(*console, Qt::Key_Up);
        keyPress(*console, Qt::Key_Down);
        require(console->toPlainText() == text, "Cleared history was recalled");
    }
    require(!settings.containUnsavedChanges(),
            "Clear marked the settings page dirty");
}

void submitNewCommand(MainWindow &window) {
    auto *console = window.findChild<ScriptingConsole *>();
    require(console, "Missing main window console");
    setInput(*console, NewCommand);
    keyPress(*console, Qt::Key_Return);
    QElapsedTimer timer;
    timer.start();
    while (console->mode() != QConsoleWidget::Input && timer.elapsed() < 5000) {
        QApplication::processEvents();
    }
    require(QConsoleWidget::history() == QStringList{NewCommand},
            "New console command was not recorded");
}

int child(int argc, char **argv, const QByteArray &phase) {
    require(qEnvironmentVariableIsSet("WING_CONSOLE_HISTORY_PROBE"),
            "Run the console history probe without arguments");
    AppManager app(argc, argv);
    app.setOrganizationName(QStringLiteral("WingConsoleHistoryProbe"));
    app.setApplicationName(QStringLiteral("WingConsoleHistoryProbe"));
    app.setApplicationVersion(QStringLiteral(WINGHEX_VERSION));
    if (phase == "seed") {
        require(CommandHistoryManager::save({OldCommand, OlderCommand}) ==
                    QFileDevice::NoError,
                "Cannot seed console history");
        return 0;
    }

    auto &settings = SettingManager::instance();
    settings.setDontUseSplash(true);
    settings.setEnablePlugin(false);
    settings.setCheckUpdate(false);
    settings.setScriptEnabled(true);
    app.initialize({});
    auto &window = *app.mainWindow();
    window.show();
    if (phase == "clear") {
        require(QConsoleWidget::history() ==
                    QStringList{OldCommand, OlderCommand},
                "Startup did not reload multiline history");
        clearHistory(window);
    } else if (phase == "append") {
        require(QConsoleWidget::history().isEmpty(),
                "Cleared history reappeared after restart");
        submitNewCommand(window);
    } else {
        require(QConsoleWidget::history() == QStringList{NewCommand},
                "New command did not survive a restart");
    }
    return 0;
}

int runProbe(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QTemporaryDir root;
    require(root.isValid(), "Cannot create temporary app data directory");
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("XDG_DATA_HOME"),
                       root.filePath(QStringLiteral("data")));
    environment.insert(QStringLiteral("XDG_CONFIG_HOME"),
                       root.filePath(QStringLiteral("config")));
    environment.insert(QStringLiteral("XDG_CACHE_HOME"),
                       root.filePath(QStringLiteral("cache")));
    environment.insert(QStringLiteral("TMPDIR"), root.path());
    environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
    environment.insert(QStringLiteral("WING_CONSOLE_HISTORY_PROBE"),
                       QStringLiteral("1"));
    for (const auto &phase :
         {QStringLiteral("seed"), QStringLiteral("clear"),
          QStringLiteral("append"), QStringLiteral("check")}) {
        QProcess process;
        process.setProcessEnvironment(environment);
        process.setProcessChannelMode(QProcess::MergedChannels);
        process.start(QCoreApplication::applicationFilePath(), {phase});
        if (!process.waitForFinished(20000) ||
            process.exitStatus() != QProcess::NormalExit ||
            process.exitCode() != 0) {
            process.kill();
            process.waitForFinished();
            std::fprintf(stderr, "%s: %s\n", qPrintable(phase),
                         process.readAll().constData());
            return 1;
        }
    }
    std::puts("Console history confirmation, cancellation, failure, drafts and "
              "restarts passed");
    return 0;
}
} // namespace

int main(int argc, char **argv) {
    try {
        return argc == 2 ? child(argc, argv, QByteArray(argv[1]))
                         : runProbe(argc, argv);
    } catch (const std::exception &error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
