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

#ifndef SCRIPTINGDIALOG_H
#define SCRIPTINGDIALOG_H

#include <QFutureWatcher>
#include <QKeySequence>
#include <QLabel>
#include <QMessageBox>
#include <QPointer>
#include <QProgressBar>
#include <QShortcut>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTableView>
#include <QTextBrowser>
#include <QTimer>
#include <QUrl>

#include "QWingRibbon/ribbon.h"
#include "QWingRibbon/ribbonbuttongroup.h"
#include "Qt-Advanced-Docking-System/src/DockManager.h"
#include "Qt-Advanced-Docking-System/src/DockWidget.h"
#include "WingCodeEdit/wingsquiggleinfomodel.h"

#include "class/file/recentfilemanager.h"
#include "class/settings/thememanager.h"
#include "control/console/scriptingconsole.h"
#include "control/editor/editorsaveresult.h"
#include "control/editor/scripteditor.h"
#include "control/editor/scriptprojectview.h"
#include "control/idbtreeview.h"
#include "control/objtreewidget.h"
#include "dialog/common/operationstatus.h"
#include "dialog/settingdialog.h"
#include "framelessmainwindow.h"
#include "luau/lsp/luaulanguageserver.h"
#include "luau/scriptbuild.h"
#include "model/dbgcallstackmodel.h"
#include "model/idbwatchmodel.h"

class ScriptingDialog : public FramelessMainWindow {
    Q_OBJECT

private:
    enum ToolButtonIndex : uint {
        UNDO_ACTION = 0,
        REDO_ACTION,
        SAVE_ACTION,
        SAVEAS_ACTION,
        COPY_ACTION,
        DBG_RUN_ACTION,
        DBG_RUN_DBG_ACTION,
        DBG_PAUSE_ACTION,
        DBG_CONTINUE_ACTION,
        DBG_STOP_ACTION,
        DBG_RESTART_ACTION,
        DBG_STEPINTO_ACTION,
        DBG_STEPOVER_ACTION,
        DBG_STEPOUT_ACTION,
        EDITOR_VIEWS,
        TOOL_VIEWS,
        TOOL_BUTTON_IDX_MAX
    };

public:
    enum class CloseBehavior { HideWithOpenEditors, CloseEditors };

    explicit ScriptingDialog(
        SettingDialog *setdlg,
        CloseBehavior closeBehavior = CloseBehavior::HideWithOpenEditors,
        QWidget *parent = nullptr);
    virtual ~ScriptingDialog();

    void initConsole();
    bool openProject(const QString &path);
    bool openDocument(const QString &path);
    bool openDocumentWithHistory(const QString &path);
    bool closeProject();
    bool try2CloseScriptViews(const QList<ScriptEditor *> &views);

    bool about2Close();
    static bool requestStop(ScriptMachine &machine, QWidget *parent);

private:
    void initializeRecentHistory();
    void reopenRecentScript(const RecentFileManager::RecentInfo &info);
    void updateRecentFile(ScriptEditor *editor);

    void buildUpRibbonBar();
    void saveDockLayout();

    RibbonTabContent *buildFilePage(RibbonTabContent *tab);
    RibbonTabContent *buildEditPage(RibbonTabContent *tab);
    RibbonTabContent *buildViewPage(RibbonTabContent *tab);
    RibbonTabContent *buildBuildPage(RibbonTabContent *tab);
    RibbonTabContent *buildDebugPage(RibbonTabContent *tab);
    RibbonTabContent *buildSettingPage(RibbonTabContent *tab);
    RibbonTabContent *buildAboutPage(RibbonTabContent *tab);

    ads::CDockAreaWidget *
    buildUpVarShowDock(ads::CDockManager *dock, ads::DockWidgetArea area,
                       ads::CDockAreaWidget *areaw = nullptr);
    ads::CDockAreaWidget *
    buildUpVarWatchDock(ads::CDockManager *dock, ads::DockWidgetArea area,
                        ads::CDockAreaWidget *areaw = nullptr);
    ads::CDockAreaWidget *
    buildUpOutputShowDock(ads::CDockManager *dock, ads::DockWidgetArea area,
                          ads::CDockAreaWidget *areaw = nullptr);
    ads::CDockAreaWidget *
    buildUpStackShowDock(ads::CDockManager *dock, ads::DockWidgetArea area,
                         ads::CDockAreaWidget *areaw = nullptr);
    ads::CDockAreaWidget *
    buildSymbolShowDock(ads::CDockManager *dock, ads::DockWidgetArea area,
                        ads::CDockAreaWidget *areaw = nullptr);

    ads::CDockAreaWidget *
    buildDiagnosisDock(ads::CDockManager *dock, ads::DockWidgetArea area,
                       ads::CDockAreaWidget *areaw = nullptr);

    void buildProjectDock(ads::CDockManager *dock);

    void buildUpDockSystem(QWidget *container);
    void applyDefaultDockSizes();

    bool newOpenFileSafeCheck();

    ads::CDockWidget *buildDockWidget(ads::CDockManager *dock,
                                      const QString &widgetName,
                                      const QString &displayName,
                                      QWidget *content,
                                      ToolButtonIndex index = TOOL_VIEWS);

