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

#include "scriptingdialog.h"

#include <algorithm>
#include <chrono>
#include <exception>
#include <utility>

#include <QApplication>
#include <QClipboard>
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDialog>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QPainter>
#include <QPicture>
#include <QProgressBar>
#include <QStackedWidget>
#include <QStatusBar>
#include <QStyle>
#include <QTimer>
#include <QToolTip>
#include <QTreeView>
#include <QVBoxLayout>
#include <QtConcurrentRun>

#include "QWingRibbon/ribbontabcontent.h"
#include "Qt-Advanced-Docking-System/src/AutoHideDockContainer.h"
#include "Qt-Advanced-Docking-System/src/DockAreaWidget.h"
#include "Qt-Advanced-Docking-System/src/DockSplitter.h"
#include "Qt-Advanced-Docking-System/src/DockWidgetTab.h"
#include "WingCodeEdit/wingsymbolcenter.h"

#include "aboutsoftwaredialog.h"
#include "class/file/fileutilities.h"
#include "class/file/recenthistory.h"
#include "class/plugin/pluginsystem.h"
#include "class/settings/languagemanager.h"
#include "class/settings/messagecolors.h"
#include "class/settings/settingmanager.h"
#include "class/settings/thememanager.h"
#include "class/util/qkeysequences.h"
#include "control/delegate/wrappingitemdelegate.h"
#include "control/editor/scripteditor.h"
#include "control/editor/scriptprojectview.h"
#include "control/qtableviewext.h"
#include "control/tablecolumnwidthcontroller.h"
#include "control/toast.h"
#include "dialog/common/wingfiledialog.h"
#include "dialog/common/winginputdialog.h"
#include "dialog/common/wingmessagebox.h"
#include "dialog/mutisavedialog.h"
#include "dialog/saveresultdialog.h"
#include "dialog/scriptpackagedialog.h"
#include "luau/lsp/luaulanguageserver.h"
#include "luau/runtime/scriptchunk.h"
#include "luau/runtime/scriptmachine.h"
#include "luau/runtime/scriptsettings.h"
#include "model/idbtreemodel.h"
#include "model/idbwatchmodel.h"
#include "renamesymboldialog.h"
#include "scriptprojectdialog.h"
#include "settings/lspsettingdialog.h"
#include "settings/qeditconfig.h"
#include "utilities.h"

constexpr auto EMPTY_FUNC = [] {};

namespace {
void configureScriptTree(QTreeView *tree) {
    auto widths = new TableColumnWidthController(tree);
    QTableViewExt::ColumnWidthPolicy policy;
    policy.source = QTableViewExt::WidthSource::Weight;
    policy.update = QTableViewExt::WidthUpdate::Continuous;
    policy.minimumPixels =
        tree->fontMetrics().horizontalAdvance(QChar('0')) * 14 + 16;
    policy.weight = 2;
    widths->setPolicy(0, policy);
    policy.weight = 3;
    widths->setPolicy(1, policy);
}

QList<QPointer<ScriptEditor>>
openScriptEditors(const QList<ScriptEditor *> &editors,
                  const QString &root = {}) {
    QList<QPointer<ScriptEditor>> result;
    for (auto *editor : editors) {
        if (editor && editor->isDocumentOpen() &&
            (root.isEmpty() ||
             FileUtilities::containsPath(root, editor->fileName()))) {
            result.append(editor);
        }
    }
    return result;
}
} // namespace

ScriptingDialog::ScriptingDialog(CloseBehavior closeBehavior, QWidget *parent)
    : FramelessMainWindow(parent), m_closeBehavior(closeBehavior) {
    this->setUpdatesEnabled(false);

    m_projectActions.reserve(4);
    m_editStateWidgets.reserve(8);
    m_curConnections.reserve(8);

    initializeRecentHistory();

    // build up UI
    buildUpRibbonBar();
    updateProjectActions();

    auto cw = new QWidget(this);
    cw->setSizePolicy(
        QSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding));
    auto layout = new QVBoxLayout(cw);
    layout->setContentsMargins(1, 0, 1, 0);
    layout->setSpacing(0);
    layout->addWidget(q_check_ptr(m_ribbon));

    buildUpDockSystem(cw);
    m_defaultLayout = m_dock->saveState();
    layout->addWidget(m_dock, 1);

    m_status = new QStatusBar(this);
    m_operationStatusLabel = new QLabel(m_status);
    m_operationStatusLabel->setObjectName(
        QStringLiteral("script.operationStatus"));
    m_operationStatusLabel->setTextFormat(Qt::PlainText);
    m_status->addPermanentWidget(m_operationStatusLabel);
    m_buildStatus = new QLabel(m_status);
    m_buildStatus->setObjectName(QStringLiteral("buildStatus"));
    m_buildStatus->setTextFormat(Qt::PlainText);
    m_status->addPermanentWidget(m_buildStatus);
    m_buildStatus->hide();
    m_buildStatusTimer.setSingleShot(true);
    m_buildStatusTimer.setInterval(std::chrono::seconds{5});
    connect(&m_buildStatusTimer, &QTimer::timeout, m_buildStatus,
            &QWidget::hide);
    m_buildProgress = new QProgressBar(m_status);
    m_buildProgress->setObjectName(QStringLiteral("buildProgress"));
    m_buildProgress->setAccessibleName(tr("Script build progress"));
    m_buildProgress->setRange(0, 0);
    m_buildProgress->setTextVisible(false);
    m_buildProgress->setFixedWidth(fontMetrics().horizontalAdvance(QChar('0')) *
                                   12);
    m_status->addPermanentWidget(m_buildProgress);
    m_buildProgress->hide();
    connect(&m_buildWatcher, &QFutureWatcher<ScriptBuildResult>::finished, this,
            &ScriptingDialog::finishBuild);
    m_statusLabel = new QLabel(m_status);
    m_status->addPermanentWidget(m_statusLabel);
    layout->addWidget(m_status);
    buildUpContent(cw);

    registerMark();

    auto &theme = ThemeManager::instance();
    connect(&theme, &ThemeManager::sigOnThemeChanged, this,
            &ScriptingDialog::registerMark);
    connect(&theme, &ThemeManager::sigOnThemeChanged, this,
            [this]() { updateRunDebugMode(); });

    updateEditModeEnabled();

    m_tbtneditors[ToolButtonIndex::EDITOR_VIEWS]->setEnabled(false);

    // ok, preparing for starting...
    updateWindowTitle();
    this->setWindowIcon(theme.standardIcon(ThemeManager::StandardIcon::Script));
    this->setMinimumSize(800, 600);

    // load saved docking layout
    auto &set = SettingManager::instance();
    m_defaultDockSizesPending = !m_dock->restoreState(set.scriptDockLayout());
    m_savedLayout = m_dock->saveState();
    m_lastusedpath = set.lastUsedScriptPath();
    m_watchModel->reloadExpressionList(set.watchExpressions());

    ScriptMachine::RegCallBacks callbacks;
    callbacks.getInputFn = [this]() -> QString {
        return m_consoleout->getInput(ScriptMachine::Scripting);
    };
    callbacks.clearFn = [this]() { m_consoleout->clearConsole(); };
    callbacks.printMsgFn = [this](const ScriptMachine::MessageInfo &message) {
        m_consoleout->onOutput(message);
    };
    ScriptMachine::instance().registerCallBack(ScriptMachine::Scripting,
                                               callbacks);

    this->setUpdatesEnabled(true);
    this->setAttribute(Qt::WA_DeleteOnClose);
}

ScriptingDialog::~ScriptingDialog() {
    m_buildWatcher.waitForFinished();
    auto &settings = SettingManager::instance();
    if (m_recentFileHistory->isDirty()) {
        settings.setRecentScriptFiles(m_recentFileHistory->saveRecent());
    }
    if (m_recentProjectHistory->isDirty()) {
        settings.setRecentScriptProjects(m_recentProjectHistory->saveRecent());
    }
    ScriptMachine::instance().registerCallBack(ScriptMachine::Scripting, {});
}

void ScriptingDialog::initConsole() {
    Q_ASSERT(m_consoleout);

    m_consoleout->init();
    auto dbg = ScriptMachine::instance().debugger();
    Q_ASSERT(dbg);
    connect(dbg, &LuauDebugger::sigOnAdjustBreakPointLine, this,
            [this](const QString &file, int oldLineNbr, int newLineNbr) {
                auto editor = findEditorView(file);
                if (editor) {
                    removeBreakPoint(editor, oldLineNbr);
                    if (newLineNbr > 0) {
                        addBreakPoint(editor, newLineNbr);
                    }
                }
            });
    connect(dbg, &LuauDebugger::sigOnPullVariables, this, [this]() {
        auto dbg = ScriptMachine::instance().debugger();
        if (!dbg->isDebugBreak()) {
            m_varshow->dataModel()->resetRoot();
            return;
        }
        m_watchModel->refresh();
        updateDebugVariables(dbg, 0);
    });
    connect(dbg, &LuauDebugger::sigOnRunCurrentLine, this,
            &ScriptingDialog::goRunFileLine);
    connect(dbg, &LuauDebugger::sigOnDebugActionExec, this, [this, dbg] {
        if (!dbg->isDebugBreak()) {
            m_varshow->dataModel()->resetRoot();
        }
        updateRunDebugMode();
    });
}

bool ScriptingDialog::about2Close() {
    if (!m_buildOutput.isEmpty()) {
        return false;
    }
    if (!closeProject()) {
        return false;
    }
    const auto &views = ScriptEditor::instances();
    if (views.isEmpty()) {
        return true;
    }

    QStringList unSavedFiles;
    QList<ScriptEditor *> need2CloseView;

    for (const auto &view : views) {
        if (view->editor()->document()->isModified()) {
            unSavedFiles << view->fileName();
        } else {
            need2CloseView << view;
        }
    }

    for (const auto &view : std::as_const(need2CloseView)) {
        view->requestCloseDockWidget();
    }

    if (ScriptEditor::isAllClosed() && unSavedFiles.isEmpty()) {
        return true;
    }

    this->show();
    this->raise();

    const auto ret = unSavedFiles.isEmpty() ? QMessageBox::No : saveRequest();
    if (ret == QMessageBox::Yes) {
        for (const auto &p : views) {
            p->requestCloseDockWidget();
        }
        return views.isEmpty();
    } else if (ret == QMessageBox::No) {
        for (const auto &p : views) {
            p->closeDockWidget(); // force close
        }
        return true;
    }

    return ScriptEditor::isAllClosed();
}

void ScriptingDialog::saveDockLayout() {
    auto &set = SettingManager::instance();
    set.setScriptDockLayout(m_savedLayout);
}

void ScriptingDialog::buildUpRibbonBar() {
    m_ribbon = new Ribbon(this);
    m_tbtneditors.resize(TOOL_BUTTON_IDX_MAX, nullptr);

    buildFilePage(m_ribbon->addTab(tr("File")));
    m_editStateWidgets << buildEditPage(m_ribbon->addTab(tr("Edit")));
    buildViewPage(m_ribbon->addTab(tr("View")));
    buildDebugPage(m_ribbon->addTab(tr("Debugger")));
    buildBuildPage(m_ribbon->addTab(tr("Build")));
    buildSettingPage(m_ribbon->addTab(tr("Settings")));
    buildAboutPage(m_ribbon->addTab(tr("About")));

    connect(m_ribbon, &Ribbon::sigOnDragDropFiles, this,
            [this](const QStringList &files) {
                for (const auto &file : files) {
                    openDocument(file);
                }
            });
}

RibbonTabContent *ScriptingDialog::buildFilePage(RibbonTabContent *tab) {
    auto &theme = ThemeManager::instance();
    updateUI();
    auto shortcuts = QKeySequences::instance();
    {
        auto pannel = tab->addGroup(tr("Basic"));
        addPannelAction(pannel, ThemeManager::StandardIcon::New, tr("New"),
                        &ScriptingDialog::on_newfile, QKeySequence::New);

        addPannelAction(pannel, ThemeManager::StandardIcon::OpenProject,
                        tr("Open"), &ScriptingDialog::on_openfile,
                        QKeySequence::Open);

        addPannelAction(pannel, ThemeManager::StandardIcon::Recent,
                        tr("Recent files"), EMPTY_FUNC, {}, m_recentFileMenu);

        m_editStateWidgets << addPannelAction(
            pannel, ThemeManager::StandardIcon::Reload, tr("Reload"),
            &ScriptingDialog::on_reload);

        addPannelAction(pannel, ThemeManager::StandardIcon::Exit, tr("Exit"),
                        &ScriptingDialog::on_exit);
    }
    {
        auto pannel = tab->addGroup(tr("Project"));
        addPannelAction(pannel, ThemeManager::StandardIcon::New,
                        tr("New project"), &ScriptingDialog::on_newproject);
        addPannelAction(pannel, ThemeManager::StandardIcon::ScriptProjectFolder,
                        tr("Open project"), &ScriptingDialog::on_openproject);
        addPannelAction(pannel, ThemeManager::StandardIcon::Recent,
                        tr("Recent projects"), EMPTY_FUNC, {},
                        m_recentProjectMenu);
        m_projectActions << addPannelAction(
            pannel, theme.standardIcon(ThemeManager::StandardIcon::CloseFolder),
            tr("Close project"), &ScriptingDialog::on_closeproject);
        m_projectActions << addPannelAction(
            pannel, ThemeManager::StandardIcon::ScriptSettings,
            tr("Project properties"), &ScriptingDialog::on_projectproperties);
    }
    {
        auto pannel = tab->addGroup(tr("Save"));

        auto a = addPannelAction(pannel, ThemeManager::StandardIcon::Save,
                                 tr("Save"), &ScriptingDialog::on_save,
                                 QKeySequence::Save);
        m_tbtneditors[ToolButtonIndex::SAVE_ACTION] = a;
        m_editStateWidgets << a;

        a = addPannelAction(pannel, ThemeManager::StandardIcon::SaveAs,
                            tr("Save as"), &ScriptingDialog::on_saveas,
                            shortcuts.keySequence(QKeySequences::Key::SAVE_AS));
        m_tbtneditors[ToolButtonIndex::SAVEAS_ACTION] = a;
        m_editStateWidgets << a;
        a = addPannelAction(
            pannel, theme.standardIcon(ThemeManager::StandardIcon::SaveAll),
            tr("Save all"), &ScriptingDialog::on_saveall);
        m_editStateWidgets << a;
    }
    return tab;
}

