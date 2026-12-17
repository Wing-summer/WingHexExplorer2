/*==============================================================================
 ** Copyright (C) 2026-2029 WingSummer
 **
 ** This program is free software: you can redistribute it and/or modify it
 ** under the terms of the GNU Affero General Public License as published by the
 ** Free Software Foundation, version 3.
 **
 ** This program is distributed in the hope that it will be useful, but WITHOUT
 ** ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 ** FITNESS FOR A PARTICULAR PURPOSE. See the GNU Affero General Public License
 ** for more details.
 **
 ** You should have received a copy of the GNU Affero General Public License
 ** along with this program. If not, see <https://www.gnu.org/licenses/>.
 ** =============================================================================
 */

#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <memory>

#include <QAnyStringView>
#include <QByteArray>
#include <QFutureWatcher>
#include <QMainWindow>
#include <QObject>
#include <QPixmap>
#include <QPointer>
#include <QReadWriteLock>
#include <QSet>
#include <QShortcut>
#include <QStringList>
#include <QTableView>
#include <QTextBrowser>
#include <QToolButton>
#include <QTreeView>
#include <QUndoView>
#include <QtConcurrent/QtConcurrentRun>

#include "QWingRibbon/ribbon.h"
#include "QWingRibbon/ribbonbuttongroup.h"
#include "QWingRibbon/ribbontabcontent.h"
#include "Qt-Advanced-Docking-System/src/DockManager.h"
#include "Qt-Advanced-Docking-System/src/DockWidget.h"
#include "WingPlugin/iwingplugin.h"

#include "class/file/recentfilemanager.h"
#include "class/plugin/pluginhostservices.h"
#include "class/settings/thememanager.h"
#include "control/console/consolehighlighanim.h"
#include "control/console/scriptingconsole.h"
#include "control/editor/editorsaveresult.h"
#include "control/editorview.h"
#include "control/idbtreeview.h"
#include "control/qtableviewext.h"
#include "control/searchabletextbrowser.h"
#include "dialog/common/operationstatus.h"
#include "dialog/diffdialog.h"
#include "dialog/splashdialog.h"
#include "model/bookmarksmodel.h"
#include "model/checksummodel.h"
#include "model/metadatamodel.h"
#include "model/numshowmodel.h"
#include "scriptingdialog.h"
#include "settingdialog.h"

class BackgroundScriptOutput;
class PluginSystem;
class ScriptEnvironment;

class MainWindow : public QMainWindow {
    Q_OBJECT

    friend class PluginSystem;

public:
    explicit MainWindow(SplashDialog *splash);
    virtual ~MainWindow() override;

private:
    enum PageIndex {
        PAGE_FILE,
        PAGE_EDIT,
        PAGE_VIEW,
        PAGE_PLUGIN,
        PAGE_SETTING,
        PAGE_ABOUT
    };

    enum ToolButtonIndex : uint {
        EDITOR_VIEWS = 0,
        TOOL_VIEWS,
        PLUGIN_VIEWS,
        EDITOR_WINS,
        UNDO_ACTION,
        REDO_ACTION,
        OPEN_EXT,
        LAYOUT_ACTION,
        TOOL_BUTTON_IDX_MAX
    };

    struct NumberTableRow {
        IWingPluginBase *owner;
        IWingPlugin::HostServiceRegistrar::NumberTableFormatter formatter;
    };

private:
    void buildUpRibbonBar();
    void buildUpDockSystem(QWidget *container);
    void finishBuildDockSystem();
    void updateDeviceMenu();
    void refreshScriptRunnerMenus();
    void checkForUpdates(bool manual);