    Q_REQUIRED_RESULT OperationStatus showStatus(const QString &status);
    bool saveScript(ScriptEditor *editor);
    void reloadWithStatus(ScriptEditor *editor);
    QMessageBox::StandardButton saveRequest();
    bool saveEditors(const QString &root, bool showSuccess = false);
    bool saveEditors(const QList<QPointer<ScriptEditor>> &editors,
                     bool showSuccess);

    void startBuild(bool package);
    void finishBuild();
    void showBuildResult(bool succeeded, const QString &details);
    void reportBuild(const QString &text, bool error);
    QString chooseCompileOutput(const QString &input, bool project);

private:
    inline void addPerformClickShortcut(QToolButton *btn,
                                        const QKeySequence &shortcut) {
        Q_ASSERT(btn && !shortcut.isEmpty());
        auto shortCut = new QShortcut(shortcut, this);
        shortCut->setContext(Qt::WindowShortcut);
        connect(shortCut, &QShortcut::activated, btn,
                &QToolButton::animateClick);
        setPannelActionToolTip(btn, shortcut);
    }

    template <typename Func>
    inline QToolButton *
    addPannelAction(RibbonButtonGroup *pannel, ThemeManager::StandardIcon icon,
                    const QString &title, Func &&slot,
                    const QKeySequence &shortcut = QKeySequence(),
                    QMenu *menu = nullptr,
                    const QString &description = QString()) {
        return addPannelAction(pannel,
                               ThemeManager::instance().standardIcon(icon),
                               title, slot, shortcut, menu, description);
    }

    template <typename Func>
    inline QToolButton *addPannelAction(
        RibbonButtonGroup *pannel, const QIcon &icon, const QString &title,
        Func &&slot, const QKeySequence &shortcut = QKeySequence(),
        QMenu *menu = nullptr, const QString &description = QString()) {
        Q_ASSERT(pannel);
        auto a = new QToolButton(pannel);
        a->setText(title);

        a->setIcon(icon);
        a->setAccessibleName(title);
        a->setAccessibleDescription(description);
        a->setProperty("wingActionDescription", description);
        setPannelActionToolTip(a, shortcut);

        if (!shortcut.isEmpty()) {
            auto shortCut = new QShortcut(shortcut, this);
            shortCut->setContext(Qt::WindowShortcut);
            connect(shortCut, &QShortcut::activated, a, &QToolButton::click);
        }

        a->setMenu(menu);
        if (menu) {
            a->setArrowType(Qt::DownArrow);
            a->setPopupMode(QToolButton::InstantPopup);
        }
        connect(a, &QToolButton::clicked, this, slot);
        pannel->addButton(a);
        return a;
    }

    template <typename Func>
    inline QAction *newAction(const QString &title, Func &&slot,
                              const QKeySequence &shortcut = QKeySequence()) {
        auto a = new QAction(this);
        a->setText(title);
        a->setShortcutVisibleInContextMenu(true);
        a->setShortcut(shortcut);
        connect(a, &QAction::triggered, this, slot);
        return a;
    }

    inline void
    setPannelActionToolTip(QToolButton *action,
                           const QKeySequence &shortcut = QKeySequence()) {
        Q_ASSERT(action);
        const auto description =
            action->property("wingActionDescription").toString();
        const auto title =
            (description.isEmpty() ? action->text() : description)
                .toHtmlEscaped();
        action->setToolTip(
            shortcut.isEmpty()
                ? QStringLiteral("<p align=\"center\">%1</p>").arg(title)
                : QStringLiteral(
                      "<p align=\"center\">%1</p><p align=\"center\">%2</p>")
                      .arg(title, shortcut.toString().toHtmlEscaped()));
    }

private:
    void registerMark();
    QPixmap markFromPath(ThemeManager::StandardIcon icon);

    void registerEditorView(ScriptEditor *editor);
    void renameSymbol(ScriptEditor *editor, const QTextCursor &cursor);
    QMap<QString, QString> renameEditorSnapshots() const;
    void reviewSymbolRename(LuauLanguageServer::RenameParams params,
                            const LuauLanguageServer::RenameResult &result);
    void applySymbolRename(const LuauLanguageServer::RenameParams &params,
                           const LuauLanguageServer::RenameResult &result);
    void showRenameError(LuauLanguageServer::RenameError error,
                         const QString &path = {});
    bool
    matchesRenameProject(const LuauLanguageServer::RenameParams &params) const;
    bool matchesRenameSnapshots(
        const LuauLanguageServer::RenameResult &result) const;
    ads::CDockAreaWidget *editorViewArea() const;

    void updateEditModeEnabled();
    void updateProjectUi();
    void updateProjectActions();
    ScriptEditor *currentEditor() const;
    void swapEditor(ScriptEditor *old, ScriptEditor *cur);
    void updateWindowTitle();

    void updateRunDebugMode(bool disable = false);