RibbonTabContent *ScriptingDialog::buildEditPage(RibbonTabContent *tab) {
    updateUI();
    auto shortcuts = QKeySequences::instance();
    {
        auto pannel = tab->addGroup(tr("General"));

        auto a = addPannelAction(pannel, ThemeManager::StandardIcon::Undo,
                                 tr("Undo"), &ScriptingDialog::on_undofile);
        m_tbtneditors[ToolButtonIndex::UNDO_ACTION] = a;
        setPannelActionToolTip(a, QKeySequence::Undo);

        a = addPannelAction(pannel, ThemeManager::StandardIcon::Redo,
                            tr("Redo"), &ScriptingDialog::on_redofile);
        m_tbtneditors[ToolButtonIndex::REDO_ACTION] = a;
        setPannelActionToolTip(a,
                               shortcuts.keySequence(QKeySequences::Key::REDO));

        a = addPannelAction(pannel, ThemeManager::StandardIcon::Cut, tr("Cut"),
                            &ScriptingDialog::on_cutfile);
        setPannelActionToolTip(a, QKeySequence::Cut);

        a = addPannelAction(pannel, ThemeManager::StandardIcon::Copy,
                            tr("Copy"), &ScriptingDialog::on_copyfile);
        m_tbtneditors[ToolButtonIndex::COPY_ACTION] = a;
        setPannelActionToolTip(a, QKeySequence::Copy);

        a = addPannelAction(pannel, ThemeManager::StandardIcon::Paste,
                            tr("Paste"), &ScriptingDialog::on_pastefile);
        setPannelActionToolTip(a, QKeySequence::Paste);

        a = addPannelAction(pannel, ThemeManager::StandardIcon::Delete,
                            tr("Delete"), &ScriptingDialog::on_delete);
        setPannelActionToolTip(a, QKeySequence::Delete);
    }

    {
        auto pannel = tab->addGroup(tr("Lookup"));
        auto a = addPannelAction(pannel, ThemeManager::StandardIcon::Find,
                                 tr("Find"), &ScriptingDialog::on_findfile);
        setPannelActionToolTip(a, QKeySequence::Find);

        a = addPannelAction(pannel, ThemeManager::StandardIcon::Replace,
                            tr("Replace"), &ScriptingDialog::on_replace);
        setPannelActionToolTip(
            a, shortcuts.keySequence(QKeySequences::Key::REPLACE));

        a = addPannelAction(pannel, ThemeManager::StandardIcon::Location,
                            tr("Go to"), &ScriptingDialog::on_gotoline);
        setPannelActionToolTip(a,
                               shortcuts.keySequence(QKeySequences::Key::GOTO));
    }

    {
        auto pannel = tab->addGroup(tr("Format"));
        addPannelAction(pannel, ThemeManager::StandardIcon::FormatCode,
                        tr("Format code"), &ScriptingDialog::on_codefmt);
    }

    return tab;
}

RibbonTabContent *ScriptingDialog::buildViewPage(RibbonTabContent *tab) {
    updateUI();
    {
        auto pannel = tab->addGroup(tr("Window"));
        m_tbtneditors[ToolButtonIndex::EDITOR_VIEWS] =
            addPannelAction(pannel, ThemeManager::StandardIcon::File,
                            tr("Editor"), EMPTY_FUNC, {}, new QMenu(this));
        m_tbtneditors[ToolButtonIndex::TOOL_VIEWS] =
            addPannelAction(pannel, ThemeManager::StandardIcon::Tools,
                            tr("Tools"), EMPTY_FUNC, {}, new QMenu(this));
    }

    {
        auto pannel = tab->addGroup(tr("Layout"));
        addPannelAction(pannel, ThemeManager::StandardIcon::FullScreen,
                        tr("Full screen"), &ScriptingDialog::on_fullScreen);
        addPannelAction(pannel, ThemeManager::StandardIcon::Layout,
                        tr("Restore layout"),
                        &ScriptingDialog::on_restoreLayout);
    }

    return tab;
}

RibbonTabContent *ScriptingDialog::buildBuildPage(RibbonTabContent *tab) {
    auto &theme = ThemeManager::instance();
    using Action = ThemeManager::StandardIcon;
    auto group = tab->addGroup(tr("Build"));
    m_compileAction =
        addPannelAction(group, theme.standardIcon(Action::CompileScript),
                        tr("Compile"), &ScriptingDialog::on_compilescript);
    m_packageAction =
        addPannelAction(group, theme.standardIcon(Action::Device),
                        tr("Package"), &ScriptingDialog::on_packageproject);
    return tab;
}

RibbonTabContent *ScriptingDialog::buildDebugPage(RibbonTabContent *tab) {
    updateUI();
    auto dbgkey = QKeySequence(Qt::Key_F5);

    {
        auto pannel = tab->addGroup(tr("Debug"));

        auto a = addPannelAction(pannel, ThemeManager::StandardIcon::DebugRun,
                                 tr("Run"), &ScriptingDialog::on_runscript);
        addPerformClickShortcut(a, QKeySequence(Qt::CTRL | Qt::Key_F5));
        m_tbtneditors[ToolButtonIndex::DBG_RUN_ACTION] = a;

        a = addPannelAction(pannel, ThemeManager::StandardIcon::Debug,
                            tr("Debug"), &ScriptingDialog::on_rundbgscript, {},
                            nullptr, tr("Debug the project or script"));
        setPannelActionToolTip(a, dbgkey);
        m_tbtneditors[ToolButtonIndex::DBG_RUN_DBG_ACTION] = a;

        m_tbtneditors[ToolButtonIndex::DBG_PAUSE_ACTION] =
            addPannelAction(pannel, ThemeManager::StandardIcon::DebugPause,
                            tr("Pause"), &ScriptingDialog::on_pausescript);

        a = addPannelAction(pannel, ThemeManager::StandardIcon::DebugContinue,
                            tr("Continue"),
                            &ScriptingDialog::on_continuescript);
        setPannelActionToolTip(a, dbgkey);
        m_tbtneditors[ToolButtonIndex::DBG_CONTINUE_ACTION] = a;

        m_tbtneditors[ToolButtonIndex::DBG_STOP_ACTION] =
            addPannelAction(pannel, ThemeManager::StandardIcon::DebugStop,
                            tr("Stop"), &ScriptingDialog::on_stopscript);

        m_tbtneditors[ToolButtonIndex::DBG_RESTART_ACTION] =
            addPannelAction(pannel, ThemeManager::StandardIcon::DebugRestart,
                            tr("Restart"), &ScriptingDialog::on_restartscript);

        a = addPannelAction(pannel, ThemeManager::StandardIcon::DebugStepInto,
                            tr("Step into"), &ScriptingDialog::on_stepinscript);
        addPerformClickShortcut(a, QKeySequence(Qt::Key_F11));
        m_tbtneditors[ToolButtonIndex::DBG_STEPINTO_ACTION] = a;

        a = addPannelAction(pannel, ThemeManager::StandardIcon::DebugStepOver,
                            tr("Step over"),
                            &ScriptingDialog::on_stepoverscript);
        addPerformClickShortcut(a, QKeySequence(Qt::Key_F10));
        m_tbtneditors[ToolButtonIndex::DBG_STEPOVER_ACTION] = a;

        a = addPannelAction(pannel, ThemeManager::StandardIcon::DebugStepOut,
                            tr("Step out"), &ScriptingDialog::on_stepoutscript);
        addPerformClickShortcut(a, QKeySequence(Qt::SHIFT | Qt::Key_F11));
        m_tbtneditors[ToolButtonIndex::DBG_STEPOUT_ACTION] = a;
    }

    {
        auto pannel = tab->addGroup(tr("Breakpoint"));
        m_editStateWidgets << pannel;
        addPannelAction(pannel, ThemeManager::StandardIcon::ToggleBreakpoint,
                        tr("Toggle breakpoint"),
                        &ScriptingDialog::on_togglebreakpoint,
                        QKeySequence(Qt::Key_F9));
        addPannelAction(pannel, ThemeManager::StandardIcon::Breakpoint,
                        tr("Add breakpoint"),
                        &ScriptingDialog::on_addbreakpoint);
        addPannelAction(pannel, ThemeManager::StandardIcon::DeleteBreakpoints,
                        tr("Remove breakpoint"),
                        &ScriptingDialog::on_removebreakpoint);
    }

    auto dbgShortCut = new QShortcut(dbgkey, this);
    connect(dbgShortCut, &QShortcut::activated, this, [this]() {
        auto &runner = ScriptMachine::instance();
        bool isRun = false;
        bool isDbg = false;
        bool isPaused = false;

        isRun = runner.isRunning(ScriptMachine::Scripting);
        isDbg = runner.isDebugMode();
        if (auto debugger = runner.debugger()) {
            isPaused = debugger->isDebugBreak();
        }

        if (isRun && isDbg && isPaused) {
            m_tbtneditors[ToolButtonIndex::DBG_CONTINUE_ACTION]->animateClick();
        } else {
            m_tbtneditors[ToolButtonIndex::DBG_RUN_DBG_ACTION]->animateClick();
        }
    });

    return tab;
}

RibbonTabContent *ScriptingDialog::buildSettingPage(RibbonTabContent *tab) {
    updateUI();
    auto pannel = tab->addGroup(tr("Settings"));

    addPannelAction(
        pannel, ThemeManager::StandardIcon::File,
        QEditConfig::editorPageTitle(),
        [this] { Q_EMIT sigOnSettingsRequested(QEditConfig::EditorPageId); });
    addPannelAction(
        pannel, ThemeManager::StandardIcon::Console, tr("Console"),
        [this] { Q_EMIT sigOnSettingsRequested(QEditConfig::ConsolePageId); });
    addPannelAction(
        pannel, ThemeManager::StandardIcon::Luau, QStringLiteral("Luau"),
        [this] { Q_EMIT sigOnSettingsRequested(LspSettingDialog::PageId); });
    return tab;
}

RibbonTabContent *ScriptingDialog::buildAboutPage(RibbonTabContent *tab) {
    updateUI();
    auto pannel = tab->addGroup(tr("Information"));

    addPannelAction(pannel, ThemeManager::StandardIcon::Software,
                    tr("Software"), &ScriptingDialog::on_about);

    addPannelAction(pannel, ThemeManager::StandardIcon::Sponsor, tr("Sponsor"),
                    &ScriptingDialog::on_sponsor);

    addPannelAction(pannel, ThemeManager::StandardIcon::Wiki, tr("Wiki"),
                    &ScriptingDialog::on_wiki);

    addPannelAction(pannel, ThemeManager::StandardIcon::Qt, tr("About Qt"),
                    [this] { WingMessageBox::aboutQt(this); });
    return tab;
}

ads::CDockAreaWidget *
ScriptingDialog::buildUpVarShowDock(ads::CDockManager *dock,
                                    ads::DockWidgetArea area,
                                    ads::CDockAreaWidget *areaw) {
    m_varshow = new IDBTreeView(this);
    m_varshow->dataModel()->setVariableScopes(nullptr, {}, {}, {});
    configureScriptTree(m_varshow);

    auto dw = buildDockWidget(dock, QStringLiteral("Variables"),
                              tr("Variables"), m_varshow);
    m_dbgVarView = dw;
    return dock->addDockWidget(area, dw, areaw);
}

ads::CDockAreaWidget *
ScriptingDialog::buildUpVarWatchDock(ads::CDockManager *dock,
                                     ads::DockWidgetArea area,
                                     ads::CDockAreaWidget *areaw) {

    m_watchModel = new IDBWatchModel;
    auto watchVar = new IDBTreeView(this);
    Utilities::applyTreeViewProperty(watchVar);
    watchVar->setEditTriggers(QTreeView::DoubleClicked);
    watchVar->setModel(m_watchModel);
    configureScriptTree(watchVar);
    watchVar->setSelectionMode(QTreeView::ExtendedSelection);

    watchVar->setContextMenuPolicy(Qt::ActionsContextMenu);
    auto a = newAction(tr("Add"), [this]() {
        bool b;
        auto exp = WingInputDialog::getText(this, tr("Add expression"),
                                            tr("Enter a value:"),
                                            QLineEdit::Normal, {}, &b);
        if (b) {
            m_watchModel->addWatchExpression(exp);
        }
    });
    watchVar->addAction(a);
    a = newAction(
        tr("Remove"),
        [this, watchVar]() {
            auto sel = watchVar->selectionModel();
            if (sel) {
                m_watchModel->removeWatchExpressions(sel->selectedIndexes());
            }
        },
        QKeySequence(Qt::Key_Delete));
    a->setShortcutContext(Qt::WidgetShortcut);
    watchVar->addAction(a);
    a = newAction(
        tr("Edit"),
        [this, watchVar]() {
            auto sel = watchVar->selectionModel();
            if (sel) {
                auto idx = sel->currentIndex();
                if (idx.parent().isValid()) {
                    Toast::toast(this,
                                 ThemeManager::instance().standardPixmap(
                                     ThemeManager::StandardIcon::Watch),
                                 tr("Cannot edit child nodes"));
                    return;
                }
                watchVar->edit(idx);
            }
        },
        QKeySequence(Qt::Key_F2));
    a->setShortcutContext(Qt::WidgetShortcut);
    watchVar->addAction(a);
    a = new QAction(this);
    a->setSeparator(true);
    watchVar->addAction(a);
    a = newAction(tr("Clear"), [this]() {
        if (m_watchModel->rowCount({})) {
            auto ret =
                WingMessageBox::critical(this, tr("Clear watch variables"),
                                         tr("Clear all watched variables?"),
                                         QMessageBox::Yes | QMessageBox::No);
            if (ret == QMessageBox::Yes) {
                m_watchModel->clearAll();
            }
        }
    });
    watchVar->addAction(a);

    auto dw = buildDockWidget(dock, QStringLiteral("WatchVars"),
                              tr("Watch variables"), watchVar);
    m_dbgWatchView = dw;
    return dock->addDockWidget(area, dw, areaw);
}