    ads::CDockAreaWidget *buildUpLogDock(ads::CDockManager *dock,
                                         ads::DockWidgetArea area,
                                         ads::CDockAreaWidget *areaw = nullptr);
    ads::CDockAreaWidget *
    buildUpFindResultDock(ads::CDockManager *dock, ads::DockWidgetArea area,
                          ads::CDockAreaWidget *areaw = nullptr);
    ads::CDockAreaWidget *
    buildUpNumberShowDock(ads::CDockManager *dock, ads::DockWidgetArea area,
                          ads::CDockAreaWidget *areaw = nullptr);
    ads::CDockAreaWidget *
    buildUpHashResultDock(ads::CDockManager *dock, ads::DockWidgetArea area,
                          ads::CDockAreaWidget *areaw = nullptr);
    ads::CDockAreaWidget *
    buildUpHexBookMarkDock(ads::CDockManager *dock, ads::DockWidgetArea area,
                           ads::CDockAreaWidget *areaw = nullptr);
    ads::CDockAreaWidget *
    buildUpHexMetaDataDock(ads::CDockManager *dock, ads::DockWidgetArea area,
                           ads::CDockAreaWidget *areaw = nullptr);
    ads::CDockAreaWidget *
    buildUpDecodingStrShowDock(ads::CDockManager *dock,
                               ads::DockWidgetArea area,
                               ads::CDockAreaWidget *areaw = nullptr);
    ads::CDockAreaWidget *
    buildUpScriptConsoleDock(ads::CDockManager *dock, ads::DockWidgetArea area,
                             ads::CDockAreaWidget *areaw = nullptr);
    ads::CDockAreaWidget *
    buildUpScriptBgOutputDock(ads::CDockManager *dock, ads::DockWidgetArea area,
                              ads::CDockAreaWidget *areaw = nullptr);
    ads::CDockAreaWidget *
    buildUpScriptObjDock(ads::CDockManager *dock, ads::DockWidgetArea area,
                         ads::CDockAreaWidget *areaw = nullptr);
    ads::CDockAreaWidget *
    buildUpUndoStackDock(ads::CDockManager *dock, ads::DockWidgetArea area,
                         ads::CDockAreaWidget *areaw = nullptr);

    RibbonTabContent *buildFilePage(RibbonTabContent *tab);
    RibbonTabContent *buildEditPage(RibbonTabContent *tab);
    RibbonTabContent *buildViewPage(RibbonTabContent *tab);
    RibbonTabContent *buildScriptPage(RibbonTabContent *tab);
    RibbonTabContent *buildPluginPage(RibbonTabContent *tab);
    RibbonTabContent *buildSettingPage(RibbonTabContent *tab);
    RibbonTabContent *buildAboutPage(RibbonTabContent *tab);

    void registerPluginSettingPage(IWingPlugin *plugin, SettingPage *page);
    void ensureSettingsDialog();
    void showSettingsPage(QAnyStringView id);
    void installPluginEditorWidgets();
    void registerPluginEditorWidgets(
        WingHex::IWingPlugin *plugin,
        const QList<PluginHostServices::EditorViewRegistration> &registrations);
    void addNumberTableItems(
        IWingPlugin *plugin,
        const QList<PluginHostServices::NumberTableItem> &items);
    void removeNumberTableItems(IWingPluginBase *plugin);
    void installEditorViewWidget(
        EditorView *editor,
        const PluginHostServices::EditorViewRegistration &registration);
    void registerGlobalSwitchViewLoop();

    Q_REQUIRED_RESULT OperationStatus showStatus(const QString &status);
    void refreshOperationStatus(bool announce = false);

private:
    EditorView *newfileGUI();
    EditorView *openSelectedDocument(const QString &filename, bool workspace);
    void openComparisonSource(DiffDialog::Side side);
    void closeEditorWithPrompt(EditorView *editor);
    void openSelectedDocuments(const QStringList &files,
                               bool forceWorkspace = false);

private slots:
    void on_newfile();
    void on_openfile();
    void on_openworkspace();
    void on_reload();

    void on_save();
    void on_saveall();
    void on_convpro();
    void on_saveas();
    void on_exportfile();
    void on_savesel();

    void on_undofile();
    void on_redofile();
    void on_cutfile();
    void on_copyfile();
    void on_pastefile();
    void on_delete();
    void on_clone();

    void on_findfile();
    void on_gotoline();
    void on_encoding();
    void on_checksum();
    void on_fileInfo();
    void on_baseAddr();
    void on_hexWidth();

    void on_cuthex();
    void on_copyhex();
    void on_pastehex();
    void on_fill();
    void on_fillzero();

    void on_bookmark();
    void on_bookmarkdel();
    void on_bookmarkcls();

    void on_metadata();
    void on_metadataedit();
    void on_metadatadel();
    void on_metadatacls();

    void on_metadatafg(bool checked);
    void on_metadatabg(bool checked);
    void on_metadatacomment(bool checked);
    void on_metashowall();
    void on_metahideall();

    void on_togglelocked();
    void on_toggleover();