    ScriptEditor *findEditorView(const QString &filename);
    ScriptEditor *activateScriptFile(const QString &path);
    bool openDocument(const QString &path, bool recordHistory);
    ScriptEditor *
    openScriptFile(const QString &filename, bool reportAlreadyOpen = true,
                   const RecentFileManager::RecentInfo *recent = nullptr);
    void closeRequestedEditor();

    void startDebugScript(const QString &fileName);
    QString savedRunTarget();
    void warnChangedDebugSource(ScriptEditor *editor);

    void addBreakPoint(ScriptEditor *editor, int line);
    void removeBreakPoint(ScriptEditor *editor, int line);
    void toggleBreakPoint(ScriptEditor *editor, int line);

    void updateCursorPosition();

    void reloadEditor(ScriptEditor *editor);
    void try2ReloadEditor(ScriptEditor *editor);

    void updateUI();

    void editorGotoPos(ScriptEditor *editor, int line, int col);

private slots:
    void updateDebugVariables(LuauDebugger *debugger, int row);
    void goRunFileLine(const QString &file, int lineNr);

    void on_newfile();
    void on_openfile();
    void on_openproject();
    void on_newproject();
    void on_projectproperties();
    void on_closeproject();
    void on_reload();
    void on_exit();

    void on_save();
    void on_saveas();
    bool on_saveall();
    void on_compilescript();
    void on_packageproject();

    void on_undofile();
    void on_redofile();
    void on_cutfile();
    void on_copyfile();
    void on_pastefile();
    void on_delete();

    void on_findfile();
    void on_replace();
    void on_gotoline();

    void on_codefmt();

    void on_about();
    void on_sponsor();
    void on_wiki();

    void on_fullScreen();
    void on_restoreLayout();

    void on_runscript();
    void on_rundbgscript();
    void on_pausescript();
    void on_continuescript();
    void on_stopscript();
    void on_restartscript();
    void on_stepinscript();
    void on_stepoutscript();
    void on_stepoverscript();

    void on_togglebreakpoint();
    void on_addbreakpoint();
    void on_removebreakpoint();

protected:
    virtual void showEvent(QShowEvent *event) override;
    virtual void closeEvent(QCloseEvent *event) override;
    virtual void keyPressEvent(QKeyEvent *event) override;
    virtual void keyReleaseEvent(QKeyEvent *event) override;
    virtual bool eventFilter(QObject *watched, QEvent *event) override;

private:
    ScriptEditor *createFakeEditor(const QString &fileName,
                                   const QString &text);
    void destoryFakeEditor();

    void destoryEditor(ScriptEditor *editor);

    void setLinkVisible(bool b);

    void reportBusyScriptRun();

private:
    const CloseBehavior m_closeBehavior;
    ads::CDockManager *m_dock = nullptr;
    QStatusBar *m_status = nullptr;
    QLabel *m_operationStatusLabel = nullptr;
    QString m_operationStatus;
    QProgressBar *m_buildProgress = nullptr;
    QLabel *m_buildStatus = nullptr;
    QTimer m_buildStatusTimer;
    QFutureWatcher<ScriptBuildResult> m_buildWatcher;
    bool m_renameInProgress = false;
    QString m_buildOutput;
    ScriptEditor *m_curEditor = nullptr;
    QList<QMetaObject::Connection> m_curConnections;
    WingSquiggleInfoModel *m_squinfoModel = nullptr;
    QList<QWidget *> m_editStateWidgets;

    QList<QToolButton *> m_projectActions;
    QToolButton *m_compileAction = nullptr;
    QToolButton *m_packageAction = nullptr;
    ScriptProjectView *m_projectView = nullptr;
    ads::CDockWidget *m_projectDock = nullptr;
    QStackedWidget *m_projectPages = nullptr;

    ads::CDockWidget *m_outConsole = nullptr;
    ads::CDockWidget *m_dbgVarView = nullptr;
    ads::CDockWidget *m_dbgWatchView = nullptr;

    QVector<QToolButton *> m_tbtneditors;

    QMenu *m_recentFileMenu = nullptr;
    QMenu *m_recentProjectMenu = nullptr;
    RecentFileManager *m_recentProjectHistory = nullptr;
    RecentFileManager *m_recentFileHistory = nullptr;
    Ribbon *m_ribbon = nullptr;
    SettingDialog *m_setdialog = nullptr;

    QPair<QString, int> m_lastCurLine = {QString(), -1};
    QSet<QString> m_changedDebugSources;
    bool m_needRestart = false;

    QString m_lastusedpath;

    // widgets for debugging
    ScriptingConsole *m_consoleout = nullptr;
    IDBTreeView *m_varshow = nullptr;
    IDBWatchModel *m_watchModel = nullptr;
    DbgCallStackModel *m_callstack = nullptr;
    ObjTreeWidget *m_sym = nullptr;
    ScriptEditor *m_fakeEditor = nullptr;

    QLabel *m_statusLabel = nullptr;

    bool m_defaultDockSizesPending = false;
    QByteArray m_defaultLayout;
    QByteArray m_savedLayout;

    EditorSaveResult saveAndClose(ScriptEditor *editor);
    void discardAndClose(ScriptEditor *editor);
};

#endif // SCRIPTINGDIALOG_H