ads::CDockAreaWidget *
ScriptingDialog::buildUpOutputShowDock(ads::CDockManager *dock,
                                       ads::DockWidgetArea area,
                                       ads::CDockAreaWidget *areaw) {
    m_consoleout = new ScriptingConsole(this);
    m_consoleout->setMode(ScriptingConsole::Output);
    m_consoleout->setIsTerminal(false);
    m_consoleout->viewport()->installEventFilter(this);
    auto dw = buildDockWidget(dock, QStringLiteral("ConsoleOutput"),
                              tr("Console output"), m_consoleout);
    m_outConsole = dw;
    return dock->addDockWidget(area, dw, areaw);
}

ads::CDockAreaWidget *
ScriptingDialog::buildUpStackShowDock(ads::CDockManager *dock,
                                      ads::DockWidgetArea area,
                                      ads::CDockAreaWidget *areaw) {
    auto callstack = new QTableViewExt(this);
    Utilities::applyTableViewProperty(callstack);
    m_callstack = new DbgCallStackModel(callstack);
    callstack->setModel(m_callstack);
    QTableViewExt::ColumnWidthPolicy lineWidth;
    lineWidth.source = QTableViewExt::WidthSource::Contents;
    lineWidth.update = QTableViewExt::WidthUpdate::Continuous;
    lineWidth.maximumRatio = 0.15;
    callstack->setColumnWidthPolicy(0, lineWidth);
    QTableViewExt::ColumnWidthPolicy textWidth;
    textWidth.source = QTableViewExt::WidthSource::Weight;
    textWidth.update = QTableViewExt::WidthUpdate::Continuous;
    textWidth.minimumPixels =
        callstack->fontMetrics().horizontalAdvance(QChar('0')) * 14 + 16;
    textWidth.weight = 2;
    callstack->setColumnWidthPolicy(1, textWidth);
    textWidth.weight = 3;
    callstack->setColumnWidthPolicy(2, textWidth);
    connect(callstack->selectionModel(),
            &QItemSelectionModel::currentRowChanged, this,
            [this](const QModelIndex &current, const QModelIndex &previous) {
                Q_UNUSED(previous);
                if (!current.isValid()) {
                    return;
                }
                auto debugger = ScriptMachine::instance().debugger();
                if (!debugger || !debugger->isDebugBreak()) {
                    return;
                }
                auto row = current.row();
                updateDebugVariables(debugger, row);

                const auto &frame = debugger->stackFrame(row);
                goRunFileLine(frame.source, frame.line);
            });

    auto dw = buildDockWidget(dock, QStringLiteral("StackTrace"),
                              tr("Stack trace"), callstack);
    return dock->addDockWidget(area, dw, areaw);
}

ads::CDockAreaWidget *
ScriptingDialog::buildSymbolShowDock(ads::CDockManager *dock,
                                     ads::DockWidgetArea area,
                                     ads::CDockAreaWidget *areaw) {
    Q_ASSERT(m_consoleout);
    m_sym = new ObjTreeWidget(this);
    configureScriptTree(m_sym);
    auto dw =
        buildDockWidget(dock, QStringLiteral("Symbol"), tr("Symbol"), m_sym);
    return dock->addDockWidget(area, dw, areaw);
}

ads::CDockAreaWidget *
ScriptingDialog::buildDiagnosisDock(ads::CDockManager *dock,
                                    ads::DockWidgetArea area,
                                    ads::CDockAreaWidget *areaw) {
    auto dview = new QListView(this);
    m_squinfoModel = new WingSquiggleInfoModel(this);
    auto &theme = ThemeManager::instance();
    m_squinfoModel->setSeverityLevelIcon(
        WingSquiggleInfoModel::SeverityLevel::Error,
        theme.resourceIcon(
            QStringLiteral(":/completion/images/completion/error.svg")));
    m_squinfoModel->setSeverityLevelIcon(
        WingSquiggleInfoModel::SeverityLevel::Hint,
        theme.resourceIcon(
            QStringLiteral(":/completion/images/completion/hint.svg")));
    m_squinfoModel->setSeverityLevelIcon(
        WingSquiggleInfoModel::SeverityLevel::Information,
        QIcon(
            QStringLiteral(":/completion/images/completion/information.svg")));
    m_squinfoModel->setSeverityLevelIcon(
        WingSquiggleInfoModel::SeverityLevel::Warning,
        theme.resourceIcon(
            QStringLiteral(":/completion/images/completion/warn.svg")));
    dview->setModel(m_squinfoModel);
    dview->setItemDelegate(new WrappingItemDelegate(dview));
    dview->setWordWrap(true);
    dview->setTextElideMode(Qt::ElideNone);
    dview->setResizeMode(QListView::Adjust);
    dview->setUniformItemSizes(false);
    dview->setSpacing(3);
    dview->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    connect(dview, &QListView::doubleClicked, m_squinfoModel,
            [this](const QModelIndex &index) {
                auto editor = currentEditor();
                if (editor) {
                    auto pos =
                        m_squinfoModel->squiggleInfoPosStart(index.row());
                    editorGotoPos(editor, pos.first, pos.second);
                }
            });

    dview->setContextMenuPolicy(Qt::ActionsContextMenu);
    auto a = newAction(
        tr("Copy"),
        [this, dview]() {
            auto idx = dview->currentIndex();
            auto r = idx.row();
            if (r >= 0) {
                auto clip = qApp->clipboard();
                clip->setText(m_squinfoModel->squiggleInfoText(r));
                Toast::toast(this,
                             ThemeManager::instance().standardPixmap(
                                 ThemeManager::StandardIcon::Copy),
                             tr("Copy to clipboard"));
            }
        },
        QKeySequence::Copy);
    a->setIcon(theme.standardIcon(ThemeManager::StandardIcon::Copy));
    dview->addAction(a);
    a = newAction(tr("Copy JSON"), [this, dview]() {
        auto idx = dview->currentIndex();
        auto r = idx.row();
        if (r >= 0) {
            QJsonObject json;
            auto e =
                QMetaEnum::fromType<WingSquiggleInfoModel::SeverityLevel>();
            json.insert(QLatin1String("level"),
                        e.valueToKey(uint(
                            m_squinfoModel->squiggleInfoSeverityLevel(r))));
            auto pos = m_squinfoModel->squiggleInfoPosStart(r);
            QJsonObject startpos;
            startpos.insert(QLatin1String("line"), pos.first);
            startpos.insert(QLatin1String("column"), pos.second);
            json.insert(QLatin1String("start"), startpos);

            pos = m_squinfoModel->squiggleInfoPosStop(r);
            QJsonObject endpos;
            endpos.insert(QLatin1String("line"), pos.first);
            endpos.insert(QLatin1String("column"), pos.second);
            json.insert(QLatin1String("end"), endpos);

            json.insert(QLatin1String("message"),
                        m_squinfoModel->squiggleInfoText(r));

            QJsonDocument doc(json);
            auto clip = qApp->clipboard();
            clip->setText(QString::fromUtf8(doc.toJson()));
            Toast::toast(this,
                         ThemeManager::instance().standardPixmap(
                             ThemeManager::StandardIcon::Copy),
                         tr("Copy to clipboard"));
        }
    });
    a->setIcon(theme.standardIcon(ThemeManager::StandardIcon::Copy));
    dview->addAction(a);

    auto dw = buildDockWidget(dock, QStringLiteral("Diagnosis"),
                              tr("Diagnostics"), dview);
    return dock->addDockWidget(area, dw, areaw);
}

void ScriptingDialog::buildProjectDock(ads::CDockManager *dock) {
    m_projectPages = new QStackedWidget(this);
    auto *empty = new QLabel(tr("Open or create a project"), m_projectPages);
    empty->setAlignment(Qt::AlignCenter);
    empty->setWordWrap(true);
    m_projectPages->addWidget(empty);
    m_projectView = new ScriptProjectView(m_projectPages);
    m_projectPages->addWidget(m_projectView);
    connect(m_projectView, &ScriptProjectView::sigOnProjectConfigurationChanged,
            &LuauLanguageServer::instance(),
            &LuauLanguageServer::setProjectRoot);
    connect(m_projectView, &ScriptProjectView::sigOnProjectStateChanged, this,
            &ScriptingDialog::updateProjectUi);
    connect(m_projectView, &ScriptProjectView::sigOnFileOpenRequested, this,
            qOverload<const QString &>(&ScriptingDialog::openDocument));
    m_projectDock = buildDockWidget(dock, QStringLiteral("ScriptProject"),
                                    tr("Project files"), m_projectPages);
    m_projectDock->setIcon(ThemeManager::instance().standardIcon(
        ThemeManager::StandardIcon::ScriptProjectFolder));
    if (auto *sidebar =
            dock->addAutoHideDockWidget(ads::SideBarLeft, m_projectDock)) {
        sidebar->setSize(460);
    }
}

void ScriptingDialog::buildUpDockSystem(QWidget *container) {
    Q_ASSERT(container);

    using namespace ads;
    CDockManager::setConfigFlags(CDockManager::DefaultOpaqueConfig);
    CDockManager::setConfigFlag(CDockManager::DragPreviewIsDynamic, true);
    CDockManager::setConfigFlag(CDockManager::DragPreviewShowsContentPixmap,
                                false);
    CDockManager::setConfigFlag(CDockManager::DragPreviewHasWindowFrame, false);
    CDockManager::setConfigFlag(CDockManager::EqualSplitOnInsertion, true);
    CDockManager::setConfigFlag(CDockManager::FocusHighlighting, true);
    CDockManager::setConfigFlag(CDockManager::DockAreaHideDisabledButtons,
                                true);
    CDockManager::setConfigFlag(CDockManager::DisableStylesheet, true);

    CDockManager::setAutoHideConfigFlags(CDockManager::DefaultAutoHideConfig);

    m_dock = new CDockManager;
    m_dock->setParent(this);
    connect(m_dock, &CDockManager::focusedDockWidgetChanged, this,
            [this](CDockWidget *old, CDockWidget *now) {
                Q_UNUSED(old);
                auto editview = qobject_cast<ScriptEditor *>(now);
                swapEditor(m_curEditor, editview);
                updateEditModeEnabled();
            });

    // add empty area
    auto label = new QLabel(this);

    // background image that idicates whether it's
    // running under the admin/root previlige
    auto refreshBackground = [label]() {
        QPicture background;
        QPainter painter(&background);
        painter.setOpacity(0.15);
        painter.drawPixmap(0, 0,
                           ThemeManager::instance().standardPixmap(
                               Utilities::isRoot()
                                   ? ThemeManager::StandardIcon::ApplicationRoot
                                   : ThemeManager::StandardIcon::Application));
        painter.end();
        label->setPicture(background);
    };
    refreshBackground();
    connect(&ThemeManager::instance(), &ThemeManager::sigOnThemeChanged, label,
            refreshBackground);

    label->setAlignment(Qt::AlignCenter);
    CDockWidget *centralDockWidget =
        m_dock->createDockWidget(QStringLiteral("CentralWidget"));
    centralDockWidget->setWidget(label);
    centralDockWidget->setFeature(ads::CDockWidget::DockWidgetFocusable, false);
    centralDockWidget->setFeature(ads::CDockWidget::NoTab, true);
    auto *editorArea = m_dock->setCentralWidget(centralDockWidget);

    buildProjectDock(m_dock);

    auto outputArea =
        buildDiagnosisDock(m_dock, ads::BottomDockWidgetArea, editorArea);
    buildUpOutputShowDock(m_dock, ads::CenterDockWidgetArea, outputArea);

    auto rightArea = buildUpVarShowDock(m_dock, ads::RightDockWidgetArea);
    buildSymbolShowDock(m_dock, ads::CenterDockWidgetArea, rightArea);
    auto watchArea =
        buildUpVarWatchDock(m_dock, ads::BottomDockWidgetArea, rightArea);
    buildUpStackShowDock(m_dock, ads::CenterDockWidgetArea, watchArea);

    // set the first tab visible
    const auto areas = m_dock->openedDockAreas();
    for (auto item : areas) {
        for (int i = 0; i < item->dockWidgetsCount(); ++i) {
            updateUI();
            auto d = item->dockWidget(i);
            if (d->features().testFlag(ads::CDockWidget::NoTab)) {
                continue;
            }
            item->setCurrentIndex(i);
            break;
        }
    }
}

bool ScriptingDialog::newOpenFileSafeCheck() {
    const auto &views = ScriptEditor::instances();
    if (views.size() >= std::numeric_limits<size_t>::max() - 1) {
        WingMessageBox::critical(this, tr("Error"),
                                 tr("Too many files are open."));
        return false;
    }
    return true;
}

ads::CDockWidget *ScriptingDialog::buildDockWidget(ads::CDockManager *dock,
                                                   const QString &widgetName,
                                                   const QString &displayName,
                                                   QWidget *content,
                                                   ToolButtonIndex index) {
    updateUI();
    using namespace ads;
    auto dw = dock->createDockWidget(displayName, dock);
    dw->setObjectName(widgetName);
    dw->setFeatures(CDockWidget::DockWidgetMovable |
                    CDockWidget::DockWidgetClosable |
                    CDockWidget::DockWidgetPinnable);

    dw->setWidget(content);
    m_tbtneditors[index]->menu()->addAction(dw->toggleViewAction());
    return dw;
}

OperationStatus ScriptingDialog::showStatus(const QString &status) {
    return OperationStatus(m_operationStatus, status, [this](bool announce) {
        if (m_operationStatusLabel->text() == m_operationStatus) {
            return;
        }
        m_operationStatusLabel->setText(m_operationStatus);
        if (announce) {
            Utilities::announce(m_operationStatusLabel, m_operationStatus);
        }
    });
}

bool ScriptingDialog::saveScript(ScriptEditor *editor) {
    const auto status = showStatus(tr("Saving..."));
    return editor->save();
}

QMessageBox::StandardButton ScriptingDialog::saveRequest() {
    const auto status = showStatus(tr("Review unsaved changes"));
    auto ret = WingMessageBox::warning(
        this, qAppName(), tr("Save changes to the modified scripts?"),
        QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel);
    return ret;
}