    void on_clearfindresult();
    void on_exportfindresult();
    void on_locChanged();
    void on_selectionChanged();
    void on_editableAreaClicked(QHexRenderer::Areas area);

    void on_fullScreen();
    void on_saveLayout();
    void on_delLayout();
    void on_exportlog();
    void on_clslog();
    void on_inspectQt();

    void on_scriptwindow();
    void on_compare();
    void on_settingCompare();
    void on_settingGeneral();
    void on_settingPlugin();

    void on_about();
    void on_sponsor();
    void on_wiki();
    void on_update();

public:
    bool try2CloseHexViews(const QList<EditorView *> views);
    bool try2CloseScriptViews(const QList<ScriptEditor *> views);

    void setTextMode(bool enabled);
    void updateTextMode();

public:
    ErrFile openFile(const QString &file, EditorView **editor);
    ErrFile openExtFile(const QString &ext, const QString &file,
                        EditorView **editor);
    ErrFile openWorkSpace(const QString &file, EditorView **editor);

    ErrFile saveEditor(EditorView *editor, const QString &filename,
                       bool isExport = false, bool forceWorkspace = false);
    ErrFile closeEditor(EditorView *editor, bool force);

    void openScriptDocument(const QString &path, SplashDialog *splash);

    EditorView *currentEditor();
    void adjustEditorFocus(EditorView *closedEditor);

    void saveTableContent(QAbstractItemModel *model);

    void openFiles(const QStringList &files);

    void addRecentFile(EditorView *editor, const QString &fileName,
                       bool isWorkspace = false);
    void updateRecentFile(EditorView *editor);

private:
    void updateNumberTable(bool force);
    void updateStringDec(bool notifyPlugins = false);
    void updateUI();

    void createScriptDialog(SplashDialog *d);

    void updateOverwriteIndicator();

private:
    IWingPlugin::FileType getEditorViewFileType(EditorView *view);

    ads::CDockWidget *buildDockWidget(ads::CDockManager *dock,
                                      const QString &widgetName,
                                      const QString &displayName,
                                      QWidget *content,
                                      ToolButtonIndex index = TOOL_VIEWS);
    EditorView *findEditorView(const QUrl &filename);

    bool newOpenFileSafeCheck();
    EditorView *installOpenedEditor(EditorView *editor);
    void registerClonedEditorView(EditorView *editor);

    void swapEditor(EditorView *old, EditorView *cur);
    void updateWindowTitle(EditorView *view);

    void loadFindResult(EditorView *view);

    void updateEditModeEnabled();

    void setCurrentHexEditorScale(qreal rate);

    QHexView *currentHexView();

    void loadCacheIcon();
    QMessageBox::StandardButton saveRequest();

    bool reportErrFileError(ErrFile err, const QPixmap &toastIcon,
                            const QString &okMsg, const QString &errMsg);

    inline ads::CDockAreaWidget *editorViewArea() const;

    void restoreLayout(const QByteArray &layout);

protected:
    virtual void closeEvent(QCloseEvent *event) override;
    virtual void showEvent(QShowEvent *event) override;
    virtual void mousePressEvent(QMouseEvent *event) override;
    virtual bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void resumeCloseAfterBackgroundStop();
    void showPluginDefinitionWarning();

private:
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
        const auto tooltip =
            (description.isEmpty() ? title : description).toHtmlEscaped();
        a->setAccessibleName(title);
        a->setAccessibleDescription(description);
        a->setToolTip(
            shortcut.isEmpty()
                ? QStringLiteral("<p align=\"center\">%1</p>").arg(tooltip)
                : QStringLiteral(
                      "<p align=\"center\">%1</p><p align=\"center\">%2</p>")
                      .arg(tooltip, shortcut.toString().toHtmlEscaped()));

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
    inline QToolButton *
    addCheckablePannelAction(RibbonButtonGroup *pannel,
                             ThemeManager::StandardIcon icon,
                             const QString &title, Func &&slot,
                             const QKeySequence &shortcut = QKeySequence()) {
        Q_ASSERT(pannel);
        auto a = new QToolButton(pannel);
        a->setText(title);
        a->setIcon(ThemeManager::instance().standardIcon(icon));
        a->setCheckable(true);
        a->setChecked(false);

        if (!shortcut.isEmpty()) {
            auto shortCut = new QShortcut(shortcut, this);
            shortCut->setContext(Qt::WindowShortcut);
            connect(shortCut, &QShortcut::activated, a, &QToolButton::click);
        }

        connect(a, &QToolButton::toggled, this, slot);
        pannel->addButton(a);
        return a;
    }