void ScriptingDialog::registerMark() {
    auto &sc = WingSymbolCenter::instance();
    sc.regsiterSymbol(QStringLiteral("bp"),
                      markFromPath(ThemeManager::StandardIcon::Breakpoint));
    sc.regsiterSymbol(QStringLiteral("cur"),
                      markFromPath(ThemeManager::StandardIcon::CurrentLine));
    sc.regsiterSymbol(QStringLiteral("curbp"),
                      markFromPath(ThemeManager::StandardIcon::BreakpointHit));
}

void ScriptingDialog::warnChangedDebugSource(ScriptEditor *editor) {
    const auto path = editor->fileName();
    auto &machine = ScriptMachine::instance();
    if (!machine.isDebugMode() || m_changedDebugSources.contains(path)) {
        return;
    }
    const auto snapshot = machine.debugger()->findLoadedLuauFile(path);
    if (snapshot && snapshot->source() != editor->editor()->toPlainText()) {
        m_changedDebugSources.insert(path);
        ScriptMachine::MessageInfo message;
        message.mode = ScriptMachine::Scripting;
        message.type = ScriptMachine::MessageType::Warn;
        message.message =
            tr("%1: source changed during debugging. Restart to use "
               "the latest version.")
                .arg(path);
        m_consoleout->onOutput(message);
    }
}

void ScriptingDialog::registerEditorView(ScriptEditor *editor) {
    connect(editor->editor()->document(), &QTextDocument::contentsChanged,
            m_projectView, &ScriptProjectView::scheduleRefresh);
    connect(editor->editor()->document(), &QTextDocument::contentsChanged, this,
            [this, editor] { warnChangedDebugSource(editor); });
    connect(editor, &ScriptEditor::closeRequested, this,
            &ScriptingDialog::closeRequestedEditor);

    connect(editor, &ScriptEditor::sigOnToggleMark, this,
            [this](int lineIndex) {
                auto editor = qobject_cast<ScriptEditor *>(sender());
                Q_ASSERT(editor);
                toggleBreakPoint(editor, lineIndex);
            });

    connect(editor, &ScriptEditor::sigOnNavigateToLocation, this,
            [this](const QString &path, int line, int character) {
                auto *target = activateScriptFile(path);
                if (target) {
                    auto *code = target->editor();
                    const auto block =
                        code->document()->findBlockByNumber(line);
                    if (block.isValid() && character >= 0 &&
                        character < block.length()) {
                        QTextCursor cursor(block);
                        cursor.setPosition(block.position() + character);
                        code->setTextCursor(cursor);
                        code->ensureCursorVisible();
                    }
                }
            });
    connect(editor, &ScriptEditor::sigOnRenameRequested, this,
            [this, editor](const QTextCursor &cursor) {
                renameSymbol(editor, cursor);
            });

    connect(editor, &ScriptEditor::sigOnReloadNeeded, this, [editor, this]() {
        auto e = editor->editor();
        e->setContentModified(true);
        auto dbg = ScriptMachine::instance().debugger();
        auto ctxfile = dbg->findLoadedLuauFile(editor->fileName());
        if (isVisible() && currentEditor() == editor && !ctxfile) {
            reloadEditor(editor);
        } else {
            editor->setReloadLater(true);
        }
    });

    auto ev = m_tbtneditors[ToolButtonIndex::EDITOR_VIEWS];
    auto menu = ev->menu();
    Q_ASSERT(menu);
    auto ta = editor->toggleViewAction();
    menu->addAction(ta);
    ev->setEnabled(true);
}

void ScriptingDialog::closeRequestedEditor() {
    const QPointer<ScriptEditor> editor(qobject_cast<ScriptEditor *>(sender()));
    Q_ASSERT(editor);
    auto &machine = ScriptMachine::instance();
    if (machine.isRunning(ScriptMachine::Scripting) &&
        editor->editor()->isReadOnly()) {
        if (WingMessageBox::warning(
                this, windowTitle(),
                tr("A script is still running. Exit anyway?"),
                QMessageBox::Yes | QMessageBox::No) == QMessageBox::No) {
            return;
        }
        on_stopscript();
    }
    if (!editor || !editor->isDocumentOpen()) {
        return;
    }
    if (editor->isModified()) {
        const auto answer = saveRequest();
        if (!editor || !editor->isDocumentOpen() ||
            answer == QMessageBox::Cancel) {
            return;
        }
        if (answer == QMessageBox::Yes && !saveScript(editor) &&
            WingMessageBox::critical(
                this, windowTitle(),
                tr("Could not save the script. Close anyway?"),
                QMessageBox::Yes | QMessageBox::No) == QMessageBox::No) {
            return;
        }
    }
    if (editor && editor->isDocumentOpen()) {
        destoryEditor(editor);
    }
}

ads::CDockAreaWidget *ScriptingDialog::editorViewArea() const {
    return m_dock->centralWidget()->dockAreaWidget();
}

void ScriptingDialog::updateProjectUi() {
    const auto root = m_projectView->rootPath();
    const auto entry = m_projectView->entryPath();
    for (auto *editor : ScriptEditor::instances()) {
        const auto path = editor->fileName();
        if (ScriptFiles::isEditableSource(path)) {
            editor->setMode(m_projectView->isResource(path)
                                ? ScriptEditor::Mode::Text
                                : ScriptEditor::Mode::Script);
        }
    }
    m_projectPages->setCurrentIndex(root.isEmpty() ? 0 : 1);
    m_projectDock->setWindowTitle(
        root.isEmpty() ? tr("Project files")
                       : tr("Project files") + QStringLiteral(": ") +
                             m_projectView->project()
                                 .metadata.value(QStringLiteral("name"))
                                 .toString());
    m_projectDock->setToolTip(
        entry.isEmpty()
            ? root
            : tr("Project entry: %1")
                  .arg(FileUtilities::relativeFilePath(root, entry)));
    updateProjectActions();
    updateWindowTitle();
}

void ScriptingDialog::updateProjectActions() {
    const bool hasFolder =
        m_projectView && !m_projectView->rootPath().isEmpty();
    const auto *editor = currentEditor();
    const auto hasSource =
        editor && editor != m_fakeEditor && editor->isScriptMode() &&
        ScriptFiles::kind(editor->fileName()) == ScriptFiles::Kind::Source;
    const bool canBuild = m_buildOutput.isEmpty() && (hasFolder || hasSource);
    m_compileAction->setEnabled(canBuild);
    m_packageAction->setEnabled(canBuild);
    for (const auto &action : std::as_const(m_projectActions)) {
        action->setEnabled(hasFolder);
    }
}

void ScriptingDialog::updateEditModeEnabled() {
    auto editor = currentEditor();
    auto b = (editor != nullptr);

    for (const auto &item : std::as_const(m_editStateWidgets)) {
        item->setEnabled(b);
    }

    if (b) {
        if (editor == m_fakeEditor) {
            m_tbtneditors[ToolButtonIndex::SAVE_ACTION]->setEnabled(false);
            m_tbtneditors[ToolButtonIndex::SAVEAS_ACTION]->setEnabled(false);
        }

        auto fn = editor->fileName();
        setWindowFilePath(fn);
        m_status->setToolTip(fn);
    } else {
        setWindowFilePath({});
        m_squinfoModel->setEditor(nullptr);
        m_status->clearMessage();
        m_status->setToolTip({});
    }
    updateWindowTitle();
    updateRunDebugMode();
}

ScriptEditor *ScriptingDialog::currentEditor() const { return m_curEditor; }

void ScriptingDialog::swapEditor(ScriptEditor *old, ScriptEditor *cur) {
    if (old == cur) {
        return;
    }

    if (!m_curConnections.isEmpty()) {
        for (const auto &c : std::as_const(m_curConnections)) {
            disconnect(c);
        }
        m_curConnections.clear();
    }

    if (cur == nullptr) {
        return;
    }

    auto editor = cur->editor();
    m_tbtneditors[ToolButtonIndex::UNDO_ACTION]->setEnabled(
        editor->document()->isUndoAvailable());
    m_tbtneditors[ToolButtonIndex::REDO_ACTION]->setEnabled(
        editor->document()->isRedoAvailable());
    m_tbtneditors[ToolButtonIndex::COPY_ACTION]->setEnabled(
        editor->textCursor().hasSelection());

    m_curConnections << connect(editor, &CodeEdit::copyAvailable,
                                m_tbtneditors[ToolButtonIndex::COPY_ACTION],
                                &QToolButton::setEnabled);
    m_curConnections << connect(editor, &CodeEdit::undoAvailable,
                                m_tbtneditors[ToolButtonIndex::UNDO_ACTION],
                                &QToolButton::setEnabled);
    m_curConnections << connect(editor, &CodeEdit::redoAvailable,
                                m_tbtneditors[ToolButtonIndex::REDO_ACTION],
                                &QToolButton::setEnabled);

    m_curConnections << connect(editor, &CodeEdit::cursorPositionChanged, this,
                                &ScriptingDialog::updateCursorPosition);
    m_curConnections << connect(editor, &CodeEdit::selectionChanged, this,
                                &ScriptingDialog::updateCursorPosition);

    m_curEditor = cur;
    m_squinfoModel->setEditor(editor);
    updateCursorPosition();

    auto dbg = ScriptMachine::instance().debugger();
    if (cur && dbg->findLoadedLuauFile(cur->fileName())) {
        try2ReloadEditor(cur);
    }
}

void ScriptingDialog::updateWindowTitle() {
    auto title = tr("Script editor");
    if (m_projectView && !m_projectView->rootPath().isEmpty()) {
        title +=
            QStringLiteral(" - ") + m_projectView->project()
                                        .metadata.value(QStringLiteral("name"))
                                        .toString();
    }
    auto fp = windowFilePath();
    if (fp.isEmpty()) {
        this->setWindowTitle(title);
    } else {
        QFileInfo info(fp);
        this->setWindowTitle(title + QStringLiteral(" - ") + info.fileName());
    }
}

void ScriptingDialog::initializeRecentHistory() {
    m_recentFileMenu = new QMenu(this);
    m_recentFileHistory =
        RecentHistory::createScriptHistory(m_recentFileMenu, false, this);
    m_recentProjectMenu = new QMenu(this);
    m_recentProjectHistory =
        RecentHistory::createScriptHistory(m_recentProjectMenu, true, this);
    connect(m_recentFileHistory, &RecentFileManager::sigOnRecentFileTriggered,
            this, &ScriptingDialog::reopenRecentScript);
    connect(m_recentProjectHistory,
            &RecentFileManager::sigOnRecentFileTriggered, this,
            [this](const RecentFileManager::RecentInfo &info) {
                openProject(info.url.toLocalFile());
            });
    const auto &settings = SettingManager::instance();
    m_recentFileHistory->apply(settings.recentScriptFiles());
    m_recentProjectHistory->apply(settings.recentScriptProjects());
}

void ScriptingDialog::reopenRecentScript(
    const RecentFileManager::RecentInfo &info) {
    const auto path = info.url.toLocalFile();
    if (ScriptFiles::isBundle(path)) {
        openDocument(path);
        return;
    }
    auto *editor = openScriptFile(path, true, &info);
    if (!editor) {
        return;
    }
    m_lastusedpath = Utilities::getAbsoluteDirPath(path);
    editor->setTabToolTip(RecentHistory::getDisplayTooltip(info, true));
}

void ScriptingDialog::updateRecentFile(ScriptEditor *editor) {
    Q_ASSERT(editor);
    if (!editor->isScriptMode() ||
        FileUtilities::containsPath(m_projectView->rootPath(),
                                    editor->fileName())) {
        return;
    }
    RecentFileManager::RecentInfo info;
    info.url = editor->lspFileNameURL();
    info.scroll = editor->scrollViewValue();
    const auto [row, column] = editor->cursorPosValue();
    info.cursorRow = row;
    info.cursorCol = column;
    m_recentFileHistory->updateRecentFile(info);
}

void ScriptingDialog::updateRunDebugMode(bool disable) {
    auto &runner = ScriptMachine::instance();
    auto enable = !disable;
    bool isRun = false;
    bool isDbg = false;
    bool isPaused = false;

    isRun = runner.isRunning(ScriptMachine::Scripting);
    isDbg = runner.isDebugMode();
    if (auto debugger = runner.debugger()) {
        isPaused = debugger->isDebugBreak();
    }

    m_tbtneditors[ToolButtonIndex::DBG_RUN_ACTION]->setEnabled(!isRun);
    m_tbtneditors[ToolButtonIndex::DBG_RUN_DBG_ACTION]->setEnabled(!isRun);
    m_tbtneditors[ToolButtonIndex::DBG_RESTART_ACTION]->setEnabled(isRun &&
                                                                   isDbg);
    m_tbtneditors[ToolButtonIndex::DBG_STOP_ACTION]->setEnabled(isRun);
    m_tbtneditors[ToolButtonIndex::DBG_PAUSE_ACTION]->setEnabled(
        isRun && isDbg && !isPaused);

    auto dbgop = isRun && isDbg && isPaused && enable;
    m_tbtneditors[ToolButtonIndex::DBG_CONTINUE_ACTION]->setEnabled(dbgop);
    m_tbtneditors[ToolButtonIndex::DBG_STEPINTO_ACTION]->setEnabled(dbgop);
    m_tbtneditors[ToolButtonIndex::DBG_STEPOVER_ACTION]->setEnabled(dbgop);
    m_tbtneditors[ToolButtonIndex::DBG_STEPOUT_ACTION]->setEnabled(dbgop);

    if (isRun) {
        const auto role = isDbg ? MessageColors::Role::Warning
                                : MessageColors::Role::Information;
        m_statusLabel->setStyleSheet(
            QStringLiteral("color: %1;")
                .arg(MessageColors::foreground(role).name()));
        m_statusLabel->setText(isDbg ? tr("Debugging...") : tr("Running..."));
    } else {
        m_statusLabel->setText({});
    }
    updateProjectActions();
}