    template <typename Func>
    inline QAction *
    newCheckableAction(QObject *parent, const QString &title, Func &&slot,
                       const QKeySequence &shortcut = QKeySequence()) {
        auto a = new QAction(parent);
        a->setText(title);
        a->setShortcutVisibleInContextMenu(true);
        a->setShortcut(shortcut);
        a->setCheckable(true);
        connect(a, &QAction::triggered, this, slot);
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

    template <typename Func>
    inline QAction *newAction(const QIcon &icon, const QString &title,
                              Func &&slot,
                              const QKeySequence &shortcut = QKeySequence()) {
        QAction *a = newAction(title, slot, shortcut);
        a->setIcon(icon);
        return a;
    }

    template <typename Func>
    inline QAction *newAction(ThemeManager::StandardIcon icon,
                              const QString &title, Func &&slot,
                              const QKeySequence &shortcut = QKeySequence()) {
        return newAction(ThemeManager::instance().standardIcon(icon), title,
                         slot, shortcut);
    }

    /* =============== some templates for async execution ===============*/
    template <typename ReturnType, typename ExecFunc, typename FinishFunc>
    inline void ExecAsync(ExecFunc &&execFunc, FinishFunc &&finishFunc) {
        QFutureWatcher<ReturnType> *watcher = new QFutureWatcher<ReturnType>();

        QObject::connect(watcher, &QFutureWatcher<ReturnType>::finished, this,
                         [=]() mutable {
                             ReturnType paramName = watcher->result();
                             finishFunc(paramName);
                             watcher->deleteLater();
                         });

        auto fu = QtConcurrent::run([=]() -> ReturnType { return execFunc(); });
        watcher->setFuture(fu);
    }

    template <typename ExecFunc, typename FinishFunc>
    inline void ExecAsync_VOID(ExecFunc &&execFunc, FinishFunc &&finishFunc) {
        QFutureWatcher<void> *watcher = new QFutureWatcher<void>();

        QObject::connect(watcher, &QFutureWatcher<void>::finished, this,
                         [=]() mutable {
                             finishFunc();
                             watcher->deleteLater();
                         });

        auto fu = QtConcurrent::run([=]() -> void { return execFunc(); });
        watcher->setFuture(fu);
    }

    inline static void blinkWidget(QWidget *widget, int timesLeft,
                                   int interval) {
        Q_ASSERT(widget);
        if (timesLeft <= 0) {
            widget->setEnabled(true);
            return;
        }

        widget->setEnabled(false);
        QTimer::singleShot(interval, widget, [=]() {
            widget->setEnabled(true);
            QTimer::singleShot(interval, widget, [=]() {
                blinkWidget(widget, timesLeft - 1, interval);
            });
        });
    }

signals:
    void sigOnClosed();
    void sigOnWindowShown();

private:
    QVector<QToolButton *> m_toolBtneditors;
    QList<QWidget *> m_editStateWidgets;
    QList<QToolButton *> m_hexLayoutButtons;
    QToolButton *m_textMode = nullptr;
    QReadWriteLock m_editorLock;
    QSet<EditorView *> m_closingEditors;
    EditorView *m_curEditor = nullptr;
    QList<QMetaObject::Connection> m_curConnections;

    bool m_islittle = true;
    bool m_unsignedHex = false;

    ads::CDockManager *m_dock = nullptr;
    QLabel *m_editArea = nullptr;
    QLabel *m_statusLabel = nullptr;
    QString m_operationStatus;
    QTextBrowser *m_logbrowser = nullptr;
    SearchableTextBrowser *m_txtDecode = nullptr;
    QUndoView *m_undoView = nullptr;

    QLabel *m_lblloc = nullptr;
    QLabel *m_lblsellen = nullptr;
    QStatusBar *m_status = nullptr;

    QAction *m_aShowMetafg = nullptr;
    QAction *m_aShowMetabg = nullptr;
    QAction *m_aShowMetaComment = nullptr;

    QToolButton *m_iSaved = nullptr;
    QToolButton *m_iReadWrite = nullptr;
    QToolButton *m_iLocked = nullptr;
    QToolButton *m_iCanOver = nullptr;

    QToolButton *m_sSaved = nullptr;
    QToolButton *m_sReadWrite = nullptr;
    QToolButton *m_sLocked = nullptr;
    QToolButton *m_sCanOver = nullptr;

    // cache icon
    QIcon m_infoSaved, m_infoUnsaved;
    QIcon m_infoWriteable, m_infoReadonly;
    QIcon m_infoLock, m_infoUnLock;
    QIcon m_infoCanOver, m_infoCannotOver;

    QPixmap m_pixLock;
    QPixmap m_pixReadonly;
    QPixmap m_pixCanOver, m_pixCannotOver;

    QTableViewExt *m_findresult = nullptr;
    FindResultModel *m_findResultModel = nullptr;
    QTableViewExt *m_hash = nullptr;
    CheckSumModel *m_hashModel = nullptr;
    QTableViewExt *m_bookMark = nullptr;
    BookMarksModel *m_bookMarkModel = nullptr;
    QTableViewExt *m_metadata = nullptr;
    MetaDataModel *m_metadataModel = nullptr;

    QTableViewExt *m_numshowtable = nullptr;

    QList<NumberTableRow> m_numberTableRows;
    NumShowModel *m_numsitem = nullptr;
    QPointer<QHexView> m_numberView;
    qsizetype m_numberOffset = -1;
    ads::CDockWidget *m_find = nullptr;
    ads::CDockWidget *m_hashtable = nullptr;

    QVarLengthArray<QAction *, QStringConverter::Encoding::LastEncoding>
        m_findEncoding;

    QPointer<DiffDialog> m_diffDialog;
    ScriptingDialog *m_scriptDialog = nullptr;
    ScriptingConsole *m_scriptConsole = nullptr;
    BackgroundScriptOutput *m_bgScriptOutput = nullptr;
    enum class BackgroundCloseState { Idle, Stopping, Ready };
    BackgroundCloseState m_backgroundCloseState = BackgroundCloseState::Idle;

    ConsoleHighlighAnim *m_hlAnim = nullptr;
    Ribbon *m_ribbon = nullptr;
    size_t m_newIndex = 1;
    ads::CDockWidget *m_console = nullptr;

    IDBTreeView *m_scriptObjView = nullptr;
    LuauVariableRegistry m_scriptObjReg;

    QAction *m_aDelBookMark = nullptr;
    QAction *m_aDelMetaData = nullptr;

    QByteArray m_defaultLayout;
    QString m_lastusedpath;

    enum class UpdateCheckMode { Idle, Automatic, Manual };
    UpdateCheckMode m_updateCheckMode = UpdateCheckMode::Idle;

    bool m_initializing = true;
    SettingDialog *m_setdialog = nullptr;
    RecentFileManager *m_recentmanager = nullptr;
    QMenu *m_recentMenu = nullptr;

    RibbonButtonGroup *m_pluginSettingsGroup = nullptr;
    QList<QMenu *> m_scriptContexts;
    RibbonButtonGroup *m_scriptRunnerGroup = nullptr;
    QAction *m_noDeviceAction = nullptr;

    // for plugin system use
    QHash<QString, RibbonTabContent *> m_ribbonMaps;
    QList<QMenu *> m_hexContextMenu;
    QHash<IWingPlugin *, QList<PluginHostServices::EditorViewRegistration>>
        m_editorViewWidgets;

    QList<SettingPage *> m_settingPages;
    SettingPage *m_otherSettingsPage = nullptr;
    // Disconnect page callbacks before QWidget destroys its child widgets.
    QObject m_pluginSettingConnections;

    // Also releases partially initialized services if construction fails.
    std::unique_ptr<ScriptEnvironment> m_scriptEnvironment;

    // these variables will be invalid after restoring state
    ads::CDockAreaWidget *m_leftViewArea = nullptr;
    ads::CDockAreaWidget *m_rightViewArea = nullptr;
    ads::CDockAreaWidget *m_topViewArea = nullptr;
    ads::CDockAreaWidget *m_bottomViewArea = nullptr;

    void closeRequestedEditor();
    EditorSaveResult saveDocument(EditorView *editor, bool saveAs = false);

    void reportSaveResult(const EditorSaveResult &result);

    EditorSaveResult saveAndClose(EditorView *editor);
    void discardAndClose(EditorView *editor);
};

#endif // MAINWINDOW_H