ScriptEditor *ScriptingDialog::findEditorView(const QString &filename) {
    const auto &views = ScriptEditor::instances();
    for (const auto &p : views) {
        if (!p->isDocumentOpen()) {
            continue;
        }
#ifdef Q_OS_WIN
        if (p->fileName().compare(filename, Qt::CaseInsensitive) == 0) {
#else
        if (p->fileName() == filename) {
#endif
            return p;
        }
    }
    return nullptr;
}

bool ScriptingDialog::openProject(const QString &path) {
    auto status = showStatus(tr("Opening project..."));
    const auto project = ScriptBuild::openProject(path);
    if (!project) {
        status.finish();
        WingMessageBox::critical(this, tr("Open project"), project.message);
        return false;
    }
    const auto &opened = project.project;
    if (m_projectView->project().path != opened.path) {
        if (!closeProject()) {
            return false;
        }
        m_projectView->openProject(opened);
        LuauLanguageServer::instance().postProjectRoot(opened.root);
    }
    RecentFileManager::RecentInfo history;
    history.url = QUrl::fromLocalFile(opened.path);
    history.isWorkSpace = true;
    m_recentProjectHistory->addRecentFile(history);
    activateScriptFile(m_projectView->entryPath());
    m_lastusedpath = Utilities::getAbsoluteDirPath(opened.path);
    return true;
}

QMap<QString, QString> ScriptingDialog::renameEditorSnapshots() const {
    QMap<QString, QString> snapshots;
    for (const auto *editor : ScriptEditor::instances()) {
        if (editor->isDocumentOpen() && editor->isScriptMode()) {
            snapshots.insert(FileUtilities::normalizedPath(editor->fileName()),
                             editor->editor()->toPlainText());
        }
    }
    return snapshots;
}

bool ScriptingDialog::matchesRenameProject(
    const LuauLanguageServer::RenameParams &params) const {
    const auto &project = m_projectView->project();
    return params.projectRoot == project.root &&
           params.resources == project.resources;
}

bool ScriptingDialog::matchesRenameSnapshots(
    const LuauLanguageServer::RenameResult &result) const {
    const auto snapshots = renameEditorSnapshots();
    for (auto it = snapshots.cbegin(); it != snapshots.cend(); ++it) {
        const auto original = result.inputs.constFind(it.key());
        if (original != result.inputs.cend() &&
            original.value() !=
                QCryptographicHash::hash(it.value().toUtf8(),
                                         QCryptographicHash::Sha256)) {
            return false;
        }
    }
    return true;
}

void ScriptingDialog::renameSymbol(ScriptEditor *editor,
                                   const QTextCursor &cursor) {
    if (m_renameInProgress || !editor || !editor->isScriptMode() ||
        editor->editor()->isReadOnly() || cursor.isNull()) {
        return;
    }
    m_renameInProgress = true;
    const auto position = lsp::Position{uint(cursor.blockNumber()),
                                        uint(cursor.positionInBlock())};
    const auto path = FileUtilities::normalizedPath(editor->fileName());
    const auto &project = m_projectView->project();
    const LuauLanguageServer::RenameParams params{
        path,         position,          {},
        project.root, project.resources, renameEditorSnapshots()};
    using Watcher = QFutureWatcher<LuauLanguageServer::RenameResult>;
    auto *watcher = new Watcher(this);
    connect(watcher, &Watcher::finished, this, [this, watcher, params] {
        watcher->deleteLater();
        reviewSymbolRename(params, watcher->result());
    });
    watcher->setFuture(LuauLanguageServer::instance().requestRename(params));
}

void ScriptingDialog::showRenameError(LuauLanguageServer::RenameError error,
                                      const QString &path) {
    using Error = LuauLanguageServer::RenameError;
    QString message;
    switch (error) {
    case Error::None:
        return;
    case Error::InvalidName:
        message = tr("Enter a valid Luau identifier");
        break;
    case Error::OutsideScope:
        message = tr("The symbol is outside the editable source scope");
        break;
    case Error::Unresolved:
        message = tr("The symbol could not be resolved safely");
        return;
    case Error::Conflict:
        message = tr("The rename would change which symbol a reference "
                     "resolves to or conflict with an existing name");
        break;
    case Error::DynamicReference:
        message = tr("The symbol may be used through a dynamic table index");
        break;
    case Error::SourceChanged:
        message = tr("A source file or the project changed. Run Rename Symbol "
                     "again to refresh the preview.");
        break;
    case Error::Unavailable:
        message = tr("The language server could not complete the rename");
        break;
    }
    if (!path.isEmpty()) {
        message += QLatin1Char('\n') + QDir::toNativeSeparators(path);
    }
    Toast::toast(this,
                 ThemeManager::instance().standardPixmap(
                     ThemeManager::StandardIcon::Luau),
                 message);
}

void ScriptingDialog::reviewSymbolRename(
    LuauLanguageServer::RenameParams params,
    const LuauLanguageServer::RenameResult &result) {
    using Error = LuauLanguageServer::RenameError;
    if (result.error != Error::None || result.files.isEmpty()) {
        m_renameInProgress = false;
        showRenameError(result.error, result.path);
        return;
    }
    if (!matchesRenameProject(params) || !matchesRenameSnapshots(result)) {
        m_renameInProgress = false;
        showRenameError(Error::SourceChanged);
        return;
    }

    QList<RenameSymbolDialog::FileEntry> files;
    files.reserve(result.files.size());
    for (auto it = result.files.cbegin(); it != result.files.cend(); ++it) {
        files.append({it.key(), it->edits.size()});
    }
    RenameSymbolDialog dialog(result.symbolName, params.projectRoot, files,
                              this);

    QList<QPointer<ScriptEditor>> highlighted;
    for (auto *editor : ScriptEditor::instances()) {
        if (!editor->isDocumentOpen() || !editor->isScriptMode()) {
            continue;
        }
        const auto path = FileUtilities::normalizedPath(editor->fileName());
        const auto file = result.files.constFind(path);
        if (file == result.files.cend() ||
            editor->editor()->toPlainText() != file->source) {
            continue;
        }
        QList<QTextCursor> cursors;
        cursors.reserve(file->edits.size());
        for (const auto &edit : file->edits) {
            auto cursor = editor->cursorForRange(edit.range);
            if (!cursor.isNull()) {
                cursors.append(cursor);
            }
        }
        editor->editor()->setRenameHighlights(std::move(cursors));
        highlighted.append(editor);
    }
    const auto decision = dialog.exec();
    const auto newName = dialog.newName();
    for (const auto &editor : std::as_const(highlighted)) {
        if (editor) {
            editor->editor()->setRenameHighlights({});
        }
    }
    if (decision != QDialog::Accepted || newName.isEmpty() ||
        newName == result.symbolName) {
        m_renameInProgress = false;
        return;
    }
    if (!matchesRenameProject(params) || !matchesRenameSnapshots(result)) {
        m_renameInProgress = false;
        showRenameError(Error::SourceChanged);
        return;
    }

    params.newName = newName;
    params.openSources = renameEditorSnapshots();
    using Watcher = QFutureWatcher<LuauLanguageServer::RenameResult>;
    auto *watcher = new Watcher(this);
    connect(watcher, &Watcher::finished, this, [this, watcher, params, result] {
        watcher->deleteLater();
        m_renameInProgress = false;
        const auto refreshed = watcher->result();
        if (refreshed.error != Error::None) {
            showRenameError(refreshed.error, refreshed.path);
            return;
        }
        if (refreshed.symbolName != result.symbolName ||
            refreshed.inputs != result.inputs ||
            refreshed.files.size() != result.files.size()) {
            showRenameError(Error::SourceChanged);
            return;
        }
        for (auto it = result.files.cbegin(); it != result.files.cend(); ++it) {
            const auto file = refreshed.files.constFind(it.key());
            if (file == refreshed.files.cend() ||
                !file->hasSameOccurrences(it.value())) {
                showRenameError(Error::SourceChanged, it.key());
                return;
            }
        }
        applySymbolRename(params, refreshed);
    });
    watcher->setFuture(LuauLanguageServer::instance().requestRename(params));
}

void ScriptingDialog::applySymbolRename(
    const LuauLanguageServer::RenameParams &params,
    const LuauLanguageServer::RenameResult &result) {
    using Error = LuauLanguageServer::RenameError;
    QMap<QString, QPointer<ScriptEditor>> editors;
    for (auto it = result.files.cbegin(); it != result.files.cend(); ++it) {
        const auto &path = it.key();
        if (!matchesRenameProject(params) ||
            FileUtilities::normalizedPath(path) != path ||
            (!params.projectRoot.isEmpty() &&
             !FileUtilities::containsPath(params.projectRoot, path)) ||
            m_projectView->isResource(path) || !QFileInfo(path).isWritable()) {
            showRenameError(Error::SourceChanged, path);
            return;
        }
        ScriptEditor *target = nullptr;
        for (auto *candidate : ScriptEditor::instances()) {
            if (candidate->isDocumentOpen() &&
                FileUtilities::normalizedPath(candidate->fileName()) == path) {
                if (target) {
                    showRenameError(Error::SourceChanged, path);
                    return;
                }
                target = candidate;
            }
        }
        if (!target) {
            target = openScriptFile(path, false);
        }
        if (!target) {
            return;
        }
        editors.insert(path, target);
    }

    // File opening can enter the event loop. Build every cursor before
    // changing any document and compare the actual buffers once more.
    if (!matchesRenameProject(params) || !matchesRenameSnapshots(result)) {
        showRenameError(Error::SourceChanged);
        return;
    }
    QList<QList<QTextCursor>> replacements;
    for (auto it = result.files.cbegin(); it != result.files.cend(); ++it) {
        const auto &path = it.key();
        const auto target = editors.value(path);
        if (!target || !target->isScriptMode() || target->reloadLater() ||
            target->editor()->isReadOnly() ||
            FileUtilities::normalizedPath(target->fileName()) != path ||
            FileUtilities::normalizedPath(path) != path ||
            !QFileInfo(path).isWritable() ||
            target->editor()->toPlainText() != it->source) {
            showRenameError(Error::SourceChanged, path);
            return;
        }
        const auto disk =
            FileUtilities::readData(path, DefaultScriptFileSizeLimit);
        if (!disk ||
            QCryptographicHash::hash(disk.bytes, QCryptographicHash::Sha256) !=
                it->diskDigest) {
            showRenameError(Error::SourceChanged, path);
            return;
        }
        QList<QTextCursor> cursors;
        for (auto edit = it->edits.crbegin(); edit != it->edits.crend();
             ++edit) {
            auto cursor = target->cursorForRange(edit->range);
            if (!cursor.hasSelection()) {
                showRenameError(Error::SourceChanged, path);
                return;
            }
            cursors.append(cursor);
        }
        replacements.append(std::move(cursors));
    }
    for (auto &cursors : replacements) {
        auto transaction = cursors.front();
        transaction.beginEditBlock();
        for (auto &cursor : cursors) {
            cursor.insertText(params.newName);
        }
        transaction.endEditBlock();
    }
    activateScriptFile(params.path);
}

bool ScriptingDialog::openDocument(const QString &path) {
    return openDocument(path, false);
}

bool ScriptingDialog::openDocumentWithHistory(const QString &path) {
    return openDocument(path, true);
}

bool ScriptingDialog::openDocument(const QString &path, bool recordHistory) {
    if (ScriptFiles::isProject(path)) {
        return openProject(path);
    }
    if (ScriptFiles::isBundle(path)) {
        if (!ScriptProjectDialog::showBundle(path, this)) {
            return false;
        }
        m_lastusedpath = Utilities::getAbsoluteDirPath(path);
        return true;
    }
    auto *editor = openScriptFile(path);
    if (!editor) {
        return false;
    }
    m_lastusedpath = Utilities::getAbsoluteDirPath(path);
    if (recordHistory && editor->isScriptMode() &&
        ScriptFiles::kind(path) != ScriptFiles::Kind::Configuration &&
        !FileUtilities::containsPath(m_projectView->rootPath(), path)) {
        RecentFileManager::RecentInfo info;
        info.url = editor->lspFileNameURL();
        editor->setTabToolTip(RecentHistory::getDisplayTooltip(info, true));
        m_recentFileHistory->addRecentFile(info);
    }
    return true;
}

bool ScriptingDialog::closeProject() {
    const auto root = m_projectView->rootPath();
    if (root.isEmpty()) {
        return true;
    }
    if (ScriptMachine::instance().isRunning(ScriptMachine::Scripting)) {
        reportBusyScriptRun();
        return false;
    }
    const auto editors = openScriptEditors(ScriptEditor::instances(), root);
    const bool modified =
        std::any_of(editors.cbegin(), editors.cend(),
                    [](const auto &editor) { return editor->isModified(); });
    if (modified) {
        auto status = showStatus(tr("Review unsaved changes"));
        const auto answer = WingMessageBox::warning(
            this, tr("Close project"), tr("Save changes to project files?"),
            QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
        status.finish();
        if (answer == QMessageBox::Cancel) {
            return false;
        }
        if (answer == QMessageBox::Save && !saveEditors(editors, false)) {
            return false;
        }
    }
    for (const auto &editor : editors) {
        if (editor && editor->isDocumentOpen()) {
            destoryEditor(editor);
        }
    }
    m_projectView->closeProject();
    LuauLanguageServer::instance().postProjectRoot({});
    return true;
}

ScriptEditor *ScriptingDialog::activateScriptFile(const QString &path) {
    auto *editor = openScriptFile(path, false);
    if (editor) {
        editor->raise();
        editor->setFocus();
        swapEditor(m_curEditor, editor);
        updateEditModeEnabled();
    }
    return editor;
}

ScriptEditor *
ScriptingDialog::openScriptFile(const QString &filename, bool reportAlreadyOpen,
                                const RecentFileManager::RecentInfo *recent) {
    auto *existing = findEditorView(filename);
    if (existing && !reportAlreadyOpen) {
        return existing;
    }
    if (!m_projectView->canOpenFile(filename)) {
        return nullptr;
    }
    const auto mode = ScriptFiles::isEditableSource(filename) &&
                              !m_projectView->isResource(filename)
                          ? ScriptEditor::Mode::Script
                          : ScriptEditor::Mode::Text;
    if (existing) {
        existing->setMode(mode);
        existing->raise();
        Toast::toast(this,
                     ThemeManager::instance().standardPixmap(
                         ThemeManager::StandardIcon::File),
                     tr("This file is already open"));
        return existing;
    }
    auto editor = std::make_unique<ScriptEditor>(mode, this);
    auto status = showStatus(tr("Opening..."));
    if (!editor->openFile(filename)) {
        status.finish();
        WingMessageBox::critical(
            this, tr("Error"),
            tr("Invalid file format or insufficient file access permissions"));
        return nullptr;
    }
    registerEditorView(editor.get());
    m_dock->addDockWidget(ads::CenterDockWidgetArea, editor.get(),
                          editorViewArea());
    editor->setFocus();
    if (recent) {
        editor->scrollView(recent->scroll);
        editor->setCursorPos({recent->cursorRow, recent->cursorCol});
        editor->editor()->ensureCursorVisible();
    }
    return editor.release();
}

bool ScriptingDialog::try2CloseScriptViews(const QList<ScriptEditor *> &views) {
    const auto editors = openScriptEditors(views);
    auto &runner = ScriptMachine::instance();
    if (runner.isRunning(ScriptMachine::Scripting)) {
        if (WingMessageBox::warning(
                this, this->windowTitle(),
                tr("A script is still running. Exit anyway?"),
                QMessageBox::Yes | QMessageBox::No) == QMessageBox::No) {
            return false;
        }
        on_stopscript();
    }

    QList<MutiSaveDialog::Entry> pending;
    for (const auto &editor : editors) {
        if (!editor || !editor->isDocumentOpen()) {
            continue;
        }
        if (editor->isModified()) {
            pending.append(
                MutiSaveDialog::entryFor(editor.data(), editor->editorIcon(),
                                         this, &ScriptingDialog::saveAndClose,
                                         &ScriptingDialog::discardAndClose));
        } else {
            destoryEditor(editor);
        }
    }
    if (pending.isEmpty()) {
        return true;
    }
    const auto status = showStatus(tr("Review unsaved changes"));
    MutiSaveDialog dialog(std::move(pending), this);
    return dialog.exec() == QDialog::Accepted;
}

void ScriptingDialog::updateDebugVariables(LuauDebugger *debugger, int row) {
    m_varshow->dataModel()->setVariableScopes(
        debugger->variableRegistry(), debugger->localScope(row),
        debugger->upvalueScope(row), debugger->globalScope());
}

void ScriptingDialog::goRunFileLine(const QString &file, int lineNr) {
    auto *e = openScriptFile(file, false);
    if (!e) {
        const auto snapshot =
            ScriptMachine::instance().debugger()->findLoadedLuauFile(file);
        e = createFakeEditor(file, snapshot ? snapshot->source() : QString());
    }
    if (!e) {
        return;
    }
    e->setFocus();
    e->raise();

    const auto bpMark = QStringLiteral("bp");
    const auto curSym = QStringLiteral("cur");
    const auto hitCur = QStringLiteral("curbp");

    // remove the last mark
    if (!m_lastCurLine.first.isEmpty() && m_lastCurLine.second >= 0) {
        auto lastCur = findEditorView(m_lastCurLine.first);
        if (lastCur) {
            auto e = lastCur->editor();
            auto symID = e->symbolMark(m_lastCurLine.second);

            if (symID == curSym) {
                e->removeSymbolMark(m_lastCurLine.second);
            } else if (symID == hitCur) {
                e->addSymbolMark(m_lastCurLine.second, bpMark);
            }
        }
    }

    auto editor = e->editor();

    // add the new mark
    auto symID = editor->symbolMark(lineNr);
    if (symID == bpMark) {
        editor->addSymbolMark(lineNr, hitCur);
    } else {
        editor->addSymbolMark(lineNr, curSym);
    }

    editor->ensureLineVisible(lineNr);

    m_lastCurLine = {file, lineNr};
    updateRunDebugMode();
    if (ScriptMachine::instance().hasPluginSession() && !isActiveWindow()) {
        QTimer::singleShot(0, this, [this] {
            auto *debugger = ScriptMachine::instance().debugger();
            if (!debugger || !debugger->isDebugBreak() || isActiveWindow()) {
                return;
            }
            setWindowState(windowState() & ~Qt::WindowMinimized);
            show();
            raise();
            QApplication::alert(this);
        });
    }

    if (m_fakeEditor) {
        if (file != m_fakeEditor->windowFilePath()) {
            destoryFakeEditor();
        }
    }
}

void ScriptingDialog::startDebugScript(const QString &fileName) {
    m_ribbon->setCurrentIndex(3);
    m_consoleout->clear();
    m_changedDebugSources.clear();

    auto &runner = ScriptMachine::instance();
    auto *dbg = runner.debugger();
    m_callstack->attachDebugger(dbg);
    m_watchModel->attachDebugger(dbg);
    for (auto *editor : ScriptEditor::instances()) {
        if (!editor->isScriptMode() || editor == m_fakeEditor) {
            continue;
        }
        std::unordered_map<int, BreakPoint> breakpoints;
        auto document = editor->editor();
        const auto breakpointMark = QStringLiteral("bp");
        for (int line = 0; line < document->blockCount(); ++line) {
            auto rline = line + 1;
            const auto mark = document->symbolMark(rline);
            if (mark == breakpointMark) {
                breakpoints.emplace(line + 1, BreakPoint::create(rline));
            }
        }
        if (dbg) {
            dbg->setBreakPoints(editor->fileName(), breakpoints);
        }
    }

    runner.executeScript(
        ScriptMachine::Scripting, fileName, true,
        [this, fileName](bool isNotBusy) {
            m_changedDebugSources.clear();

            this->updateRunDebugMode();
            m_callstack->attachDebugger(nullptr);
            m_watchModel->attachDebugger(nullptr);
            m_varshow->dataModel()->resetRoot();

            // clean up
            if (!(m_lastCurLine.first.isEmpty() || m_lastCurLine.second < 0)) {
                // remove the last mark
                if (!m_lastCurLine.first.isEmpty() &&
                    m_lastCurLine.second >= 0) {
                    auto lastCur = findEditorView(m_lastCurLine.first);
                    if (!lastCur) {
                        m_lastCurLine.first.clear();
                        m_lastCurLine.second = -1;
                    } else {
                        auto e = lastCur->editor();
                        auto symID = e->symbolMark(m_lastCurLine.second);

                        const auto bpMark = QStringLiteral("bp");
                        const auto curSym = QStringLiteral("cur");
                        const auto hitCur = QStringLiteral("curbp");

                        if (symID == curSym) {
                            e->removeSymbolMark(m_lastCurLine.second);
                        } else if (symID == hitCur) {
                            e->addSymbolMark(m_lastCurLine.second, bpMark);
                        }
                    }
                }
                m_lastCurLine.first.clear();
                m_lastCurLine.second = -1;
            }

            destoryFakeEditor();

            if (isNotBusy) {
                if (m_needRestart) {
                    m_needRestart = false;
                    startDebugScript(fileName);
                }
            } else {
                reportBusyScriptRun();
            }
        });
    updateRunDebugMode();
}

void ScriptingDialog::addBreakPoint(ScriptEditor *editor, int line) {
    Q_ASSERT(editor);
    auto e = editor->editor();

    const auto bpMark = QStringLiteral("bp");
    const auto curSym = QStringLiteral("cur");
    const auto hitCur = QStringLiteral("curbp");

    auto &m = ScriptMachine::instance();
    auto dbg = m.debugger();
    if (m.isDebugMode() && dbg) {
        const auto ctxfile = dbg->fileForBreakpoints(editor->fileName());
        auto symID = e->symbolMark(line);
        if (curSym == symID) {
            auto tline = ctxfile->addBreakPoint(line);
            if (tline >= 0) {
                e->addSymbolMark(tline, hitCur);
            }
        } else {
            if (symID.isEmpty()) {
                auto tline = ctxfile->addBreakPoint(line);
                if (tline >= 0) {
                    e->addSymbolMark(line, bpMark);
                }
            }
        }
    } else {
        e->addSymbolMark(line, bpMark);
    }
}

void ScriptingDialog::removeBreakPoint(ScriptEditor *editor, int line) {
    Q_ASSERT(editor);
    auto e = editor->editor();

    auto &m = ScriptMachine::instance();
    auto dbg = m.debugger();
    auto ctxfile = dbg->findLoadedLuauFile(editor->fileName());
    if (m.isDebugMode() && ctxfile) {
        auto symID = e->symbolMark(line);

        const auto bpMark = QStringLiteral("bp");
        const auto curSym = QStringLiteral("cur");
        const auto hitCur = QStringLiteral("curbp");

        if (hitCur == symID) {
            ctxfile->removeBreakPoint(line);
            e->addSymbolMark(line, curSym);
        } else {
            if (bpMark == symID) {
                ctxfile->removeBreakPoint(line);
                e->removeSymbolMark(line);
            }
        }
    } else {
        e->removeSymbolMark(line);
    }
}

void ScriptingDialog::toggleBreakPoint(ScriptEditor *editor, int line) {
    Q_ASSERT(editor);
    if (!editor->isScriptMode()) {
        return;
    }
    auto e = editor->editor();

    auto &m = ScriptMachine::instance();
    auto dbg = m.debugger();
    if (m.isDebugMode() && dbg) {
        const auto ctxfile = dbg->fileForBreakpoints(editor->fileName());
        auto symID = e->symbolMark(line);

        const auto bpMark = QStringLiteral("bp");
        const auto curSym = QStringLiteral("cur");
        const auto hitCur = QStringLiteral("curbp");
        if (hitCur == symID) {
            ctxfile->removeBreakPoint(line);
            e->addSymbolMark(line, curSym);
        } else if (curSym == symID) {
            auto tline = ctxfile->addBreakPoint(line);
            if (tline >= 0) {
                e->addSymbolMark(tline, hitCur);
            }
        } else {
            if (bpMark == symID) {
                ctxfile->removeBreakPoint(line);
                e->removeSymbolMark(line);
            } else {
                auto tline = ctxfile->addBreakPoint(line);
                if (tline >= 0) {
                    e->addSymbolMark(tline, bpMark);
                }
            }
        }
    } else {
        auto symID = e->symbolMark(line);
        if (symID.isEmpty()) {
            e->addSymbolMark(line, QStringLiteral("bp"));
        } else {
            e->removeSymbolMark(line);
        }
    }
}

void ScriptingDialog::updateCursorPosition() {
    auto editor = currentEditor();
    if (editor) {
        auto e = editor->editor();
        const QTextCursor cursor = e->textCursor();
        const int column =
            e->textColumn(cursor.block().text(), cursor.positionInBlock());
        const int selectedChars =
            std::abs(cursor.selectionEnd() - cursor.selectionStart());
        QString positionText = tr("Line %1, column %2")
                                   .arg(cursor.blockNumber() + 1)
                                   .arg(column + 1);
        if (selectedChars) {
            positionText += tr(" (Selected: %1)").arg(selectedChars);
        }
        m_status->showMessage(positionText);
    } else {
        m_status->showMessage({});
    }
}

void ScriptingDialog::reloadEditor(ScriptEditor *editor) {
    editor->raise();
    editor->editor()->document()->setModified();
    if (QFile::exists(editor->fileName())) {
        auto ret = WingMessageBox::question(
            this, tr("Reload"), tr("The file has changed. Reload it?"));
        if (ret == QMessageBox::Yes) {
            reloadWithStatus(editor);
        }
    }
}

void ScriptingDialog::try2ReloadEditor(ScriptEditor *editor) {
    Q_ASSERT(editor);
    if (editor->reloadLater()) {
        if (!isVisible()) {
            show();
            activateWindow();
        }
        reloadEditor(editor);
        editor->setReloadLater(false);
    }
}

void ScriptingDialog::updateUI() { QApplication::processEvents(); }

void ScriptingDialog::editorGotoPos(ScriptEditor *editor, int line, int col) {
    Q_ASSERT(editor);
    auto e = editor->editor();
    auto doc = e->document();
    auto block = doc->findBlockByNumber(line - 1);

    if (block.isValid()) {
        QTextCursor cursor(block);
        cursor.movePosition(QTextCursor::StartOfBlock);
        cursor.movePosition(QTextCursor::NextCharacter, QTextCursor::MoveAnchor,
                            col - 1);
        e->setTextCursor(cursor);
        e->ensureCursorVisible();
        e->setFocus();
    }
}

void ScriptingDialog::on_newfile() {
    if (!newOpenFileSafeCheck()) {
        return;
    }
    auto status = showStatus(tr("Choose a save location"));
    auto filename =
        WingFileDialog::getSaveFileName(this, tr("Select file"), m_lastusedpath,
                                        QStringLiteral("Luau (*.luau *.lua)"));
    status.finish();
    if (ScriptFiles::isEditableSource(filename)) {
        auto dbg = ScriptMachine::instance().debugger();
        if (dbg->findLoadedLuauFile(filename)) {
            auto ret = WingMessageBox::warning(
                this, tr("New"),
                tr("The newly created file name conflicts with the file being "
                   "debugged."),
                QMessageBox::Yes | QMessageBox::No);
            if (ret == QMessageBox::No) {
                return;
            }
            if (ScriptMachine::instance().isRunning(ScriptMachine::Scripting)) {
                on_stopscript();
            }
        }

        auto e = findEditorView(filename);
        if (e) {
            e->raise();
            e->setFocus();
            return;
        }

        auto creating = showStatus(tr("Creating script..."));
        // create an empty file
        QFile f(filename);
        if (f.open(QFile::WriteOnly | QFile::Text)) {
            f.close();
        }

        auto editor =
            std::make_unique<ScriptEditor>(ScriptEditor::Mode::Script, this);
        auto res = editor->openFile(filename);
        if (!res) {
            creating.finish();
            WingMessageBox::critical(this, tr("Error"),
                                     tr("Invalid file format or insufficient "
                                        "file access permissions"));
            return;
        }
        auto eptr = editor.release();
        registerEditorView(eptr);
        m_dock->addDockWidget(ads::CenterDockWidgetArea, eptr,
                              editorViewArea());
        eptr->setFocus();
    }
}

void ScriptingDialog::on_openfile() {
    auto status = showStatus(tr("Choose scripts to open"));
    const auto files = WingFileDialog::getOpenFileNames(
        this, tr("Open scripts"), m_lastusedpath,
        QStringLiteral("Luau (*.luau *.lua)"));
    status.finish();
    for (const auto &filename : files) {
        if (!newOpenFileSafeCheck()) {
            break;
        }
        openDocumentWithHistory(filename);
    }
}

void ScriptingDialog::on_openproject() {
    auto status = showStatus(tr("Choose a project to open"));
    const auto path = WingFileDialog::getOpenFileName(
        this, tr("Open project"), m_lastusedpath,
        tr("Luau projects (*.wluaproj)"));
    status.finish();
    if (!path.isEmpty()) {
        openProject(path);
    }
}

void ScriptingDialog::on_closeproject() {
    auto &machine = ScriptMachine::instance();
    if (!machine.hasPluginSession()) {
        closeProject();
        return;
    }
    on_stopscript();
    if (machine.isPluginStopping()) {
        connect(&machine, &ScriptMachine::sigOnPluginSessionStopped, this,
                &ScriptingDialog::closeProject, Qt::SingleShotConnection);
    }
}

void ScriptingDialog::on_newproject() {
    auto status = showStatus(tr("Choose a project location"));
    auto path =
        WingFileDialog::getSaveFileName(this, tr("New project"), m_lastusedpath,
                                        tr("Luau projects (*.wluaproj)"));
    status.finish();
    if (path.isEmpty()) {
        return;
    }
    if (!ScriptFiles::isProject(path)) {
        path += ScriptFiles::suffix(ScriptFiles::Kind::Project);
    }
    if (QFileInfo::exists(path)) {
        WingMessageBox::critical(this, tr("New project"),
                                 tr("Choose a new project file."));
        return;
    }
    const QFileInfo manifest(path);
    const auto name = manifest.completeBaseName();
    ScriptProject project;
    project.path = manifest.absoluteFilePath();
    project.root = manifest.absolutePath();
    project.entry = QStringLiteral("main.luau");
    project.kind = QStringLiteral("script");
    project.metadata = {{QStringLiteral("id"), name},
                        {QStringLiteral("name"), name},
                        {QStringLiteral("version"), QStringLiteral("1.0.0")}};
    const auto edited = ScriptProjectDialog::edit(project, this);
    if (!edited) {
        return;
    }
    if (!closeProject()) {
        return;
    }
    const auto entry = FileUtilities::filePath(edited->root, edited->entry);
    if (!FileUtilities::containsPath(edited->root, entry)) {
        return;
    }
    auto creating = showStatus(tr("Creating project..."));
    if (!QFileInfo::exists(entry)) {
        const auto directory = FileUtilities::absoluteParentPath(entry);
        QFile file(entry);
        if (!FileUtilities::ensureDirectory(directory) ||
            !file.open(QIODevice::WriteOnly | QIODevice::NewOnly) ||
            file.write(ScriptBuild::newEntrySource(edited->kind)) < 0) {
            creating.finish();
            WingMessageBox::critical(this, tr("New project"),
                                     tr("Could not create the entry script."));
            return;
        }
    }
    const auto saved = ScriptBuild::saveProject(*edited);
    creating.finish();
    if (!saved) {
        WingMessageBox::critical(this, tr("New project"), saved.message);
        return;
    }
    openProject(path);
}

void ScriptingDialog::on_projectproperties() {
    const auto edited =
        ScriptProjectDialog::edit(m_projectView->project(), this);
    if (!edited) {
        return;
    }
    const auto saved = ScriptBuild::saveProject(*edited);
    if (!saved) {
        WingMessageBox::critical(this, tr("Project properties"), saved.message);
        return;
    }
    m_projectView->reloadProject();
}

void ScriptingDialog::on_reload() {
    auto editor = currentEditor();
    if (editor == nullptr) {
        return;
    }
    reloadWithStatus(editor);
}

void ScriptingDialog::reloadWithStatus(ScriptEditor *editor) {
    auto status = showStatus(tr("Reloading..."));
    const auto reloaded = editor->reload();
    status.finish();
    if (reloaded) {
        Toast::toast(this,
                     ThemeManager::instance().standardPixmap(
                         ThemeManager::StandardIcon::Reload),
                     tr("File reloaded"));
    } else {
        WingMessageBox::critical(this, tr("Error"),
                                 tr("Could not reload the file."));
    }
}

void ScriptingDialog::on_exit() {
    auto &machine = ScriptMachine::instance();
    if (machine.hasPluginSession()) {
        on_stopscript();
        if (machine.isPluginStopping()) {
            connect(&machine, &ScriptMachine::sigOnPluginSessionStopped, this,
                    &ScriptingDialog::on_exit, Qt::SingleShotConnection);
        }
        return;
    }
    if (!closeProject()) {
        return;
    }
    const auto &views = ScriptEditor::instances();
    if (try2CloseScriptViews(views)) {
        close();
    }
}

void ScriptingDialog::on_save() {
    auto editor = currentEditor();
    if (editor == nullptr) {
        return;
    }

    auto status = showStatus(tr("Saving..."));
    if (ScriptSettings::instance().autofmt()) {
        editor->formatCode();
    }

    auto res = editor->save();
    status.finish();
    if (res) {
        setWindowFilePath(editor->fileName());
        updateWindowTitle();
        Toast::toast(this,
                     ThemeManager::instance().standardPixmap(
                         ThemeManager::StandardIcon::Save),
                     tr("File saved"));
    } else {
        WingMessageBox::critical(
            this, tr("Error"),
            tr("You do not have permission to access this file."));
        return;
    }
}

bool ScriptingDialog::on_saveall() { return saveEditors(QString(), true); }

bool ScriptingDialog::saveEditors(const QString &root, bool showSuccess) {
    return saveEditors(openScriptEditors(ScriptEditor::instances(), root),
                       showSuccess);
}

bool ScriptingDialog::saveEditors(const QList<QPointer<ScriptEditor>> &editors,
                                  bool showSuccess) {
    const auto needsSaving = [](const auto &editor) {
        return editor && editor->isDocumentOpen() && editor->isModified();
    };
    if (std::none_of(editors.cbegin(), editors.cend(), needsSaving)) {
        return true;
    }
    auto status = showStatus(tr("Saving all changes..."));
    SaveResultDialog::Batch batch;
    for (const auto &editor : editors) {
        if (!needsSaving(editor)) {
            continue;
        }
        batch.add({editor->editorIcon(),
                   FileUtilities::fileName(editor->fileName()),
                   editor->infoPath(), editor->infoTooltip(),
                   editor->saveWithResult()});
    }
    status.finish();
    SaveResultDialog::report(batch, this, showSuccess);
    return batch.pending.isEmpty();
}

void ScriptingDialog::on_saveas() {
    const QPointer<ScriptEditor> editor(currentEditor());
    if (editor == nullptr) {
        return;
    }

    auto status = showStatus(tr("Choose a save location"));
    auto filename = WingFileDialog::getSaveFileName(
        this, tr("Please select the file save location"), m_lastusedpath,
        editor->isScriptMode() ? QStringLiteral("Luau (*.luau *.lua)")
                               : tr("All files (*)"));
    if (filename.isEmpty() || !editor || !editor->isDocumentOpen()) {
        return;
    }
    status.setText(tr("Saving..."));
    auto res = editor->save(filename);
    status.finish();
    if (res) {
        setWindowFilePath(filename);
        updateWindowTitle();
        Toast::toast(this,
                     ThemeManager::instance().standardPixmap(
                         ThemeManager::StandardIcon::SaveAs),
                     tr("File saved"));
    } else {
        WingMessageBox::critical(this, tr("Error"),
                                 tr("Could not save the file."));
    }
}

void ScriptingDialog::on_compilescript() { startBuild(false); }

void ScriptingDialog::on_packageproject() { startBuild(true); }

void ScriptingDialog::startBuild(bool package) {
    if (!m_buildOutput.isEmpty()) {
        return;
    }
    const auto root = m_projectView->rootPath();
    const bool singleFile = root.isEmpty();
    auto *editor = currentEditor();
    const auto input = singleFile ? (editor ? editor->fileName() : QString())
                                  : m_projectView->project().path;
    if (input.isEmpty()) {
        return;
    }
    if (singleFile) {
        if (!saveScript(editor)) {
            WingMessageBox::critical(this, tr("Error"),
                                     tr("Could not save the current script."));
            return;
        }
    } else if (!saveEditors(root)) {
        return;
    }
    auto status = showStatus(package ? tr("Choose package output")
                                     : tr("Choose build output"));
    QString output;
    ScriptPackageOptions options;
    if (package) {
        std::optional<ScriptProject> project;
        if (!singleFile) {
            auto opened = ScriptBuild::openProject(input);
            if (!opened) {
                status.finish();
                showBuildResult(false, opened.message);
                return;
            }
            project = std::move(opened.project);
        }
        PackageDialog dialog(
            input, project ? &*project : nullptr,
            [this](const QString &text, bool error) {
                reportBuild(text, error);
            },
            this);
        if (dialog.exec() != QDialog::Accepted) {
            return;
        }
        output = dialog.output();
        options = dialog.options();
    } else {
        output = chooseCompileOutput(input, !singleFile);
        if (output.isEmpty()) {
            return;
        }
    }

    status.finish();
    m_buildOutput = output;
    m_buildStatusTimer.stop();
    m_buildStatus->setText(tr("Building scripts..."));
    m_buildStatus->setToolTip(input);
    m_buildStatus->show();
    Utilities::announce(m_buildStatus, m_buildStatus->text());
    m_buildProgress->show();
    updateProjectActions();
    reportBuild(tr("Building %1").arg(input), false);
    m_buildWatcher.setFuture(
        QtConcurrent::run([input, output, package, options] {
            try {
                return ScriptBuild::build(input, output, package, {}, options);
            } catch (const std::exception &error) {
                return ScriptBuildResult{ScriptBuildError::Compile,
                                         QString::fromUtf8(error.what())};
            }
        }));
}

QString ScriptingDialog::chooseCompileOutput(const QString &input,
                                             bool project) {
    const auto basePath = ScriptBuildOutput::outputBasePath(input);
    if (project) {
        const auto directory = WingFileDialog::getExistingDirectory(
            this, tr("Choose build output parent"),
            FileUtilities::absoluteParentPath(basePath));
        return directory.isEmpty()
                   ? QString()
                   : FileUtilities::filePath(directory,
                                             FileUtilities::fileName(input) +
                                                 QStringLiteral("-compiled"));
    }

    const auto suffix = ScriptFiles::suffix(ScriptFiles::Kind::Bytecode);
    const auto caption = tr("Compile script");
    const auto output = ScriptBuildOutput::chooseArtifactFile(
        this, caption, basePath + suffix, tr("Wing Luau bytecode (*.luauc)"),
        suffix);
    return output.isEmpty() ||
                   ScriptBuildOutput::confirmOutput(this, caption, output)
               ? output
               : QString();
}

void ScriptingDialog::finishBuild() {
    const auto result = m_buildWatcher.result();
    const auto output = std::exchange(m_buildOutput, QString());
    const auto message = result ? tr("Created %1").arg(output) : result.message;
    m_buildProgress->hide();
    updateProjectActions();
    showBuildResult(bool(result), message);
}

void ScriptingDialog::showBuildResult(bool succeeded, const QString &details) {
    m_buildStatus->setText(succeeded ? tr("Build complete")
                                     : tr("Build failed"));
    m_buildStatus->setToolTip(details);
    m_buildStatus->show();
    m_buildStatusTimer.start();
    Utilities::announce(m_buildStatus, m_buildStatus->text());
    reportBuild(details, !succeeded);
}

void ScriptingDialog::reportBuild(const QString &text, bool error) {
    ScriptMachine::MessageInfo message;
    message.mode = ScriptMachine::Scripting;
    message.type = error ? ScriptMachine::MessageType::Error
                         : ScriptMachine::MessageType::Info;
    message.message = text;
    m_consoleout->onOutput(message);
}

void ScriptingDialog::on_undofile() {
    auto e = currentEditor();
    if (e) {
        e->editor()->undo();
    }
}

void ScriptingDialog::on_redofile() {
    auto e = currentEditor();
    if (e) {
        e->editor()->redo();
    }
}

void ScriptingDialog::on_cutfile() {
    auto e = currentEditor();
    if (e) {
        e->editor()->cut();
    }
}

void ScriptingDialog::on_copyfile() {
    auto e = currentEditor();
    if (e) {
        e->editor()->copy();
    }
}

void ScriptingDialog::on_pastefile() {
    auto e = currentEditor();
    if (e) {
        e->editor()->paste();
    }
}

void ScriptingDialog::on_delete() {
    auto e = currentEditor();
    if (e) {
        e->editor()->textCursor().removeSelectedText();
    }
}

void ScriptingDialog::on_findfile() {
    auto e = currentEditor();
    if (e) {
        e->find();
    }
}

void ScriptingDialog::on_replace() {
    auto e = currentEditor();
    if (e) {
        e->replace();
    }
}

void ScriptingDialog::on_gotoline() {
    auto e = currentEditor();
    if (e) {
        e->gotoLine();
    }
}

void ScriptingDialog::on_codefmt() {
    auto e = currentEditor();
    if (e && e->isScriptMode()) {
        if (!e->formatCode()) {
            Toast::toast(this,
                         ThemeManager::instance().standardPixmap(
                             ThemeManager::StandardIcon::FormatCode),
                         tr("Code formatting failed"));
        }
    }
}

void ScriptingDialog::on_about() { AboutSoftwareDialog().exec(); }

void ScriptingDialog::on_sponsor() {
    // Github is not easy to access for Chinese people,
    // Gitee mirror instead
    if (LanguageManager::instance().defaultLocale().territory() ==
        QLocale::China) {
        QDesktopServices::openUrl(
            QUrl(QStringLiteral("https://gitee.com/wing-cloud/"
                                "WingHexExplorer2#%E6%8D%90%E5%8A%A9")));
    } else {
        QDesktopServices::openUrl(
            QUrl(QStringLiteral("https://github.com/Wing-summer/"
                                "WingHexExplorer2#%E6%8D%90%E5%8A%A9")));
    }
}

void ScriptingDialog::on_wiki() {
    QDesktopServices::openUrl(
        QUrl(QStringLiteral("https://luau.org/getting-started/")));
}

void ScriptingDialog::on_fullScreen() {
    if (this->isFullScreen()) {
        this->showMaximized();
    } else {
        this->showFullScreen();
    }
}

void ScriptingDialog::on_restoreLayout() {
    const auto &views = ScriptEditor::instances();
    if (views.isEmpty()) {
        m_dock->restoreState(m_defaultLayout);
        applyDefaultDockSizes();
        return;
    }

    auto curEditor = m_curEditor;
    if (views.size() > 1) {
        auto notSameContainer = std::any_of(
            views.begin(), views.end(), [curEditor](ScriptEditor *view) {
                return curEditor->dockAreaWidget() != view->dockAreaWidget();
            });
        if (notSameContainer) {
            auto ret = WingMessageBox::warning(
                this, qAppName(),
                tr("The editing views are not in the same area. Restoring the "
                   "layout will disrupt the current simultaneous editing view "
                   "arrangement. After restoration, they will be merged. "
                   "Confirm to proceed?"),
                QMessageBox::Yes | QMessageBox::No);
            if (ret == QMessageBox::No) {
                return;
            }
        }
    }

    // remove temperaily
    QVector<ScriptEditor *> hiddenView;
    for (const auto &view : views) {
        if (view->isClosed()) {
            hiddenView.append(view);
        }
        m_dock->removeDockWidget(view);
    }

    m_dock->restoreState(m_defaultLayout);

    applyDefaultDockSizes();

    // add back
    auto centeralWidget = m_dock->centralWidget();
    auto area = centeralWidget->dockAreaWidget();
    for (const auto &view : views) {
        m_dock->addDockWidget(ads::CenterDockWidgetArea, view, area);
        if (hiddenView.contains(view)) {
            view->toggleView(false);
        }
    }

    if (curEditor) {
        curEditor->raise();
        curEditor->setFocus();
    }
}

QString ScriptingDialog::savedRunTarget() {
    const auto root = m_projectView->rootPath();
    if (!root.isEmpty()) {
        return saveEditors(root) ? m_projectView->project().path : QString();
    }
    auto *editor = currentEditor();
    return editor && editor->isScriptMode() && saveScript(editor)
               ? editor->fileName()
               : QString();
}

void ScriptingDialog::on_runscript() {
    const auto target = savedRunTarget();
    if (target.isEmpty()) {
        return;
    }
    m_consoleout->clear();
    m_outConsole->raise();
    ScriptMachine::instance().executeScript(ScriptMachine::Scripting, target,
                                            false, [this](bool accepted) {
                                                updateRunDebugMode();
                                                if (!accepted) {
                                                    reportBusyScriptRun();
                                                }
                                            });
    updateRunDebugMode();
}

void ScriptingDialog::on_rundbgscript() {
    const auto target = savedRunTarget();
    if (!target.isEmpty()) {
        m_outConsole->raise();
        startDebugScript(target);
    }
}

void ScriptingDialog::on_pausescript() {
    if (auto debugger = ScriptMachine::instance().debugger()) {
        debugger->pause();
    }
}

void ScriptingDialog::on_continuescript() {
    if (auto debugger = ScriptMachine::instance().debugger()) {
        debugger->resume();
    }
}

bool ScriptingDialog::requestStop(ScriptMachine &machine, QWidget *parent) {
    if (machine.isPluginStopping()) {
        return true;
    }
    auto &plugins = PluginSystem::instance();
    const bool discardDeviceDocuments =
        machine.hasPluginSession() && plugins.hasDevelopmentDeviceDocuments();
    if (discardDeviceDocuments) {
        if (WingMessageBox::warning(
                parent, tr("Stop plugin"),
                tr("Stop debugging and close this device plugin’s documents? "
                   "Unsaved changes in these documents will be discarded."),
                QMessageBox::Yes | QMessageBox::No,
                QMessageBox::No) != QMessageBox::Yes) {
            return false;
        }
    } else if (machine.hasPluginSession() &&
               plugins.developmentPluginHandledServiceCall() &&
               WingMessageBox::warning(
                   parent, tr("Stop plugin"),
                   tr("Unload this plugin? Its services will be disconnected."),
                   QMessageBox::Yes | QMessageBox::No,
                   QMessageBox::No) != QMessageBox::Yes) {
        return false;
    }
    machine.abortDbgScript(discardDeviceDocuments);
    return !machine.hasPluginSession() || machine.isPluginStopping();
}

void ScriptingDialog::on_stopscript() {
    if (requestStop(ScriptMachine::instance(), this)) {
        destoryFakeEditor();
    }
}

void ScriptingDialog::on_restartscript() {
    m_needRestart = true;
    on_stopscript();
    const auto &runner = ScriptMachine::instance();
    if (runner.hasPluginSession() && !runner.isPluginStopping()) {
        m_needRestart = false;
    }
}

void ScriptingDialog::on_stepinscript() {
    if (auto debugger = ScriptMachine::instance().debugger()) {
        debugger->stepIn();
    }
}

void ScriptingDialog::on_stepoutscript() {
    if (auto debugger = ScriptMachine::instance().debugger()) {
        debugger->stepOut();
    }
}

void ScriptingDialog::on_stepoverscript() {
    if (auto debugger = ScriptMachine::instance().debugger()) {
        debugger->stepOver();
    }
}

void ScriptingDialog::on_togglebreakpoint() {
    auto editor = currentEditor();
    if (editor && editor->isScriptMode()) {
        auto e = editor->editor();
        toggleBreakPoint(editor, e->textCursor().blockNumber() + 1);
    }
}

void ScriptingDialog::on_addbreakpoint() {
    auto editor = currentEditor();
    if (editor && editor->isScriptMode()) {
        auto e = editor->editor();
        addBreakPoint(editor, e->textCursor().blockNumber() + 1);
    }
}

void ScriptingDialog::on_removebreakpoint() {
    auto editor = currentEditor();
    if (editor && editor->isScriptMode()) {
        auto e = editor->editor();
        removeBreakPoint(editor, e->textCursor().blockNumber() + 1);
    }
}

void ScriptingDialog::applyDefaultDockSizes() {
    auto *editor = editorViewArea();
    auto *variables = m_dock->findDockWidget(QStringLiteral("Variables"));
    if (!editor || !variables || !variables->dockAreaWidget()) {
        return;
    }
    auto *left = ads::internal::findParent<ads::CDockSplitter *>(editor);
    auto *right = ads::internal::findParent<ads::CDockSplitter *>(
        variables->dockAreaWidget());
    if (!left || !right) {
        return;
    }
    auto *columns = ads::internal::findParent<ads::CDockSplitter *>(left);
    if (columns && columns->count() == 2) {
        const int width = columns->width();
        columns->setSizes({width * 3 / 5, width * 2 / 5});
    }
    for (auto *splitter : {left, right}) {
        if (splitter->count() == 2) {
            const int height = splitter->height();
            splitter->setSizes({height * 3 / 5, height * 2 / 5});
        }
    }
}

void ScriptingDialog::showEvent(QShowEvent *event) {
    if (m_curEditor) {
        try2ReloadEditor(m_curEditor);
    }
    FramelessMainWindow::showEvent(event);
    if (std::exchange(m_defaultDockSizesPending, false)) {
        QTimer::singleShot(0, this, &ScriptingDialog::applyDefaultDockSizes);
    }
}

void ScriptingDialog::closeEvent(QCloseEvent *event) {
    if (!m_buildOutput.isEmpty()) {
        event->ignore();
        return;
    }
    auto &runner = ScriptMachine::instance();
    if (runner.isRunning(ScriptMachine::Scripting)) {
        if (!runner.hasPluginSession() &&
            WingMessageBox::warning(
                this, this->windowTitle(),
                tr("A script is still running. Exit anyway?"),
                QMessageBox::Yes | QMessageBox::No) == QMessageBox::No) {
            event->ignore();
            return;
        }
        on_stopscript();
        if (runner.isRunning(ScriptMachine::Scripting)) {
            if (runner.isPluginStopping()) {
                connect(&runner, &ScriptMachine::sigOnPluginSessionStopped,
                        this, &QWidget::close, Qt::SingleShotConnection);
            }
            event->ignore();
            return;
        }
    }

    if (m_closeBehavior == CloseBehavior::CloseEditors && !about2Close()) {
        event->ignore();
        return;
    }
    if (!ScriptEditor::isAllClosed()) {
        event->ignore();
        this->hide();
        return;
    }

    m_savedLayout = m_dock->saveState();
    auto &set = SettingManager::instance();
    set.setLastUsedScriptPath(m_lastusedpath);
    set.setWatchExpressions(m_watchModel->expressionList());
    saveDockLayout();
    FramelessMainWindow::closeEvent(event);
}

void ScriptingDialog::keyPressEvent(QKeyEvent *event) {
    if (event->key() == Qt::Key_Alt) {
        setLinkVisible(true);
    }
}

void ScriptingDialog::keyReleaseEvent(QKeyEvent *event) {
    if (event->key() == Qt::Key_Alt) {
        setLinkVisible(false);
    }
}

bool ScriptingDialog::eventFilter(QObject *watched, QEvent *event) {
    auto type = event->type();
    if (watched == m_consoleout->viewport()) {
        if (type == QEvent::MouseButtonPress) {
            auto e = static_cast<QMouseEvent *>(event);
            if (e->modifiers() == Qt::AltModifier) {
                auto cursor = m_consoleout->cursorForPosition(e->pos());
                auto block = cursor.block();
                auto h = m_consoleout->consoleHighligher();
                if (h) {
                    auto info = h->blockEditorMetaInfo(block);
                    if (info.isClickable) {
                        auto *view = openScriptFile(info.section, false);
                        if (view && info.canGoto()) {
                            editorGotoPos(view, info.goToLine, info.goToCol);
                        }
                    }
                }
            }
        }
    }
    return FramelessMainWindow::eventFilter(watched, event);
}

ScriptEditor *ScriptingDialog::createFakeEditor(const QString &fileName,
                                                const QString &text) {
    if (m_fakeEditor == nullptr) {
        m_fakeEditor = new ScriptEditor(ScriptEditor::Mode::Script, this);
        m_fakeEditor->setReadOnly(true);
        m_fakeEditor->setFeature(
            ads::CDockWidget::DockWidgetFeature::DockWidgetClosable, false);
        m_fakeEditor->editor()->disconnect(); // disconnect all

        auto tab = m_fakeEditor->tabWidget();
        tab->setStyleSheet(
            QStringLiteral("QLabel{text-decoration:line-through;}"));

        auto ev = m_tbtneditors[ToolButtonIndex::EDITOR_VIEWS];
        auto menu = ev->menu();
        Q_ASSERT(menu);
        auto ta = m_fakeEditor->toggleViewAction();
        menu->addAction(ta);
        ev->setEnabled(true);
        m_dock->addDockWidget(ads::CenterDockWidgetArea, m_fakeEditor,
                              m_dock->centralWidget()->dockAreaWidget());
    }

    QFileInfo finfo(fileName);
    auto name = finfo.fileName();
    m_fakeEditor->setWindowTitle(name);
    m_fakeEditor->setWindowFilePath(fileName);
    m_fakeEditor->setTabToolTip(QStringLiteral("[?] ") + fileName);

    auto editor = m_fakeEditor->editor();
    editor->setPlainText(text);

    return m_fakeEditor;
}

void ScriptingDialog::destoryFakeEditor() {
    if (m_fakeEditor) {
        if (m_curEditor == m_fakeEditor) {
            m_curEditor = nullptr;
        }
        m_dock->removeDockWidget(m_fakeEditor);
        delete m_fakeEditor;
        m_fakeEditor = nullptr;
    }
}

void ScriptingDialog::destoryEditor(ScriptEditor *editor) {
    Q_ASSERT(editor);
    const auto &views = ScriptEditor::instances();
    if (currentEditor() == editor) {
        m_curEditor = nullptr;
    }
    m_tbtneditors[ToolButtonIndex::EDITOR_VIEWS]->setEnabled(views.size() != 0);

    if (m_dock->focusedDockWidget() == editor) {
        if (!views.isEmpty()) {
            for (const auto &p : views) {
                if (p != editor && p->isCurrentTab()) {
                    p->setFocus();
                }
            }
        }
    }

    if (editor != m_fakeEditor) {
        updateRecentFile(editor);
    }
    editor->deleteDockWidget();
    updateEditModeEnabled();
}

void ScriptingDialog::setLinkVisible(bool b) {
    auto h = m_consoleout->consoleHighligher();
    const auto blks = m_consoleout->visibleTextBlocks();
    for (const auto &blk : blks) {
        auto info = h->blockEditorMetaInfo(blk);
        if (info.isClickable && info.canGoto()) {
            QTextCursor cursor(blk);
            cursor.select(QTextCursor::BlockUnderCursor);
            auto fmt = cursor.charFormat();
            fmt.setFontUnderline(b);
            cursor.setCharFormat(fmt);
        }
    }

    auto view = m_consoleout->viewport();
    if (b) {
        view->setCursor(Qt::PointingHandCursor);
    } else {
        view->unsetCursor();
    }
}

void ScriptingDialog::reportBusyScriptRun() {
    WingMessageBox::critical(this, tr("Error"),
                             tr("A script is already running."));
}

QPixmap ScriptingDialog::markFromPath(ThemeManager::StandardIcon icon) {
    return ThemeManager::instance().standardPixmap(icon);
}

EditorSaveResult ScriptingDialog::saveAndClose(ScriptEditor *editor) {
    if (!editor->isDocumentOpen()) {
        return {};
    }
    const auto status = showStatus(tr("Saving..."));
    const auto result = editor->saveWithResult();
    if (result) {
        destoryEditor(editor);
    }
    return result;
}

void ScriptingDialog::discardAndClose(ScriptEditor *editor) {
    if (editor->isDocumentOpen()) {
        destoryEditor(editor);
    }
}
