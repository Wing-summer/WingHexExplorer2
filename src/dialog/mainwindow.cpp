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

#include "mainwindow.h"

#include <algorithm>
#include <cstring>
#include <initializer_list>
#include <type_traits>
#include <utility>

#include <QAction>
#include <QActionGroup>
#include <QClipboard>
#include <QDesktopServices>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QPainter>
#include <QPicture>
#include <QPointer>
#include <QPushButton>
#include <QRadioButton>
#include <QScopeGuard>
#include <QScrollBar>
#include <QSet>
#include <QStatusBar>
#include <QStringDecoder>
#include <QStyle>
#include <QTextCursor>
#include <QTimer>
#include <QtEndian>

#include "Qt-Advanced-Docking-System/src/DockAreaWidget.h"
#include "Qt-Advanced-Docking-System/src/DockFocusController.h"
#include "Qt-Advanced-Docking-System/src/DockSplitter.h"
#include "Qt-Advanced-Docking-System/src/DockWidgetTab.h"

#include "aboutsoftwaredialog.h"
#include "checksumdialog.h"
#include "class/application/appmanager.h"
#include "class/application/inspectqtloghelper.h"
#include "class/application/logger.h"
#include "class/application/scriptenvironment.h"
#include "class/application/startuptrace.h"
#include "class/application/uiservices.h"
#include "class/application/wingupdater.h"
#include "class/file/recenthistory.h"
#include "class/file/workspacemanager.h"
#include "class/layout/layoutmanager.h"
#include "class/plugin/pluginsystem.h"
#include "class/settings/languagemanager.h"
#include "class/settings/messagecolors.h"
#include "class/settings/settingmanager.h"
#include "class/settings/thememanager.h"
#include "class/util/qkeysequences.h"
#include "control/console/backgroundscriptoutput.h"
#include "control/delegate/binarytextitemdelegate.h"
#include "control/delegate/richtextitemdelegate.h"
#include "control/docking/dockcomponentsfactory.h"
#include "control/searchabletextbrowser.h"
#include "control/toast.h"
#include "define.h"
#include "dialog/layoutdeldialog.h"
#include "dialog/mutisavedialog.h"
#include "dialog/saveresultdialog.h"
#include "encodingdialog.h"
#include "fileinfodialog.h"
#include "finddialog.h"
#include "luau/lsp/luaulanguageserver.h"
#include "luau/luauvariableregistry.h"
#include "luau/runtime/scriptmachine.h"
#include "luau/runtime/scriptmanager.h"
#include "metadialog.h"
#include "metaheaderdialog.h"
#include "settings/diffsettingdialog.h"
#include "settings/editorsettingdialog.h"
#include "settings/generalsettingdialog.h"
#include "settings/lspsettingdialog.h"
#include "settings/othersettingsdialog.h"
#include "settings/pluginsettingdialog.h"
#include "settings/qeditconfig.h"
#include "settings/scriptsettingdialog.h"
#include "updateavailabledialog.h"
#include "utilities.h"

constexpr auto EMPTY_FUNC = [] {};

namespace {
constexpr qsizetype NumberTableReadLimit = 32;

struct TableColumnShare {
    int weight;
    int minimumCharacters;
};

void configureTableColumns(QTableViewExt *view,
                           std::initializer_list<TableColumnShare> columns) {
    int column = 0;
    for (const auto &share : columns) {
        QTableViewExt::ColumnWidthPolicy policy;
        policy.source = QTableViewExt::WidthSource::Weight;
        policy.update = QTableViewExt::WidthUpdate::Continuous;
        policy.weight = share.weight;
        policy.minimumPixels =
            view->fontMetrics().horizontalAdvance(QChar('0')) *
                share.minimumCharacters +
            16;
        view->setColumnWidthPolicy(column++, policy);
    }
}

template <typename Unsigned>
Unsigned updateIntegerPreview(NumShowModel &model, const QByteArray &bytes,
                              bool littleEndian, bool hexadecimal,
                              NumShowModel::NumTableIndex unsignedIndex,
                              NumShowModel::NumTableIndex signedIndex) {
    QString unsignedText;
    QString signedText;
    Unsigned number = 0;
    if (bytes.size() >= qsizetype(sizeof(number))) {
        number = littleEndian ? qFromLittleEndian<Unsigned>(bytes.constData())
                              : qFromBigEndian<Unsigned>(bytes.constData());
        std::make_signed_t<Unsigned> signedNumber;
        std::memcpy(&signedNumber, &number, sizeof(number));
        unsignedText = hexadecimal ? QStringLiteral("0x%1").arg(
                                         QString::number(number, 16).toUpper())
                                   : QString::number(number);
        signedText = QString::number(signedNumber);
    }
    model.setNumData(unsignedIndex, unsignedText);
    model.setNumData(signedIndex, signedText);
    return number;
}

template <typename Float, typename Unsigned>
void updateFloatPreview(NumShowModel &model, qsizetype size, Unsigned bits,
                        NumShowModel::NumTableIndex index) {
    static_assert(sizeof(Float) == sizeof(bits));
    QString text;
    if (size >= qsizetype(sizeof(bits))) {
        Float number;
        std::memcpy(&number, &bits, sizeof(number));
        text = qIsNaN(number) ? QStringLiteral("NAN") : QString::number(number);
    }
    model.setNumData(index, text);
}
} // namespace

MainWindow::MainWindow(SplashDialog *splashDialog) {
    m_scriptEnvironment = std::make_unique<ScriptEnvironment>();
    QPointer<SplashDialog> splash(splashDialog);
    StartupTrace::PhaseTimer startupPhases;
    this->setUpdatesEnabled(false);
    this->setMinimumSize(900, 800);

    if (splash) {
        splash->setInfoText(tr("Initializing interface"));
    }

    m_editStateWidgets.reserve(52);
    m_curConnections.reserve(36);

    // build up UI
    m_recentMenu = new QMenu(this); // used in buildUpRibbonBar
    buildUpRibbonBar();
    startupPhases.checkpoint("mainwindow.ribbon");

    auto cw = new QWidget(this);
    cw->setSizePolicy(
        QSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding));
    auto layout = new QVBoxLayout(cw);
    layout->setContentsMargins(1, 0, 1, 0);
    layout->setSpacing(0);
    layout->addWidget(q_check_ptr(m_ribbon));

    if (splash) {
        splash->setInfoText(tr("Initializing docking"));
    }
    buildUpDockSystem(cw);
    startupPhases.checkpoint("mainwindow.docks");

    layout->addWidget(m_dock, 1);

    m_status = new QStatusBar(this);

    // init statusbar
    {
        m_editArea = new QLabel(this);
        auto font = m_editArea->font();
        auto fm = QFontMetrics(font);
        m_editArea->setAlignment(Qt::AlignCenter);
        // STR or HEX
        m_editArea->setFixedWidth(fm.horizontalAdvance('A') * 4);
        m_editArea->installEventFilter(this);
        m_status->addWidget(m_editArea);

        auto separator = new QFrame(m_status);
        separator->setFrameShape(QFrame::VLine);
        separator->setFrameShadow(QFrame::Sunken);
        m_status->addWidget(separator);

        m_lblloc = new QLabel(QStringLiteral("(0,0)"), this);
        auto l = new QLabel(tr("Position"), this);
        m_status->addWidget(l);
        m_status->addWidget(m_lblloc);
        m_lblloc->installEventFilter(this);

        separator = new QFrame(m_status);
        separator->setFrameShape(QFrame::VLine);
        separator->setFrameShadow(QFrame::Sunken);
        m_status->addWidget(separator);

        l = new QLabel(tr("Selection"), this);
        m_lblsellen = new QLabel(QStringLiteral("0 - 0x0"), this);
        m_status->addWidget(l);
        m_status->addWidget(m_lblsellen);

        m_statusLabel = new QLabel(m_status);
        m_statusLabel->setObjectName(QStringLiteral("main.operationStatus"));
        m_statusLabel->setTextFormat(Qt::PlainText);
        m_status->addPermanentWidget(m_statusLabel);

        separator = new QFrame(m_status);
        separator->setFrameShape(QFrame::VLine);
        separator->setFrameShadow(QFrame::Sunken);
        m_status->addPermanentWidget(separator);

        auto disableStyle =
            QStringLiteral("border:none;background:transparent;");

        m_sSaved = new QToolButton(this);
        m_sSaved->setFocusPolicy(Qt::NoFocus);
        m_sSaved->setStyleSheet(disableStyle);
        m_sSaved->setToolTip(tr("Saved"));
        m_sSaved->setIcon(m_infoSaved);
        m_sSaved->setToolButtonStyle(Qt::ToolButtonIconOnly);
        m_status->addPermanentWidget(m_sSaved);
        m_editStateWidgets << m_sSaved;

        m_sReadWrite = new QToolButton(this);
        m_sReadWrite->setFocusPolicy(Qt::NoFocus);
        m_sReadWrite->setStyleSheet(disableStyle);
        m_sReadWrite->setToolTip(tr("Access mode"));
        m_sReadWrite->setIcon(m_infoWriteable);
        m_sReadWrite->setToolButtonStyle(Qt::ToolButtonIconOnly);
        m_status->addPermanentWidget(m_sReadWrite);
        m_editStateWidgets << m_sReadWrite;

        m_sLocked = new QToolButton(this);
        m_sLocked->setCursor(Qt::PointingHandCursor);
        m_sLocked->setFocusPolicy(Qt::NoFocus);
        m_sLocked->setStyleSheet(disableStyle);
        m_sLocked->setToolTip(tr("Editing lock"));
        m_sLocked->setIcon(m_infoUnLock);
        m_sLocked->setToolButtonStyle(Qt::ToolButtonIconOnly);
        m_sLocked->installEventFilter(this);
        m_status->addPermanentWidget(m_sLocked);
        m_editStateWidgets << m_sLocked;

        m_sCanOver = new QToolButton(this);
        m_sCanOver->setCursor(Qt::PointingHandCursor);
        m_sCanOver->setFocusPolicy(Qt::NoFocus);
        m_sCanOver->setStyleSheet(disableStyle);
        m_sCanOver->setToolTip(tr("File resizing"));
        m_sCanOver->setIcon(m_infoCannotOver);
        m_sCanOver->setToolButtonStyle(Qt::ToolButtonIconOnly);
        m_sCanOver->installEventFilter(this);
        m_status->addPermanentWidget(m_sCanOver);
        m_editStateWidgets << m_sCanOver;
    }

    layout->addWidget(m_status);

    setCentralWidget(cw);
    startupPhases.checkpoint("mainwindow.status_and_content");

    m_toolBtneditors[ToolButtonIndex::EDITOR_VIEWS]->setEnabled(false);

    auto &theme = ThemeManager::instance();

    // ok, preparing for starting...
    this->setWindowIcon(
        Utilities::isRoot()
            ? theme.standardIcon(ThemeManager::StandardIcon::ApplicationRoot)
            : theme.standardIcon(ThemeManager::StandardIcon::Application));

    auto &set = SettingManager::instance();

    // launch logging system
    if (splash) {
        splash->setInfoText(tr("Starting logging"));
    }
    auto &log = Logger::instance();
    log.setLogLevel(Logger::Level(set.logLevel()));
    connect(
        &log, &Logger::sigOnLogMessage, m_logbrowser,
        [browser = m_logbrowser](const QString &message, Logger::Level level) {
            using Role = MessageColors::Role;
            QTextCharFormat format;
            if (level <= Logger::q1ERROR) {
                format = MessageColors::format(Role::Error);
            } else if (level == Logger::q2WARN) {
                format = MessageColors::format(Role::Warning);
            } else if (level == Logger::q3INFO) {
                format = MessageColors::format(Role::Information);
            }
            auto *scroll = browser->verticalScrollBar();
            const bool follow = scroll->value() == scroll->maximum();
            QTextCursor cursor(browser->document());
            cursor.movePosition(QTextCursor::End);
            if (!browser->document()->isEmpty()) {
                cursor.insertBlock();
            }
            cursor.insertText(message, format);
            if (follow) {
                scroll->setValue(scroll->maximum());
            }
        });
    connect(&theme, &ThemeManager::sigOnThemeChanged, m_logbrowser,
            [browser = m_logbrowser]() {
                MessageColors::updateDocument(browser->document());
            });

    // check config writable
    set.checkWriteableAndWarn();

    // launch plugin system
    if (splash) {
        splash->setInfoText(tr("Initializing plugins"));
    }
    auto &plg = PluginSystem::instance();
    connect(&plg, &PluginSystem::sigOnPluginLoading, this,
            [=](const QString &plgName) {
                // Plugin init may inspect or extend the application QSS.
                // Finish the initial batch before handing control to it.
                if (splash) {
                    splash->prepareForBlockingPhase();
                }
                ThemeManager::instance().setStyleSheetDeferred(false);
                if (splash) {
                    splash->setInfoText(tr("Loading plugin %1").arg(plgName));
                }
            });

    m_scriptEnvironment->loadPlugins(this);
    startupPhases.checkpoint("mainwindow.plugins");

    // recent file manager init
    if (splash) {
        splash->setInfoText(tr("Initializing recent files"));
    }

    m_recentmanager = RecentHistory::createHexHistory(m_recentMenu, this);
    connect(m_recentmanager, &RecentFileManager::sigOnRecentFileTriggered, this,
            [this](const RecentFileManager::RecentInfo &rinfo) {
                auto status = showStatus(tr("Opening..."));
                EditorView *editor = nullptr;
                ErrFile ret;
                const auto &url = rinfo.url;

                if (url.isLocalFile()) {
                    auto fileName = rinfo.url.toLocalFile();
                    if (rinfo.isWorkSpace) {
                        ret = openWorkSpace(fileName, &editor);
                    } else {
                        ret = openFile(fileName, &editor);
                    }
                } else {
                    // plugin extension
                    auto ext = url.authority();
                    auto file = url.path();
                    if (file.front() == '/') {
                        file.removeFirst();
                    }
                    ret = openExtFile(ext, file, &editor);
                }
                status.finish();

                if (ret == ErrFile::AlreadyOpened) {
                    editor->raise();
                }
                if (reportErrFileError(ret, {}, {}, {})) {
                    if (ret != ErrFile::AlreadyOpened) {
                        Q_ASSERT(editor);
                        editor->setTabToolTip(
                            RecentHistory::getDisplayTooltip(rinfo, false));
                        editor->setStringEncoding(QStringConverter::Encoding(
                            qBound(0u, rinfo.lastUseEncoding,
                                   uint(QStringConverter::LastEncoding) - 1)));
                        editor->scrollHexView(rinfo.scroll);
                        editor->switchView(rinfo.view);
                        editor->setCursorPos(
                            {rinfo.cursorRow, rinfo.cursorCol});
                        editor->setHexLineWidth(rinfo.lineWidth);
                        editor->hexEditor()->ensureCurrentLineVisible();
                    }
                }
            });
    m_recentmanager->apply(SettingManager::instance().recentHexFiles());
    startupPhases.checkpoint("mainwindow.recent_files");

    // Don't setup it too early, because the plugin can register script
    // functions. Code completions of them will be not worked out.
    if (set.scriptEnabled()) {
        auto &sm = ScriptMachine::instance();
        auto smr = ScriptEnvironment::initializeMachine();
        if (smr) {
            connect(&LuauLanguageServer::instance(),
                    &LuauLanguageServer::sigOnPluginDefinitionLoadFailed, this,
                    &MainWindow::showPluginDefinitionWarning);
            smr = ScriptEnvironment::finishRegistration();
        }
        if (smr) {
            // register the callback for output error message
            // when configuring error
            ScriptMachine::RegCallBacks callbacks;
            callbacks.getInputFn = [this]() -> QString {
                return m_scriptConsole->getInput();
            };
            callbacks.clearFn = [this]() { m_scriptConsole->clearConsole(); };
            callbacks.printMsgFn =
                [this](const ScriptMachine::MessageInfo &message) {
                    m_scriptConsole->onOutput(message);
                };
            sm.registerCallBack(ScriptMachine::Interactive, callbacks);

            m_scriptConsole->setMode(QConsoleWidget::Output);
            ScriptMachine::RegCallBacks backgroundCallbacks;
            const QPointer<BackgroundScriptOutput> output(m_bgScriptOutput);
            sm.setBackgroundInputHandler([output](quint64 taskId) {
                return output ? output->requestInput(taskId) : QString();
            });
            backgroundCallbacks.printMsgFn =
                [output](const ScriptMachine::MessageInfo &message) {
                    if (output) {
                        output->appendOutput(message);
                    }
                };
            sm.registerCallBack(ScriptMachine::Background, backgroundCallbacks);

            if (splash) {
                splash->setInfoText(tr("Initializing script console"));
            }

            m_scriptConsole->init();
            if (splash) {
                splash->setInfoText(tr("Initializing script manager"));
            }

            if (splash) {
                splash->setInfoText(tr("Initializing script service"));
            }

            m_scriptConsole->initOutput();
            m_scriptConsole->setMode(QConsoleWidget::Input);

            m_scriptConsole->enableLSP();

            // attach REPL env to display
            auto *model = m_scriptObjView->dataModel();
            model->setRoot(&m_scriptObjReg,
                           LuauVariableRegistry::getGlobalScope(
                               ScriptMachine::instance().contextState(
                                   ScriptMachine::Interactive)));
        } else {
            QMessageBox::critical(nullptr, qAppName(),
                                  tr("The script engine failed to start and "
                                     "will be automatically disabled."));
            set.setScriptEnabled(false);
            throw CrashCode::ScriptInitFailed;
        }
    }

    startupPhases.checkpoint("mainwindow.scripting");

    // connect settings signals
    connect(&set, &SettingManager::sigOnEditorFontSizeChanged, this,
            [this](int v) {
                const auto &views = EditorView::instances();
                for (const auto &p : views) {
                    p->setFontSize(qreal(v));
                }
            });
    connect(&set, &SettingManager::sigOnHexCursorSync, this, [this](bool b) {
        const auto &views = EditorView::instances();
        for (const auto &p : views) {
            p->hexEditor()->setCursorSync(b);
        }
    });
    connect(&set, &SettingManager::sigOnCopyLimitChanged, this, [this](int v) {
        const auto &views = EditorView::instances();
        for (const auto &p : views) {
            p->setCopyLimit(v);
        }
    });
    connect(&set, &SettingManager::sigOnDecodeStrLimitChanged, this,
            [this] { updateStringDec(); });

    // we start to installing plugin widgets
    if (splash) {
        splash->setInfoText(tr("Initializing plugin widgets"));
    }
    installPluginEditorWidgets();
    auto plgview = m_toolBtneditors[PLUGIN_VIEWS];
    plgview->setEnabled(!plgview->menu()->isEmpty());

    finishBuildDockSystem();
    startupPhases.checkpoint("mainwindow.plugin_widgets_and_dock_finalization");

    // load saved docking layout
    if (splash) {
        splash->setInfoText(tr("Restoring layout"));
    }

    m_defaultLayout = m_dock->saveState();

    m_leftViewArea = nullptr;
    m_rightViewArea = nullptr;
    m_topViewArea = nullptr;
    m_bottomViewArea = nullptr;
    m_dock->restoreState(set.dockLayout());
    startupPhases.checkpoint("mainwindow.restore_layout");

    m_lastusedpath = set.lastUsedPath();

    if (splash) {
        splash->setInfoText(tr("Finishing startup"));
    }

    registerGlobalSwitchViewLoop();

    // update status
    updateEditModeEnabled();
    qApp->installEventFilter(this);

    this->setUpdatesEnabled(true);

    if (splash) {
        splash->setInfoText(tr("Startup complete"));
    }
    startupPhases.checkpoint("mainwindow.finish");
    m_initializing = false;
}

MainWindow::~MainWindow() {
    delete m_scriptDialog;
    m_scriptDialog = nullptr;
    if (m_scriptObjView) {
        m_scriptObjView->dataModel()->resetRoot();
    }
    m_scriptObjReg.clear();
    // Plugins may still call host APIs while unloading. Keep the window's
    // members alive until the VM and plugins have both been released.
    m_numberTableRows.clear();
    m_scriptEnvironment->shutdown();
    qDeleteAll(m_hexContextMenu);
    Logger::instance().disconnect();
}

void MainWindow::buildUpRibbonBar() {
    m_ribbon = new Ribbon(this);

    loadCacheIcon();
    connect(&ThemeManager::instance(), &ThemeManager::sigOnThemeChanged, this,
            &MainWindow::loadCacheIcon);
    m_toolBtneditors.resize(TOOL_BUTTON_IDX_MAX, nullptr);

    using RibbonCatagories = WingHex::WingRibbonCatagories;

    m_ribbonMaps[RibbonCatagories::FILE] =
        buildFilePage(m_ribbon->addTab(tr("File")));
    m_ribbonMaps[RibbonCatagories::EDIT] =
        buildEditPage(m_ribbon->addTab(tr("Edit")));
    m_ribbonMaps[RibbonCatagories::VIEW] =
        buildViewPage(m_ribbon->addTab(tr("View")));

    auto &set = SettingManager::instance();
    if (set.scriptEnabled()) {
        m_ribbonMaps[RibbonCatagories::SCRIPT] =
            buildScriptPage(m_ribbon->addTab(tr("Script")));
    }

    if (set.pluginSystemEnabled()) {
        m_ribbonMaps[RibbonCatagories::PLUGIN] =
            buildPluginPage(m_ribbon->addTab(tr("Plugin")));
    }

    m_ribbonMaps[RibbonCatagories::SETTING] =
        buildSettingPage(m_ribbon->addTab(tr("Settings")));
    m_ribbonMaps[RibbonCatagories::ABOUT] =
        buildAboutPage(m_ribbon->addTab(tr("About")));

    connect(m_ribbon, &Ribbon::sigOnDragDropFiles, this,
            &MainWindow::openFiles);

    if (set.checkUpdate()) {
        checkForUpdates(false);
    }
}

void MainWindow::buildUpDockSystem(QWidget *container) {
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

    ads::CDockComponentsFactory::setFactory(new DockComponentsFactory);

    m_dock = new CDockManager;
    m_dock->setParent(this);
    connect(m_dock, &CDockManager::focusedDockWidgetChanged, this,
            [this](CDockWidget *old, CDockWidget *now) {
                Q_UNUSED(old);
                auto editview = qobject_cast<EditorView *>(now);
                swapEditor(m_curEditor, editview);
                updateEditModeEnabled();
            });
    connect(m_dock, &CDockManager::stateRestored, this, [this]() {
        // no allowing floating widgets
        QList<CDockWidget *> dws;
        const auto map = m_dock->dockWidgetsMap();
        for (const auto &dw : map) {
            if (dw->dockAreaWidget() == nullptr) {
                dws.append(dw);
            }
        }

        if (dws.isEmpty()) {
            return;
        }

        auto replaceDW = [this](CDockWidget *dw,
                                CDockAreaWidget *darea) -> CDockAreaWidget * {
            m_dock->blockSignals(true);
            m_dock->removeDockWidget(dw);

            auto area =
                m_dock->addDockWidget(ads::BottomDockWidgetArea, dw, darea);
            m_dock->blockSignals(false);
            dw->toggleView(false);
            return area;
        };

        auto darea = m_dock->centralWidget()->dockAreaWidget();
        auto dw = dws.takeFirst();
        darea = replaceDW(dw, darea);
        for (const auto &dw : dws) {
            replaceDW(dw, darea);
        }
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
    auto editorViewArea = m_dock->setCentralWidget(centralDockWidget);

    // build up basic docking widgets
    auto bottomLeftArea =
        buildUpFindResultDock(m_dock, ads::BottomDockWidgetArea);
    bottomLeftArea = buildUpHashResultDock(m_dock, ads::CenterDockWidgetArea,
                                           bottomLeftArea);
    bottomLeftArea =
        buildUpUndoStackDock(m_dock, ads::CenterDockWidgetArea, bottomLeftArea);
    buildUpLogDock(m_dock, ads::CenterDockWidgetArea, bottomLeftArea);

    auto splitter =
        ads::internal::findParent<ads::CDockSplitter *>(editorViewArea);
    if (splitter) {
        constexpr auto bottomHeight = 300;
        splitter->setSizes({height() - bottomHeight, bottomHeight});
    }

    auto rightArea =
        buildUpNumberShowDock(m_dock, ads::RightDockWidgetArea, editorViewArea);

    splitter = ads::internal::findParent<ads::CDockSplitter *>(editorViewArea);
    if (splitter) {
        constexpr auto rightHeight = 450;
        splitter->setSizes({width() - rightHeight, rightHeight});
    }

    m_rightViewArea = rightArea;

    buildUpHexBookMarkDock(m_dock, ads::CenterDockWidgetArea, rightArea);
    buildUpHexMetaDataDock(m_dock, ads::CenterDockWidgetArea, rightArea);
    buildUpDecodingStrShowDock(m_dock, ads::CenterDockWidgetArea, rightArea);

    if (SettingManager::instance().scriptEnabled()) {
        ads::CDockAreaWidget *bottomRightArea;
        bottomRightArea = buildUpScriptConsoleDock(
            m_dock, ads::RightDockWidgetArea, bottomLeftArea);
        bottomRightArea = buildUpScriptBgOutputDock(
            m_dock, ads::CenterDockWidgetArea, bottomRightArea);
        buildUpScriptObjDock(m_dock, ads::CenterDockWidgetArea,
                             bottomRightArea);
        m_bottomViewArea = bottomRightArea;
    }
}

void MainWindow::updateDeviceMenu() {
    auto *menu = m_toolBtneditors[ToolButtonIndex::OPEN_EXT]->menu();
    const auto actions = menu->actions();
    const bool hasDevice = std::any_of(
        actions.cbegin(), actions.cend(), [this](const auto *action) {
            return action != m_noDeviceAction && action->isVisible();
        });
    m_noDeviceAction->setVisible(!hasDevice);
}

void MainWindow::finishBuildDockSystem() {
    // set the first tab visible
    const auto areas = m_dock->openedDockAreas();
    for (const auto &item : areas) {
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

ads::CDockAreaWidget *MainWindow::buildUpLogDock(ads::CDockManager *dock,
                                                 ads::DockWidgetArea area,
                                                 ads::CDockAreaWidget *areaw) {
    m_logbrowser = new QTextBrowser(this);
    m_logbrowser->setFocusPolicy(Qt::StrongFocus);
    m_logbrowser->setOpenExternalLinks(true);
    m_logbrowser->setUndoRedoEnabled(false);

    auto &theme = ThemeManager::instance();
    auto a = newAction(
        theme.standardIcon(ThemeManager::StandardIcon::Copy), tr("Copy"),
        [this]() { m_logbrowser->copy(); }, QKeySequence::Copy);
    a->setShortcutContext(Qt::WidgetShortcut);
    m_logbrowser->addAction(a);

    a = new QAction(this);
    a->setSeparator(true);
    m_logbrowser->addAction(a);

    m_logbrowser->addAction(
        newAction(theme.standardIcon(ThemeManager::StandardIcon::Log),
                  tr("Export logs"), &MainWindow::on_exportlog));
    m_logbrowser->addAction(
        newAction(theme.standardIcon(ThemeManager::StandardIcon::ClearHistory),
                  tr("Clear logs"), &MainWindow::on_clslog));

    m_logbrowser->setContextMenuPolicy(Qt::ActionsContextMenu);

    auto dw =
        buildDockWidget(dock, QStringLiteral("Log"), tr("Log"), m_logbrowser);
    return dock->addDockWidget(area, dw, areaw);
}

ads::CDockAreaWidget *
MainWindow::buildUpFindResultDock(ads::CDockManager *dock,
                                  ads::DockWidgetArea area,
                                  ads::CDockAreaWidget *areaw) {
    m_findResultModel = new FindResultModel(this);
    m_findresult = new QTableViewExt(this);

    Utilities::applyTableViewProperty(m_findresult);
    static auto se = [this]() {
        if (m_findResultModel->isValid()) {
            m_find->setWindowTitle(
                tr("Search results") + QStringLiteral(" (") +
                Utilities::stringEncodingName(m_findResultModel->encoding()) +
                QStringLiteral(")"));
        } else {
            m_find->setWindowTitle(tr("Search results"));
        }
    };

    auto menu = new QMenu(tr("Encoding"), m_findresult);
    menu->setIcon(ThemeManager::instance().standardIcon(
        ThemeManager::StandardIcon::Encoding));
    auto aGroup = new QActionGroup(menu);
    aGroup->setParent(menu);

    m_findEncoding.resize(QStringConverter::Encoding::LastEncoding);
    for (auto e = 0; e < QStringConverter::Encoding::LastEncoding; ++e) {
        auto l = QStringConverter::Encoding(e);
        auto a = newCheckableAction(menu, Utilities::stringEncodingName(l),
                                    [this, l]() {
                                        m_findResultModel->setEncoding(l);
                                        se();
                                    });
        a->setActionGroup(aGroup);
        menu->addAction(a);
        m_findEncoding[l] = a;
    }

    connect(
        m_findResultModel, &FindResultModel::modelReset, menu, [this, menu]() {
            auto r = m_findResultModel->isValid();
            menu->setEnabled(r);
            if (r) {
                m_findEncoding[m_findResultModel->encoding()]->setChecked(true);
            }
            se();
        });

    auto em = new QAction(tr("Decoded text"), this);
    em->setCheckable(true);
    auto fsds = SettingManager::instance().findStrDecShow();
    em->setChecked(fsds);
    connect(em, &QAction::toggled, this, [this](bool b) {
        m_findresult->horizontalHeader()->setSectionHidden(4, !b);
        SettingManager::instance().setFindStrDecShow(b);
    });

    m_findresult->addAction(em);
    m_findresult->addAction(menu->menuAction());
    menu->setEnabled(false);
    m_findresult->setContextCopyAction(
        newAction(ThemeManager::StandardIcon::Copy, tr("Copy"), [this]() {
            auto idx = m_findresult->currentIndex();
            if (idx.isValid()) {
                auto content = m_findResultModel->copyContent(
                    m_findresult->mapToSource(idx));
                qApp->clipboard()->setText(content);
                Toast::toast(this,
                             ThemeManager::instance().standardPixmap(
                                 ThemeManager::StandardIcon::Copy),
                             tr("Copy to clipboard"));
            }
        }));
    m_findresult->addAction(newAction(ThemeManager::StandardIcon::Export,
                                      tr("Export search results"),
                                      &MainWindow::on_exportfindresult));
    m_findresult->addAction(newAction(ThemeManager::StandardIcon::Delete,
                                      tr("Clear search history"),
                                      &MainWindow::on_clearfindresult));

    m_findresult->setItemDelegate(new RichTextItemDelegate(m_findresult));

    m_findresult->setSearchEnabled(true);
    m_findresult->setAsyncSortingEnabled(true);
    m_findresult->setColumnSortable(3, false);
    m_findresult->setColumnSortable(4, false);
    m_findresult->setColumnSortRole(5, FindResultModel::SortValueRole);
    m_findresult->setColumnSortRole(2, FindResultModel::SortValueRole);
    m_findresult->setColumnSearchRole(3, FindResultModel::PlainTextRole);
    m_findresult->setColumnSearchRole(4, FindResultModel::PlainTextRole);
    m_findresult->setModel(m_findResultModel);
    m_findresult->horizontalHeader()->setSectionHidden(4, !fsds);

    connect(m_findresult, &QTableView::doubleClicked, this,
            [this](const QModelIndex &index) {
                auto editor = currentEditor();
                auto e = editor->hexEditor();
                const auto &fm = editor->findResult();
                const auto row = m_findresult->mapToSource(index).row();
                if (row < 0 || row >= fm.results.size()) {
                    return;
                }
                const auto &match = fm.results.at(row);
                auto cursor = e->cursor();
                cursor->moveTo(match.offset);
                cursor->select(match.length);
            });

    QTableViewExt::ColumnWidthPolicy contentWidth;
    const qreal numericLimits[] = {0.12, 0.10, 0.22};
    for (int column = 0; column < 3; ++column) {
        contentWidth.maximumRatio = numericLimits[column];
        m_findresult->setColumnWidthPolicy(column, contentWidth);
    }
    QTableViewExt::ColumnWidthPolicy sharedWidth;
    sharedWidth.source = QTableViewExt::WidthSource::Weight;
    sharedWidth.update = QTableViewExt::WidthUpdate::Continuous;
    m_findresult->setColumnWidthPolicy(3, sharedWidth);
    m_findresult->setColumnWidthPolicy(4, sharedWidth);
    auto dw = buildDockWidget(dock, QStringLiteral("FindResult"),
                              tr("Search results") + QStringLiteral(" (ASCII)"),
                              m_findresult);
    m_find = dw;
    connect(m_findresult, &QTableViewExt::sigOnModelChanged, this, se);

    return dock->addDockWidget(area, dw, areaw);
}

ads::CDockAreaWidget *
MainWindow::buildUpNumberShowDock(ads::CDockManager *dock,
                                  ads::DockWidgetArea area,
                                  ads::CDockAreaWidget *areaw) {
    m_numsitem = new NumShowModel(this);

    m_numshowtable = new QTableViewExt(this);
    Utilities::applyTableViewProperty(m_numshowtable);

    m_numshowtable->setSearchEnabled(true);
    m_numshowtable->setModel(m_numsitem);
    m_numshowtable->setItemDelegate(new BinaryTextItemDelegate(m_numshowtable));
    configureTableColumns(m_numshowtable, {{1, 16}});

    auto a = new QAction(this);
    a->setText(tr("Copy"));
    a->setIcon(ThemeManager::instance().standardIcon(
        ThemeManager::StandardIcon::Copy));
    connect(a, &QAction::triggered, this, [this] {
        const auto current = m_numshowtable->currentIndex();
        if (!current.isValid()) {
            return;
        }
        qApp->clipboard()->setText(m_numsitem->numData(current.row()));
        Toast::toast(this,
                     ThemeManager::instance().standardPixmap(
                         ThemeManager::StandardIcon::Copy),
                     tr("Copy to clipboard"));
    });
    m_numshowtable->setContextCopyAction(a);

    connect(m_numshowtable->selectionModel(),
            &QItemSelectionModel::currentRowChanged, a,
            [=](const QModelIndex &current, const QModelIndex &) {
                a->setEnabled(current.isValid());
            });

    a = new QAction(this);
    a->setSeparator(true);
    m_numshowtable->addAction(a);

    auto actionGroup = new QActionGroup(this);
    actionGroup->setExclusive(true);

    auto le = Utilities::checkIsLittleEndian();
    auto aLittleEndian = new QAction(actionGroup);
    aLittleEndian->setText(tr("Little-endian"));
    aLittleEndian->setCheckable(true);
    aLittleEndian->setChecked(le);
    connect(aLittleEndian, &QAction::triggered, this, [this] {
        m_islittle = true;
        updateNumberTable(true);
    });
    m_numshowtable->addAction(aLittleEndian);

    auto aBigEndian = new QAction(actionGroup);
    aBigEndian->setText(tr("Big-endian"));
    aBigEndian->setCheckable(true);
    aBigEndian->setChecked(!le);
    connect(aBigEndian, &QAction::triggered, this, [this] {
        m_islittle = false;
        updateNumberTable(true);
    });
    m_numshowtable->addAction(aBigEndian);

    a = new QAction(this);
    a->setSeparator(true);
    m_numshowtable->addAction(a);

    auto aUnsignedHex = new QAction(this);
    aUnsignedHex->setText(tr("Unsigned hexadecimal"));
    aUnsignedHex->setCheckable(true);
    aUnsignedHex->setChecked(false);
    connect(aUnsignedHex, &QAction::toggled, this, [this](bool b) {
        m_unsignedHex = b;
        updateNumberTable(true);
    });
    m_numshowtable->addAction(aUnsignedHex);

    auto dw = buildDockWidget(dock, QStringLiteral("Number"), tr("Number"),
                              m_numshowtable);
    m_numshowtable->installEventFilter(this);
    return dock->addDockWidget(area, dw, areaw);
}

ads::CDockAreaWidget *
MainWindow::buildUpHashResultDock(ads::CDockManager *dock,
                                  ads::DockWidgetArea area,
                                  ads::CDockAreaWidget *areaw) {
    m_hash = new QTableViewExt(this);
    Utilities::applyTableViewProperty(m_hash);

    m_hashModel = new CheckSumModel(this);
    m_hash->setSearchEnabled(true);
    m_hash->setModel(m_hashModel);
    configureTableColumns(m_hash, {{1, 24}});

    auto a = newAction(
        ThemeManager::instance().standardIcon(ThemeManager::StandardIcon::Copy),
        tr("Copy"), [this] {
            auto r = m_hash->currentIndex();
            if (!r.isValid()) {
                return;
            }
            qApp->clipboard()->setText(m_hashModel->checkSumData(
                CryptographicHash::Algorithm(r.row())));
            Toast::toast(this,
                         ThemeManager::instance().standardPixmap(
                             ThemeManager::StandardIcon::Copy),
                         tr("Copy to clipboard"));
        });
    m_hash->setContextCopyAction(a);
    a = newAction(ThemeManager::StandardIcon::Delete, tr("Clear"), [this]() {
        auto cur = currentEditor();
        if (cur) {
            auto &cs = cur->checkSumResult();
            for (auto &d : cs) {
                d.clear();
            }
            cur->resetCheckSumVisible();
        }

        m_hashModel->clearData();
        auto header = m_hash->verticalHeader();
        auto total = int(CryptographicHash::Algorithm::NumAlgorithms);
        for (int i = 0; i < total; ++i) {
            header->showSection(i);
        }
    });
    m_hash->addAction(a);
    connect(m_hash->selectionModel(), &QItemSelectionModel::currentRowChanged,
            a, [=](const QModelIndex &current, const QModelIndex &) {
                a->setEnabled(current.isValid());
            });

    auto dw = buildDockWidget(dock, QStringLiteral("CheckSum"), tr("Checksum"),
                              m_hash);
    m_hashtable = dw;
    return dock->addDockWidget(area, dw, areaw);
}

ads::CDockAreaWidget *
MainWindow::buildUpHexBookMarkDock(ads::CDockManager *dock,
                                   ads::DockWidgetArea area,
                                   ads::CDockAreaWidget *areaw) {
    m_bookMarkModel = new BookMarksModel(nullptr);
    m_bookMark = new QTableViewExt(this);
    Utilities::applyTableViewProperty(m_bookMark);
    m_bookMark->setSelectionMode(QTableViewExt::ExtendedSelection);
    m_bookMark->setSearchEnabled(true);
    m_bookMark->setAsyncSortingEnabled(true);
    m_bookMark->setModel(m_bookMarkModel);
    configureTableColumns(m_bookMark, {{1, 10}, {3, 16}});

    connect(m_bookMark, &QTableView::doubleClicked, this,
            [this](const QModelIndex &index) {
                auto hexeditor = currentHexView();
                if (hexeditor == nullptr) {
                    return;
                }
                hexeditor->renderer()->enableCursor(true);
                QAbstractItemModel *model = m_bookMarkModel;
                auto offIndex =
                    model->index(m_bookMark->mapToSource(index).row(), 0);
                auto offset = model->data(offIndex).value<qsizetype>();
                hexeditor->cursor()->moveTo(offset);
            });

    m_bookMark->addAction(
        newAction(ThemeManager::StandardIcon::Export, tr("Export results"),
                  [this]() { saveTableContent(m_bookMarkModel); }));

    auto &theme = ThemeManager::instance();
    auto sep = new QAction(m_bookMark);
    sep->setSeparator(true);
    m_bookMark->addAction(sep);

    m_aDelBookMark = new QAction(
        theme.standardIcon(ThemeManager::StandardIcon::DeleteBookmark),
        tr("Delete bookmark"), m_bookMark);
    connect(m_aDelBookMark, &QAction::triggered, this, [this] {
        auto hexeditor = currentHexView();
        if (hexeditor == nullptr) {
            return;
        }
        const auto s = m_bookMark->selectionModel()->selectedRows();
        auto doc = hexeditor->document();

        auto model = m_bookMark->model();

        QList<qsizetype> pos;
        for (const auto &item : s) {
            auto offIndex = model->index(item.row(), 0);
            auto offset = model->data(offIndex).value<qsizetype>();
            pos.append(offset);
        }

        m_bookMark->clearSelection();
        doc->RemoveBookMarks(pos);
        Q_EMIT m_bookMark->sourceModel()->layoutChanged();
    });
    m_aDelBookMark->setEnabled(false);
    m_bookMark->addAction(m_aDelBookMark);

    auto a = new QAction(
        theme.standardIcon(ThemeManager::StandardIcon::ClearBookmarks),
        tr("Clear bookmarks"), m_bookMark);
    connect(a, &QAction::triggered, this, &MainWindow::on_bookmarkcls);
    m_bookMark->addAction(a);

    connect(m_bookMark->selectionModel(),
            &QItemSelectionModel::selectionChanged, m_aDelBookMark,
            [this](const QItemSelection &, const QItemSelection &) {
                m_aDelBookMark->setEnabled(
                    m_bookMark->selectionModel()->hasSelection());
            });

    auto dw = buildDockWidget(dock, QStringLiteral("BookMark"), tr("Bookmark"),
                              m_bookMark);
    return dock->addDockWidget(area, dw, areaw);
}

ads::CDockAreaWidget *
MainWindow::buildUpHexMetaDataDock(ads::CDockManager *dock,
                                   ads::DockWidgetArea area,
                                   ads::CDockAreaWidget *areaw) {
    m_metadataModel = new MetaDataModel(nullptr);
    m_metadata = new QTableViewExt(this);
    Utilities::applyTableViewProperty(m_metadata);
    m_metadata->setSelectionMode(QTableViewExt::ExtendedSelection);

    m_metadata->setSearchEnabled(true);
    m_metadata->setAsyncSortingEnabled(true);
    m_metadata->setColumnSortable(2, false);
    m_metadata->setColumnSortable(3, false);
    m_metadata->setColumnSortRole(0, Qt::UserRole);
    m_metadata->setColumnSortRole(1, Qt::UserRole);
    m_metadata->setModel(m_metadataModel);
    configureTableColumns(m_metadata,
                          {{2, 10}, {2, 10}, {1, 9}, {1, 9}, {4, 16}});

    connect(m_metadata, &QTableView::doubleClicked, this,
            [this](const QModelIndex &index) {
                auto hexeditor = currentHexView();
                if (hexeditor == nullptr) {
                    return;
                }
                hexeditor->renderer()->enableCursor(true);

                auto model = m_metadata->model();
                auto offIndex = model->index(index.row(), 0);
                auto offset =
                    model->data(offIndex, Qt::UserRole).value<qsizetype>();
                hexeditor->cursor()->moveTo(offset);
            });

    m_metadata->addAction(newAction(
        ThemeManager::StandardIcon::LineInfo, tr("Custom header"), [this]() {
            QVector<bool> ov(5);
            auto total = 5;
            auto header = m_metadata->horizontalHeader();
            for (qsizetype i = 0; i < total; ++i) {
                ov[i] = header->isSectionHidden(i);
            }
            MetaHeaderDialog d(ov);
            if (d.exec()) {
                auto data = d.getResults();
                for (qsizetype i = 0; i < total; ++i) {
                    header->setSectionHidden(i, data.at(i));
                }
                SettingManager::instance().setMetaHeaderHidden(data);
            }
        }));

    auto sep = new QAction(m_metadata);
    sep->setSeparator(true);
    m_metadata->addAction(sep);

    m_metadata->addAction(
        newAction(ThemeManager::StandardIcon::Export, tr("Export results"),
                  [this]() { saveTableContent(m_metadataModel); }));

    auto &theme = ThemeManager::instance();

    sep = new QAction(m_metadata);
    sep->setSeparator(true);
    m_metadata->addAction(sep);

    m_aDelMetaData = new QAction(
        theme.standardIcon(ThemeManager::StandardIcon::DeleteMetadata),
        tr("Delete annotation"), m_metadata);
    connect(m_aDelMetaData, &QAction::triggered, this, [this] {
        auto hexeditor = currentHexView();
        if (hexeditor == nullptr) {
            return;
        }
        const auto s = m_metadata->selectionModel()->selectedRows();
        auto doc = hexeditor->document();

        const auto &mds = doc->metadata()->getAllMetadata();

        QList<QHexMetadataItem> pmetas;
        for (const auto &item : s) {
            pmetas.push_back(mds.at(m_metadata->mapToSource(item).row()));
        }

        m_metadata->clearSelection();
        hexeditor->document()->metadata()->RemoveMetadatas(pmetas);
        Q_EMIT m_metadata->sourceModel()->layoutChanged();
    });
    m_aDelMetaData->setEnabled(false);
    m_metadata->addAction(m_aDelMetaData);

    auto a = new QAction(
        theme.standardIcon(ThemeManager::StandardIcon::ClearMetadata),
        tr("Clear annotations"), m_metadata);
    connect(a, &QAction::triggered, this, &MainWindow::on_metadatacls);
    m_metadata->addAction(a);

    connect(m_metadata->selectionModel(),
            &QItemSelectionModel::selectionChanged, m_aDelMetaData,
            [this](const QItemSelection &, const QItemSelection &) {
                m_aDelMetaData->setEnabled(
                    m_metadata->selectionModel()->hasSelection());
            });

    auto ovdata = SettingManager::instance().metaHeaderHidden();
    auto header = m_metadata->horizontalHeader();
    for (qsizetype i = 0; i < 5; ++i) {
        header->setSectionHidden(i, ovdata.at(i));
    }

    auto dw = buildDockWidget(dock, QStringLiteral("MetaData"),
                              tr("Annotations"), m_metadata);
    return dock->addDockWidget(area, dw, areaw);
}

ads::CDockAreaWidget *
MainWindow::buildUpDecodingStrShowDock(ads::CDockManager *dock,
                                       ads::DockWidgetArea area,
                                       ads::CDockAreaWidget *areaw) {
    m_txtDecode = new SearchableTextBrowser(this);
    m_txtDecode->setSearchEnabled(true);
    m_txtDecode->setUndoRedoEnabled(false);
    m_txtDecode->setPlaceholderText(tr("Select bytes to decode."));
    auto dw = buildDockWidget(dock, QStringLiteral("DecodeText"),
                              tr("Decoded text"), m_txtDecode);
    connect(m_txtDecode, &QTextBrowser::windowTitleChanged, dw,
            &ads::CDockWidget::setWindowTitle);
    m_txtDecode->installEventFilter(this);
    return dock->addDockWidget(area, dw, areaw);
}

ads::CDockAreaWidget *
MainWindow::buildUpScriptConsoleDock(ads::CDockManager *dock,
                                     ads::DockWidgetArea area,
                                     ads::CDockAreaWidget *areaw) {
    m_scriptConsole = new ScriptingConsole(this);
    m_scriptConsole->setIsTerminal(true);
    connect(m_scriptConsole, &ScriptingConsole::sigOnAbortEvaluation, this,
            [this]() {
                auto &sm = ScriptMachine::instance();
                if (sm.isRunning(ScriptMachine::Interactive)) {
                    sm.abortScript(ScriptMachine::Interactive);
                } else {
                    m_scriptConsole->abortCurrentCode();
                }
            });
    m_scriptConsole->installEventFilter(this);

    auto dw = buildDockWidget(dock, QStringLiteral("ScriptConsole"),
                              tr("Script console"), m_scriptConsole);
    m_console = dw;

    connect(m_scriptConsole, &ScriptingConsole::sigOnConsoleCommand, m_console,
            [this]() {
                if (m_scriptConsole->isVisible()) {
                    return;
                }
                m_console->setIcon(ThemeManager::instance().standardIcon(
                    ThemeManager::StandardIcon::DebugRun));
            });
    connect(m_scriptConsole, &ScriptingConsole::sigOnConsoleScriptRunFinished,
            m_console, [this]() { m_console->setIcon({}); });
    return dock->addDockWidget(area, dw, areaw);
}

ads::CDockAreaWidget *
MainWindow::buildUpScriptBgOutputDock(ads::CDockManager *dock,
                                      ads::DockWidgetArea area,
                                      ads::CDockAreaWidget *areaw) {

    m_bgScriptOutput = new BackgroundScriptOutput(this);
    m_hlAnim = new ConsoleHighlighAnim(m_bgScriptOutput);
    connect(&ScriptMachine::instance(),
            &ScriptMachine::sigOnBackgroundTasksChanged, this,
            &MainWindow::resumeCloseAfterBackgroundStop);
    auto *dw =
        buildDockWidget(dock, QStringLiteral("BgScriptOutput"),
                        tr("Background script output"), m_bgScriptOutput);
    m_hlAnim->setWidget(dw->tabWidget());
    connect(m_bgScriptOutput,
            &BackgroundScriptOutput::sigOnUnreadOutputReceived, this, [this] {
                if (!m_bgScriptOutput->isVisible()) {
                    m_hlAnim->start();
                }
            });
    const QPointer<BackgroundScriptOutput> output(m_bgScriptOutput);
    ScriptManager::instance().setBackgroundRunner(
        [output](const QString &path) {
            if (output) {
                output->runScript(path);
            }
        });
    m_bgScriptOutput->installEventFilter(this);

    return dock->addDockWidget(area, dw, areaw);
}

ads::CDockAreaWidget *
MainWindow::buildUpScriptObjDock(ads::CDockManager *dock,
                                 ads::DockWidgetArea area,
                                 ads::CDockAreaWidget *areaw) {
    m_scriptObjView = new IDBTreeView(this);
    m_scriptObjView->header()->setDefaultSectionSize(200);
    connect(m_scriptConsole, &ScriptingConsole::sigOnConsoleScriptRunFinished,
            m_scriptObjView, &IDBTreeView::refreshData);
    auto dw = buildDockWidget(dock, QStringLiteral("ConsoleObj"),
                              tr("Console script object"), m_scriptObjView);
    return dock->addDockWidget(area, dw, areaw);
}

ads::CDockAreaWidget *
MainWindow::buildUpUndoStackDock(ads::CDockManager *dock,
                                 ads::DockWidgetArea area,
                                 ads::CDockAreaWidget *areaw) {
    m_undoView = new QUndoView(this);
    auto dw = buildDockWidget(dock, QStringLiteral("UndoStack"),
                              tr("Undo stack"), m_undoView);
    return dock->addDockWidget(area, dw, areaw);
}

RibbonTabContent *MainWindow::buildFilePage(RibbonTabContent *tab) {
    updateUI();
    auto shortcuts = QKeySequences::instance();
    {
        auto pannel = tab->addGroup(tr("Basic"));
        addPannelAction(pannel, ThemeManager::StandardIcon::New, tr("New"),
                        &MainWindow::on_newfile, QKeySequence::New);

        addPannelAction(pannel, ThemeManager::StandardIcon::OpenProject,
                        tr("Open"), &MainWindow::on_openfile,
                        QKeySequence::Open, nullptr,
                        tr("Open a file for editing"));

        addPannelAction(
            pannel, ThemeManager::StandardIcon::Workspace, tr("Open workspace"),
            &MainWindow::on_openworkspace,
            shortcuts.keySequence(QKeySequences::Key::OPEN_WORKSPACE));

        auto menu = new QMenu(this);
        m_toolBtneditors[ToolButtonIndex::OPEN_EXT] = addPannelAction(
            pannel, ThemeManager::StandardIcon::OpenOther, tr("Open device"),
            EMPTY_FUNC, {}, menu, tr("Open a device using a device extension"));
        m_noDeviceAction = menu->addAction(tr("No extensions"));
        m_noDeviceAction->setEnabled(false);
        connect(menu, &QMenu::aboutToShow, this, &MainWindow::updateDeviceMenu);

        addPannelAction(pannel, ThemeManager::StandardIcon::Recent,
                        tr("Recent files"), EMPTY_FUNC, {}, m_recentMenu);

        auto a = addPannelAction(pannel, ThemeManager::StandardIcon::Reload,
                                 tr("Reload"), &MainWindow::on_reload);
        m_editStateWidgets << a;
    }

    {
        auto pannel = tab->addGroup(tr("Save"));

        auto a = addPannelAction(pannel, ThemeManager::StandardIcon::Save,
                                 tr("Save"), &MainWindow::on_save,
                                 QKeySequence::Save);
        m_editStateWidgets << a;

        a = addPannelAction(pannel, ThemeManager::StandardIcon::SaveAll,
                            tr("Save all"), &MainWindow::on_saveall);
        m_editStateWidgets << a;

        a = addPannelAction(pannel, ThemeManager::StandardIcon::SaveAs,
                            tr("Save as"), &MainWindow::on_saveas,
                            shortcuts.keySequence(QKeySequences::Key::SAVE_AS));
        m_editStateWidgets << a;

        a = addPannelAction(pannel, ThemeManager::StandardIcon::Export,
                            tr("Export"), &MainWindow::on_exportfile,
                            shortcuts.keySequence(QKeySequences::Key::EXPORT));
        m_editStateWidgets << a;

        a = addPannelAction(pannel, ThemeManager::StandardIcon::ConvertProject,
                            tr("Convert to workspace"), &MainWindow::on_convpro,
                            {}, nullptr,
                            tr("Convert the current file to a workspace"));
        m_editStateWidgets << a;

        a = addPannelAction(pannel, ThemeManager::StandardIcon::SaveSelection,
                            tr("Save selection"), &MainWindow::on_savesel, {},
                            nullptr, tr("Save the selected bytes to a file"));
        m_editStateWidgets << a;
    }

    return tab;
}

RibbonTabContent *MainWindow::buildEditPage(RibbonTabContent *tab) {
    updateUI();
    auto shortcuts = QKeySequences::instance();
    {
        auto pannel = tab->addGroup(tr("General"));

        auto a = addPannelAction(pannel, ThemeManager::StandardIcon::Undo,
                                 tr("Undo"), &MainWindow::on_undofile,
                                 QKeySequence::Undo);
        m_toolBtneditors[ToolButtonIndex::UNDO_ACTION] = a;
        m_editStateWidgets << a;

        a = addPannelAction(pannel, ThemeManager::StandardIcon::Redo,
                            tr("Redo"), &MainWindow::on_redofile,
                            shortcuts.keySequence(QKeySequences::Key::REDO));
        m_toolBtneditors[ToolButtonIndex::REDO_ACTION] = a;
        m_editStateWidgets << a;

        a = addPannelAction(pannel, ThemeManager::StandardIcon::Cut, tr("Cut"),
                            &MainWindow::on_cutfile, QKeySequence::Cut);
        m_editStateWidgets << a;
        a = addPannelAction(pannel, ThemeManager::StandardIcon::Copy,
                            tr("Copy"), &MainWindow::on_copyfile,
                            QKeySequence::Copy);
        m_editStateWidgets << a;
        a = addPannelAction(pannel, ThemeManager::StandardIcon::Paste,
                            tr("Paste"), &MainWindow::on_pastefile,
                            QKeySequence::Paste);
        m_editStateWidgets << a;
        a = addPannelAction(pannel, ThemeManager::StandardIcon::Delete,
                            tr("Delete"), &MainWindow::on_delete);
        m_editStateWidgets << a;
        a = addPannelAction(pannel, ThemeManager::StandardIcon::Clone,
                            tr("Clone"), &MainWindow::on_clone);
        m_editStateWidgets << a;
    }

    {
        auto pannel = tab->addGroup(tr("Lookup"));
        m_editStateWidgets << addPannelAction(
            pannel, ThemeManager::StandardIcon::Find, tr("Find"),
            &MainWindow::on_findfile, QKeySequence::Find);

        m_editStateWidgets << addPannelAction(
            pannel, ThemeManager::StandardIcon::Location, tr("Go to"),
            &MainWindow::on_gotoline,
            shortcuts.keySequence(QKeySequences::Key::GOTO));

        addPannelAction(
            pannel, ThemeManager::StandardIcon::Compare, tr("Compare"),
            &MainWindow::on_compare,
            shortcuts.keySequence(QKeySequences::Key::DIFF_COMPARE));

        m_editStateWidgets << addPannelAction(
            pannel, ThemeManager::StandardIcon::Checksum, tr("Checksum"),
            &MainWindow::on_checksum);
        m_editStateWidgets << addPannelAction(
            pannel, ThemeManager::StandardIcon::Information,
            tr("File information"), &MainWindow::on_fileInfo,
            shortcuts.keySequence(QKeySequences::Key::FILE_INFO));
    }

    {
        auto pannel = tab->addGroup(tr("Hex"));
        m_editStateWidgets << addPannelAction(
            pannel, ThemeManager::StandardIcon::CutHex, tr("Cut hex"),
            &MainWindow::on_cuthex,
            shortcuts.keySequence(QKeySequences::Key::CUT_HEX));

        m_editStateWidgets << addPannelAction(
            pannel, ThemeManager::StandardIcon::CopyHex, tr("Copy hex"),
            &MainWindow::on_copyhex,
            shortcuts.keySequence(QKeySequences::Key::COPY_HEX));
        m_editStateWidgets << addPannelAction(
            pannel, ThemeManager::StandardIcon::PasteHex, tr("Paste hex"),
            &MainWindow::on_pastehex,
            shortcuts.keySequence(QKeySequences::Key::PASTE_HEX));
        m_editStateWidgets << addPannelAction(
            pannel, ThemeManager::StandardIcon::Fill, tr("Fill"),
            &MainWindow::on_fill,
            shortcuts.keySequence(QKeySequences::Key::HEX_FILL));
        m_editStateWidgets << addPannelAction(
            pannel, ThemeManager::StandardIcon::FillZero, tr("Fill with zeros"),
            &MainWindow::on_fillzero,
            shortcuts.keySequence(QKeySequences::Key::HEX_FILL0));
    }

    {
        auto pannel = tab->addGroup(tr("Markers"));
        m_editStateWidgets << addPannelAction(
            pannel, ThemeManager::StandardIcon::Bookmark, tr("Bookmark"),
            &MainWindow::on_bookmark,
            shortcuts.keySequence(QKeySequences::Key::BOOKMARK));
        m_editStateWidgets << addPannelAction(
            pannel, ThemeManager::StandardIcon::DeleteBookmark,
            tr("Delete bookmark"), &MainWindow::on_bookmarkdel,
            shortcuts.keySequence(QKeySequences::Key::BOOKMARK_DEL));
        m_editStateWidgets << addPannelAction(
            pannel, ThemeManager::StandardIcon::ClearBookmarks,
            tr("Clear bookmarks"), &MainWindow::on_bookmarkcls,
            shortcuts.keySequence(QKeySequences::Key::BOOKMARK_CLS));
        m_editStateWidgets << addPannelAction(
            pannel, ThemeManager::StandardIcon::Metadata, tr("Add annotation"),
            &MainWindow::on_metadata,
            shortcuts.keySequence(QKeySequences::Key::METADATA));
        m_editStateWidgets << addPannelAction(
            pannel, ThemeManager::StandardIcon::EditMetadata,
            tr("Edit annotation"), &MainWindow::on_metadataedit,
            shortcuts.keySequence(QKeySequences::Key::METADATA_EDIT));
        m_editStateWidgets << addPannelAction(
            pannel, ThemeManager::StandardIcon::DeleteMetadata,
            tr("Delete annotation"), &MainWindow::on_metadatadel,
            shortcuts.keySequence(QKeySequences::Key::METADATA_DEL));
        m_editStateWidgets << addPannelAction(
            pannel, ThemeManager::StandardIcon::ClearMetadata,
            tr("Clear annotations"), &MainWindow::on_metadatacls,
            shortcuts.keySequence(QKeySequences::Key::METADATA_CLS));
    }

    return tab;
}

RibbonTabContent *MainWindow::buildViewPage(RibbonTabContent *tab) {
    updateUI();
    auto shortcuts = QKeySequences::instance();
    {
        auto pannel = tab->addGroup(tr("Display"));

        auto menu = new QMenu(this);
        menu->addAction(newAction(QStringLiteral("80%"), [this] {
            this->setCurrentHexEditorScale(0.8);
        }));
        menu->addAction(newAction(QStringLiteral("90%"), [this] {
            this->setCurrentHexEditorScale(0.9);
        }));
        menu->addAction(newAction(QStringLiteral("100%"), [this] {
            this->setCurrentHexEditorScale(1.0);
        }));
        menu->addSeparator();
        menu->addAction(newAction(QStringLiteral("120%"), [this] {
            this->setCurrentHexEditorScale(1.2);
        }));
        menu->addAction(newAction(QStringLiteral("150%"), [this] {
            this->setCurrentHexEditorScale(1.5);
        }));
        menu->addAction(newAction(QStringLiteral("200%"), [this] {
            this->setCurrentHexEditorScale(2.0);
        }));
        menu->addAction(newAction(QStringLiteral("250%"), [this] {
            this->setCurrentHexEditorScale(2.5);
        }));
        menu->addAction(newAction(QStringLiteral("300%"), [this] {
            this->setCurrentHexEditorScale(3.0);
        }));
        m_editStateWidgets << addPannelAction(pannel,
                                              ThemeManager::StandardIcon::Scale,
                                              tr("Zoom"), EMPTY_FUNC, {}, menu);
        m_editStateWidgets << addPannelAction(
            pannel, ThemeManager::StandardIcon::ResetScale, tr("Reset zoom"),
            [this] { this->setCurrentHexEditorScale(1.0); });
    }

    {
        auto pannel = tab->addGroup(tr("Annotations"));

        auto menu = new QMenu(this);
        menu->addAction(
            m_aShowMetafg = newCheckableAction(
                menu, tr("Show foreground colors"), &MainWindow::on_metadatafg,
                shortcuts.keySequence(QKeySequences::Key::METADATA_FG)));
        menu->addAction(
            m_aShowMetabg = newCheckableAction(
                menu, tr("Show background colors"), &MainWindow::on_metadatabg,
                shortcuts.keySequence(QKeySequences::Key::METADATA_BG)));
        menu->addAction(
            m_aShowMetaComment = newCheckableAction(
                menu, tr("Show comments"), &MainWindow::on_metadatacomment,
                shortcuts.keySequence(QKeySequences::Key::METADATA_COMMENT)));

        m_editStateWidgets << addPannelAction(
            pannel, ThemeManager::StandardIcon::Metadata, tr("Annotations"),
            EMPTY_FUNC, {}, menu);

        m_editStateWidgets << addPannelAction(
            pannel, ThemeManager::StandardIcon::ShowMetadata,
            tr("Show all annotations"), &MainWindow::on_metashowall,
            shortcuts.keySequence(QKeySequences::Key::METADATA_SHOW));
        m_editStateWidgets << addPannelAction(
            pannel, ThemeManager::StandardIcon::HideMetadata,
            tr("Hide all annotations"), &MainWindow::on_metahideall,
            shortcuts.keySequence(QKeySequences::Key::METADATA_HIDE));
    }

    {
        auto pannel = tab->addGroup(tr("File status"));
        auto disableStyle =
            QStringLiteral("border:none;background:transparent;");
        m_iSaved =
            addPannelAction(pannel, m_infoSaved, tr("Saved"), EMPTY_FUNC);
        m_iSaved->setStyleSheet(disableStyle);
        m_editStateWidgets << m_iSaved;

        m_iReadWrite =
            addPannelAction(pannel, m_infoReadonly, tr("Access"), EMPTY_FUNC);
        m_iReadWrite->setStyleSheet(disableStyle);
        m_editStateWidgets << m_iReadWrite;

        m_iLocked = addPannelAction(pannel, m_infoLock, tr("Editing lock"),
                                    &MainWindow::on_togglelocked);
        m_editStateWidgets << m_iLocked;

        m_iCanOver = addPannelAction(pannel, m_infoCanOver, tr("File resizing"),
                                     &MainWindow::on_toggleover);
        m_editStateWidgets << m_iCanOver;
    }

    {
        auto pannel = tab->addGroup(tr("Window"));
        m_toolBtneditors[ToolButtonIndex::EDITOR_VIEWS] =
            addPannelAction(pannel, ThemeManager::StandardIcon::File,
                            tr("Editor"), EMPTY_FUNC, {}, new QMenu(this));
        auto edwins = new QMenu(this);
        edwins->addAction(
            newAction(ThemeManager::StandardIcon::File, tr("Hex"), [this] {
                auto editor = currentEditor();
                if (editor == nullptr) {
                    return;
                }
                editor->switchView({});
            }));
        m_toolBtneditors[ToolButtonIndex::EDITOR_WINS] =
            addPannelAction(pannel, ThemeManager::StandardIcon::Window,
                            tr("View"), EMPTY_FUNC, {}, edwins);
        m_toolBtneditors[ToolButtonIndex::TOOL_VIEWS] =
            addPannelAction(pannel, ThemeManager::StandardIcon::Tools,
                            tr("Tools"), EMPTY_FUNC, {}, new QMenu(this));

        m_toolBtneditors[ToolButtonIndex::PLUGIN_VIEWS] =
            addPannelAction(pannel, ThemeManager::StandardIcon::Edit,
                            tr("Plugin"), EMPTY_FUNC, {}, new QMenu(this));
        m_editStateWidgets << m_toolBtneditors[ToolButtonIndex::EDITOR_WINS];
    }

    {
        auto pannel = tab->addGroup(tr("Editor layout"));

        m_editStateWidgets << addPannelAction(
            pannel, ThemeManager::StandardIcon::Encoding, tr("Encoding"),
            &MainWindow::on_encoding);

        m_textMode = addPannelAction(
            pannel, ThemeManager::StandardIcon::TextMode, tr("Text mode"),
            &MainWindow::setTextMode,
            shortcuts.keySequence(QKeySequences::Key::TEXT_HEX_MODE_SWITCH));
        m_textMode->setCheckable(true);
        m_editStateWidgets << m_textMode;

        m_editStateWidgets << addPannelAction(
            pannel, ThemeManager::StandardIcon::Address, tr("Set base address"),
            &MainWindow::on_baseAddr);
        m_hexLayoutButtons << addPannelAction(
            pannel, ThemeManager::StandardIcon::HexWidth, tr("Bytes per line"),
            &MainWindow::on_hexWidth);

        m_hexLayoutButtons << addPannelAction(
            pannel, ThemeManager::StandardIcon::ColumnInfo,
            tr("Show address column"), [this]() {
                auto hexeditor = currentHexView();
                if (hexeditor == nullptr) {
                    return;
                }
                hexeditor->setAddressVisible(!hexeditor->addressVisible());
            });
        m_hexLayoutButtons << addPannelAction(
            pannel, ThemeManager::StandardIcon::LineInfo, tr("Show headers"),
            [this]() {
                auto hexeditor = currentHexView();
                if (hexeditor == nullptr) {
                    return;
                }
                hexeditor->setHeaderVisible(!hexeditor->headerVisible());
            });
        m_hexLayoutButtons << addPannelAction(
            pannel, ThemeManager::StandardIcon::String, tr("Text column"),
            [this]() {
                auto hexeditor = currentHexView();
                if (hexeditor == nullptr) {
                    return;
                }
                hexeditor->setAsciiVisible(!hexeditor->asciiVisible());
            },
            {}, nullptr, tr("Show or hide decoded text"));
    }

    {
        auto pannel = tab->addGroup(tr("Layout"));
        addPannelAction(pannel, ThemeManager::StandardIcon::FullScreen,
                        tr("Full screen"), &MainWindow::on_fullScreen);

        auto &l = LayoutManager::instance().layouts();

        auto menu = new QMenu(this);
        menu->addAction(
            newAction(ThemeManager::StandardIcon::Application, tr("Default"),
                      [this]() { restoreLayout(m_defaultLayout); }));

        if (!l.isEmpty()) {
            menu->addSeparator();
        }

        for (auto p = l.constKeyValueBegin(); p != l.constKeyValueEnd(); ++p) {
            auto layout = p->second;
            menu->addAction(
                newAction(ThemeManager::StandardIcon::Layout, p->first,
                          [this, layout]() { restoreLayout(layout); }));
        }

        m_toolBtneditors[ToolButtonIndex::LAYOUT_ACTION] =
            addPannelAction(pannel, ThemeManager::StandardIcon::Layout,
                            tr("Restore layout"), EMPTY_FUNC, {}, menu);

        addPannelAction(pannel, ThemeManager::StandardIcon::ExportLayout,
                        tr("Save layout"), &MainWindow::on_saveLayout);

        addPannelAction(pannel, ThemeManager::StandardIcon::DeleteLayout,
                        tr("Remove layout"), &MainWindow::on_delLayout);
    }

    return tab;
}

RibbonTabContent *MainWindow::buildScriptPage(RibbonTabContent *tab) {
    updateUI();
    {
        auto pannel = tab->addGroup(tr("Basic"));
        addPannelAction(pannel, ThemeManager::StandardIcon::Script,
                        tr("Script editor"), &MainWindow::on_scriptwindow);
    }

    {
        m_scriptRunnerGroup = tab->addGroup(tr("Scripts"));
        m_scriptRunnerGroup->setVisible(false);
        connect(m_scriptRunnerGroup,
                &RibbonButtonGroup::sigOnEmptyStatusChanged, this,
                [this](bool isEmpty) {
                    m_scriptRunnerGroup->setVisible(!isEmpty);
                });
        refreshScriptRunnerMenus();
    }

    return tab;
}

void MainWindow::refreshScriptRunnerMenus() {
    if (!m_scriptRunnerGroup) {
        return;
    }
    for (auto &&button : m_scriptRunnerGroup->buttons()) {
        m_scriptRunnerGroup->removeButton(button);
        if (auto *menu = button->menu()) {
            menu->deleteLater();
        }
        button->hide();
        button->setParent(nullptr);
        button->deleteLater();
    }
    const auto oldMenus = std::exchange(m_scriptContexts, {});
    m_scriptContexts =
        ScriptManager::buildUpScriptRunnerContext(m_scriptRunnerGroup, this);
    for (auto *editor : EditorView::instances()) {
        if (!editor->isDocumentOpen()) {
            continue;
        }
        for (auto *menu : oldMenus) {
            editor->unregisterQMenu(menu);
        }
        for (auto *menu : std::as_const(m_scriptContexts)) {
            editor->registerQMenu(menu);
        }
    }
    for (auto *menu : oldMenus) {
        menu->deleteLater();
    }
}

RibbonTabContent *MainWindow::buildPluginPage(RibbonTabContent *tab) {
    updateUI();
    auto shortcuts = QKeySequences::instance();
    {
        auto pannel = tab->addGroup(tr("General"));
        addPannelAction(
            pannel, ThemeManager::StandardIcon::PluginSettings, tr("Plugin"),
            &MainWindow::on_settingPlugin,
            shortcuts.keySequence(QKeySequences::Key::SETTING_PLUGIN));
    }

    return tab;
}

RibbonTabContent *MainWindow::buildSettingPage(RibbonTabContent *tab) {
    updateUI();
    auto shortcuts = QKeySequences::instance();

    auto &set = SettingManager::instance();

    {
        auto pannel = tab->addGroup(tr("General"));
        addPannelAction(
            pannel, ThemeManager::StandardIcon::Tools, tr("Application"),
            &MainWindow::on_settingGeneral,
            shortcuts.keySequence(QKeySequences::Key::SETTING_GENERAL), nullptr,
            tr("Configure hex editing, scripting, plugins, and appearance"));
        addPannelAction(pannel, ThemeManager::StandardIcon::Edit,
                        EditorSettingDialog::pageTitle(), [this] {
                            showSettingsPage(EditorSettingDialog::PageId);
                        });
        addPannelAction(pannel, ThemeManager::StandardIcon::Compare,
                        DiffSettingDialog::pageTitle(),
                        &MainWindow::on_settingCompare);
    }

    if (set.pluginSystemEnabled()) {
        auto pannel = tab->addGroup(tr("Plugin settings"));
        m_pluginSettingsGroup = pannel;
        pannel->setVisible(false);
        connect(pannel, &RibbonButtonGroup::sigOnEmptyStatusChanged, this,
                [pannel](bool isEmpty) { pannel->setVisible(!isEmpty); });
    }

    return tab;
}

RibbonTabContent *MainWindow::buildAboutPage(RibbonTabContent *tab) {
    updateUI();

    {
        auto pannel = tab->addGroup(tr("Information"));
        addPannelAction(pannel, ThemeManager::StandardIcon::Software,
                        tr("Software"), &MainWindow::on_about);
        addPannelAction(pannel, ThemeManager::StandardIcon::Sponsor,
                        tr("Sponsor"), &MainWindow::on_sponsor);
        addPannelAction(pannel, ThemeManager::StandardIcon::Wiki, tr("Wiki"),
                        &MainWindow::on_wiki);
        addPannelAction(pannel, ThemeManager::StandardIcon::Qt, tr("About Qt"),
                        [this] { QMessageBox::aboutQt(this); });
        addPannelAction(pannel, ThemeManager::StandardIcon::Update,
                        tr("Check for updates"), &MainWindow::on_update);
    }

    {
        auto pannel = tab->addGroup(tr("Log"));
        addPannelAction(pannel, ThemeManager::StandardIcon::Log,
                        tr("Export logs"), &MainWindow::on_exportlog);
        addPannelAction(pannel, ThemeManager::StandardIcon::ClearHistory,
                        tr("Clear logs"), &MainWindow::on_clslog);
        addPannelAction(pannel, ThemeManager::StandardIcon::InspectQtLog,
                        tr("Inspect Qt"), &MainWindow::on_inspectQt);
    }

    return tab;
}

void MainWindow::registerPluginSettingPage(IWingPlugin *plugin,
                                           SettingPage *page) {
    const auto name = page->name();
    const auto declaredId = page->id();
    const auto id = declaredId.isEmpty() ? name : declaredId;
    const auto logPrefix =
        QStringLiteral("[%1::%2] ")
            .arg(QString::fromUtf8(plugin->metaObject()->className()), name);
    if (declaredId.isEmpty()) {
        Logger::warning(logPrefix +
                        tr("The page ID is empty. Attempting to use the "
                           "name as the ID."));
    }

    static const QStringList builtInPageIds{
        GeneralSettingDialog::PageId, EditorSettingDialog::PageId,
        PluginSettingDialog::PageId,  ScriptSettingDialog::PageId,
        DiffSettingDialog::PageId,    OtherSettingsDialog::PageId,
        QEditConfig::EditorPageId,    QEditConfig::ConsolePageId,
        LspSettingDialog::PageId};
    const auto matchesId = [&id](const SettingPage *registered) {
        return id.compare(SettingDialog::pageId(registered),
                          Qt::CaseInsensitive) == 0;
    };
    if (builtInPageIds.contains(id, Qt::CaseInsensitive) ||
        std::any_of(m_settingPages.cbegin(), m_settingPages.cend(),
                    matchesId)) {
        Logger::critical(logPrefix +
                         tr("Duplicate ID names on the settings page have "
                            "been ignored during loading."));
        return;
    }

    // The settings dialog adopts the page when it is first opened.
    page->setParent(this);
    page->hide();
    connect(page, &SettingPage::optionNeedRestartChanged,
            &m_pluginSettingConnections, [this, page] {
                if (!m_setdialog) {
                    SettingDialog::showRestartNotice(
                        this, page->categoryIcon().pixmap(200, 200));
                }
            });
    m_settingPages.append(page);
    if (m_setdialog) {
        m_setdialog->addPage(page, m_otherSettingsPage);
    }
    QPointer<QToolButton> button;
    if (m_pluginSettingsGroup && page->showInRibbon()) {
        button = addPannelAction(m_pluginSettingsGroup, page->categoryIcon(),
                                 name, [this, page] {
                                     ensureSettingsDialog();
                                     m_setdialog->showConfig(page);
                                 });
    }
    connect(page, &QObject::destroyed, &m_pluginSettingConnections,
            [this, page, button] {
                m_settingPages.removeAll(page);
                if (button) {
                    m_pluginSettingsGroup->removeButton(button);
                    delete button.data();
                }
            });
}

void MainWindow::ensureSettingsDialog() {
    if (m_setdialog) {
        return;
    }
    auto &set = SettingManager::instance();

    m_setdialog = new SettingDialog(ThemeManager::instance().standardIcon(
                                        ThemeManager::StandardIcon::Settings),
                                    tr("Application settings"), this);

    m_setdialog->addPage(new GeneralSettingDialog(m_setdialog));
    m_setdialog->addPage(new EditorSettingDialog(m_setdialog));
    m_setdialog->addPage(new PluginSettingDialog(m_setdialog));
    auto *scriptSettings = new ScriptSettingDialog(m_setdialog);
    connect(scriptSettings, &ScriptSettingDialog::sigOnUserRepositoryChanged,
            this, &MainWindow::refreshScriptRunnerMenus);
    m_setdialog->addPage(scriptSettings);
    addScriptEditorSettingsPages(m_setdialog);
    m_setdialog->addPage(new DiffSettingDialog(m_setdialog));
    for (auto *page : std::as_const(m_settingPages)) {
        m_setdialog->addPage(page);
    }
    m_otherSettingsPage = new OtherSettingsDialog(m_setdialog);
    m_setdialog->addPage(m_otherSettingsPage);

    m_setdialog->build();
    auto ge = set.settingsLayout();
    if (!ge.isEmpty()) {
        m_setdialog->restoreLayout(ge);
    }
    connect(m_setdialog, &SettingDialog::sigOnClosing, this, [this]() {
        SettingManager::instance().setSettingsLayout(m_setdialog->saveLayout());
    });
}

void MainWindow::showSettingsPage(QAnyStringView id) {
    ensureSettingsDialog();
    m_setdialog->showConfig(id);
}

void MainWindow::installPluginEditorWidgets() {
    const auto pending = std::exchange(m_editorViewWidgets, {});
    for (auto it = pending.cbegin(); it != pending.cend(); ++it) {
        registerPluginEditorWidgets(it.key(), it.value());
    }
}

void MainWindow::registerPluginEditorWidgets(
    IWingPlugin *plugin,
    const QList<PluginHostServices::EditorViewRegistration> &registrations) {
    QMap<QString, IWingPlugin *> names;
    for (auto it = m_editorViewWidgets.cbegin();
         it != m_editorViewWidgets.cend(); ++it) {
        for (const auto &entry : it.value()) {
            names.insert(entry.id, it.key());
        }
    }
    auto *menu = m_toolBtneditors[EDITOR_WINS]->menu();
    for (const auto &entry : registrations) {
        const auto &id = entry.id;
        if (names.contains(id)) {
            Logger::critical(tr("Plugin %1 contains a duplicate ID (%2) that "
                                "is already registered by plugin %3")
                                 .arg(plugin->pluginName(), id,
                                      names.value(id)->pluginName()));
            continue;
        }
        auto icon = entry.creator->icon();
        if (icon.isNull()) {
            icon = ThemeManager::instance().standardIcon(
                ThemeManager::StandardIcon::Window);
        }
        auto name = entry.name;
        if (name.isEmpty()) {
            name = plugin->pluginName();
        }
        auto *action = newAction(icon, name, [this, id] {
            if (auto *editor = currentEditor()) {
                editor->switchView(id);
            }
        });
        action->setProperty("__ID__", id);
        action->setProperty("__WING_SCRIPT_PLUGIN__", quintptr(plugin));
        menu->addAction(action);
        names.insert(id, plugin);
        m_editorViewWidgets[plugin].append(entry);
        if (!m_initializing) {
            for (auto *editor : EditorView::instances()) {
                installEditorViewWidget(editor, entry);
            }
        }
    }
}

void MainWindow::addNumberTableItems(
    IWingPlugin *plugin,
    const QList<PluginHostServices::NumberTableItem> &items) {
    QStringList headers;
    headers.reserve(items.size());
    for (const auto &item : items) {
        headers.append(item.displayName);
        m_numberTableRows.append({plugin, item.formatter});
    }
    m_numsitem->appendCustomRows(headers);
    m_numberView = nullptr;
    if (!m_initializing) {
        updateNumberTable(true);
    }
}

void MainWindow::removeNumberTableItems(IWingPluginBase *plugin) {
    for (int first = 0; first < m_numberTableRows.size(); ++first) {
        if (m_numberTableRows.at(first).owner != plugin) {
            continue;
        }
        int end = first + 1;
        while (end < m_numberTableRows.size() &&
               m_numberTableRows.at(end).owner == plugin) {
            ++end;
        }
        m_numberTableRows.remove(first, end - first);
        m_numsitem->removeCustomRows(first, end - first);
        return;
    }
}

void MainWindow::installEditorViewWidget(
    EditorView *editor,
    const PluginHostServices::EditorViewRegistration &registration) {
    const auto &creator = registration.creator;
    const QPointer<EditorView> owner(editor);
    auto *view = creator->create(editor);
    if (!view) {
        return;
    }
    if (!owner || !owner->isDocumentOpen()) {
        view->deleteLater();
        return;
    }
    if (view->creator() != creator) {
        Logger::warning(
            tr("[%1|%2] The editor view widget has an unexpected creator")
                .arg(registration.id, registration.name));
        view->deleteLater();
        return;
    }
    auto icon = creator->icon();
    if (icon.isNull()) {
        icon = ThemeManager::instance().standardIcon(
            ThemeManager::StandardIcon::Window);
    }
    editor->registerView(registration.id, view, icon);
}

void MainWindow::registerGlobalSwitchViewLoop() {
    auto sc =
        new QShortcut(QKeySequence(Qt::ControlModifier | Qt::Key_Left), this);
    sc->setContext(Qt::WindowShortcut);
    connect(sc, &QShortcut::activated, this, [this]() {
        auto view = currentEditor();
        if (view) {
            view->switchViewStackLoop(false);
        }
    });

    sc = new QShortcut(QKeySequence(Qt::ControlModifier | Qt::Key_Right), this);
    sc->setContext(Qt::WindowShortcut);
    connect(sc, &QShortcut::activated, this, [this]() {
        auto view = currentEditor();
        if (view) {
            view->switchViewStackLoop(true);
        }
    });
}

OperationStatus MainWindow::showStatus(const QString &status) {
    return OperationStatus(m_operationStatus, status, [this](bool announce) {
        refreshOperationStatus(announce);
    });
}

void MainWindow::refreshOperationStatus(bool announce) {
    if (!m_statusLabel) {
        return;
    }

    auto text = m_operationStatus;
    if (text.isEmpty()) {
        const auto editor = currentEditor();
        if (editor && editor->isFindBusy()) {
            text = tr("Finding...");
        } else if (m_updateCheckMode == UpdateCheckMode::Manual) {
            text = tr("Checking for updates...");
        }
    }
    if (m_statusLabel->text() == text) {
        return;
    }
    m_statusLabel->setText(text);
    if (announce) {
        Utilities::announce(m_statusLabel, text);
    }
}

EditorView *MainWindow::newfileGUI() {
    if (!newOpenFileSafeCheck()) {
        return nullptr;
    }
    auto editor = new EditorView(this);
    auto index = m_newIndex++;
    editor->newFile(index);
    return installOpenedEditor(editor);
}

void MainWindow::on_newfile() { newfileGUI(); }

void MainWindow::on_openfile() {
    auto status = showStatus(tr("Choose files to open"));
    const auto files =
        QFileDialog::getOpenFileNames(this, tr("Open files"), m_lastusedpath,
                                      {}, nullptr, fileDialogOptions());
    status.finish();
    openSelectedDocuments(files);
}

void MainWindow::on_openworkspace() {
    auto status = showStatus(tr("Choose workspaces to open"));
    const auto files = QFileDialog::getOpenFileNames(
        this, tr("Open workspaces"), m_lastusedpath,
        tr("Workspace files (*.wingpro)"), nullptr, fileDialogOptions());
    status.finish();
    openSelectedDocuments(files, true);
}

void MainWindow::openSelectedDocuments(const QStringList &files,
                                       bool forceWorkspace) {
    if (files.isEmpty()) {
        return;
    }

    for (const auto &filename : files) {
        const bool workspace =
            forceWorkspace ||
            filename.endsWith(QStringLiteral(PROEXT), Qt::CaseInsensitive);
        openSelectedDocument(filename, workspace);
    }
}

EditorView *MainWindow::openSelectedDocument(const QString &filename,
                                             bool workspace) {
    auto status = showStatus(tr("Opening..."));
    EditorView *editor = nullptr;
    const auto result = workspace ? openWorkSpace(filename, &editor)
                                  : openFile(filename, &editor);
    status.finish();
    if (result == ErrFile::AlreadyOpened) {
        if (editor && editor != currentEditor()) {
            editor->raise();
            editor->setFocus();
        }
        addRecentFile(nullptr, filename, workspace);
    } else if (reportErrFileError(result, {}, {}, {})) {
        addRecentFile(editor, filename, workspace);
    } else {
        return nullptr;
    }
    return editor;
}

void MainWindow::on_reload() {
    auto editor = currentEditor();
    if (editor == nullptr) {
        return;
    }
    auto status = showStatus(tr("Reloading..."));
    auto res = editor->reload();
    status.finish();
    reportErrFileError(res,
                       ThemeManager::instance().standardPixmap(
                           ThemeManager::StandardIcon::Reload),
                       tr("File reloaded."), tr("Could not reload the file."));
    updateEditModeEnabled();
}

void MainWindow::on_save() {
    auto editor = currentEditor();
    if (editor == nullptr) {
        return;
    }

    reportSaveResult(saveDocument(editor));
}

void MainWindow::on_saveall() {
    QList<QPointer<EditorView>> documents;
    for (auto *editor : EditorView::instances()) {
        if (editor->isDocumentOpen() && !editor->isCloneFile() &&
            !editor->isSaved()) {
            documents.append(editor);
        }
    }
    if (documents.isEmpty()) {
        return;
    }

    auto status = showStatus(tr("Saving all changes..."));
    SaveResultDialog::Batch batch;
    for (const auto &editor : std::as_const(documents)) {
        if (editor && editor->isDocumentOpen() && !editor->isSaved()) {
            const auto path = editor->infoPath();
            const auto name = editor->isWorkSpace() ? QFileInfo(path).fileName()
                                                    : editor->infoFileName();
            batch.add({editor->icon(), name, path, editor->infoTooltip(),
                       saveDocument(editor)});
        }
    }
    status.finish();
    SaveResultDialog::report(batch, this);
}

void MainWindow::on_convpro() {
    const QPointer<EditorView> editor(currentEditor());
    if (editor == nullptr) {
        return;
    }

    auto &theme = ThemeManager::instance();

    if (editor->isNewFile()) {
        Toast::toast(
            this,
            theme.standardPixmap(ThemeManager::StandardIcon::ConvertProject),
            tr("Please save the newly created file first"));
        return;
    }

    if (editor->isWorkSpace()) {
        Toast::toast(
            this,
            theme.standardPixmap(ThemeManager::StandardIcon::ConvertProject),
            tr("This is already a workspace; no conversion is needed"));
        return;
    }

    const auto ret = saveEditor(editor, {}, false, true);
    if (ret == ErrFile::WorkSpaceUnSaved) {
        QMessageBox::critical(this, tr("Error"),
                              tr("Failed to convert to workspace"));
    } else {
        if (reportErrFileError(ret,
                               theme.standardPixmap(
                                   ThemeManager::StandardIcon::ConvertProject),
                               tr("Conversion to workspace successful"),
                               tr("Failed to convert to workspace")) &&
            editor && editor->isDocumentOpen()) {
            // add to history
            addRecentFile(editor, editor->workSpaceName(), true);
        }
    }
}

void MainWindow::on_saveas() {
    auto editor = currentEditor();
    if (editor == nullptr) {
        return;
    }

    reportSaveResult(saveDocument(editor, true));
}

void MainWindow::on_exportfile() {
    const QPointer<EditorView> editor(currentEditor());
    if (editor == nullptr) {
        return;
    }

    QString lastpath;
    if (editor->isNewFile() || editor->isExtensionFile()) {
        lastpath = m_lastusedpath;
    } else {
        lastpath = editor->fileNameUrl().toLocalFile();
    }

    auto status = showStatus(tr("Choose an export location"));
    auto filename = QFileDialog::getSaveFileName(
        this, tr("Please select the export file path"), lastpath, {}, nullptr,
        fileDialogOptions());
    status.finish();
    if (filename.isEmpty() || !editor || !editor->isDocumentOpen()) {
        return;
    }
    bool isWorkspace = editor->isWorkSpace();
    auto res = saveEditor(editor, filename, true, isWorkspace);
    reportErrFileError(res,
                       ThemeManager::instance().standardPixmap(
                           ThemeManager::StandardIcon::Export),
                       tr("Export complete."), tr("Export failed."));
}

void MainWindow::on_savesel() {
    const QPointer<EditorView> editor(currentEditor());
    if (editor == nullptr) {
        return;
    }

    QString lastpath;
    if (editor->isNewFile() || editor->isExtensionFile()) {
        lastpath = m_lastusedpath;
    } else {
        QFileInfo finfo(editor->fileNameUrl().toLocalFile());
        auto dir = finfo.absoluteDir();
        lastpath = dir.absoluteFilePath(
            QStringLiteral("sel_%1_%2.bin")
                .arg(finfo.baseName(),
                     QDateTime::currentDateTime().toString(
                         QStringLiteral("yyyyMMdd_hhmmsszzz"))));
    }

    auto status = showStatus(tr("Choose a save location"));
    auto filename = QFileDialog::getSaveFileName(
        this, tr("Please select the file save location"), lastpath, {}, nullptr,
        fileDialogOptions());
    if (filename.isEmpty() || !editor || !editor->isDocumentOpen()) {
        return;
    }
    status.setText(tr("Saving selection..."));
    QFile qfile(filename);
    if (qfile.open(QFile::WriteOnly)) {
        auto buffer = editor->hexEditor()->selectedBytes().join();
        qfile.write(buffer);
        qfile.close();
        status.finish();
        Toast::toast(this,
                     ThemeManager::instance().standardPixmap(
                         ThemeManager::StandardIcon::SaveSelection),
                     tr("Selection saved"));
    } else {
        status.finish();
        QMessageBox::critical(
            this, tr("Error"),
            tr("Could not save the selection. Check file permissions.") +
                QStringLiteral(" - ") + qfile.errorString());
    }
}

void MainWindow::on_undofile() {
    auto hexeditor = currentHexView();
    if (hexeditor == nullptr) {
        return;
    }
    hexeditor->document()->undo();
}

void MainWindow::on_redofile() {
    auto hexeditor = currentHexView();
    if (hexeditor == nullptr) {
        return;
    }
    hexeditor->document()->redo();
}

void MainWindow::on_cutfile() {
    auto hexeditor = currentHexView();
    if (hexeditor == nullptr) {
        return;
    }
    auto &theme = ThemeManager::instance();
    if (Q_LIKELY(hexeditor->Cut())) {
        Toast::toast(this,
                     theme.standardPixmap(ThemeManager::StandardIcon::Cut),
                     tr("Data cut to clipboard"));
    } else {
        Toast::toast(this,
                     theme.standardPixmap(ThemeManager::StandardIcon::Cut),
                     tr("Could not cut data to the clipboard because it "
                        "exceeds the size limit"));
    }
}

void MainWindow::on_copyfile() {
    auto hexeditor = currentHexView();
    if (hexeditor == nullptr) {
        return;
    }
    auto &theme = ThemeManager::instance();
    if (Q_LIKELY(hexeditor->copy())) {
        Toast::toast(this,
                     theme.standardPixmap(ThemeManager::StandardIcon::Copy),
                     tr("Copy to clipboard"));
    } else {
        Toast::toast(this,
                     theme.standardPixmap(ThemeManager::StandardIcon::Copy),
                     tr("Could not copy data to the clipboard because it "
                        "exceeds the size limit"));
    }
}

void MainWindow::on_pastefile() {
    auto hexeditor = currentHexView();
    if (hexeditor == nullptr) {
        return;
    }
    if (!hexeditor->Paste()) {
        Toast::toast(
            this,
            ThemeManager::instance().standardPixmap(
                ThemeManager::StandardIcon::Paste),
            tr("Paste failed. Please check permissions or content length"));
    }
}

void MainWindow::on_delete() {
    auto hexeditor = currentHexView();
    if (hexeditor == nullptr) {
        return;
    }

    if (!hexeditor->RemoveSelection()) {
        Toast::toast(this,
                     ThemeManager::instance().standardPixmap(
                         ThemeManager::StandardIcon::Delete),
                     tr("Deletion failed"));
    }
}

void MainWindow::on_clone() {
    auto editor = currentEditor();
    if (editor == nullptr) {
        return;
    }
    auto hexeditor = editor->clone();
    if (hexeditor == nullptr) {
        Toast::toast(
            this,
            ThemeManager::instance().standardPixmap(
                ThemeManager::StandardIcon::Clone),
            tr("Cloning has reached its limit and cannot proceed further!"));
        return;
    }

    registerClonedEditorView(hexeditor);
    m_dock->addDockWidget(ads::CenterDockWidgetArea, hexeditor,
                          editorViewArea());
}

void MainWindow::on_findfile() {
    const QPointer<EditorView> editor(currentEditor());
    if (editor == nullptr) {
        return;
    }
    auto hexeditor = editor->hexEditor();

    static FindDialog::State state;
    FindDialog fd(state, hexeditor->selectionCount() > 0, this);
    if (fd.exec() && editor && editor->isDocumentOpen()) {
        state = fd.state();
        const auto r = fd.query();
        connect(editor, &EditorView::sigOnSearchResultsInvalidated,
                m_findResultModel, &FindResultModel::refresh,
                Qt::UniqueConnection);
        auto find = editor->findAsync(r);
        refreshOperationStatus(true);
        find.then(this, [this, safeEditor = editor](EditorView::FindError err) {
            auto editor = safeEditor.data();
            refreshOperationStatus();
            if (!editor || !editor->isDocumentOpen()) {
                return;
            }
            auto &theme = ThemeManager::instance();
            QString message;
            switch (err) {
            case EditorView::FindError::Success:
                message = tr("Search complete");
                break;
            case EditorView::FindError::Busy:
                message = tr("A search is already running");
                break;
            case EditorView::FindError::SourceChanged:
                message = tr("The document changed. Run the search again.");
                break;
            case EditorView::FindError::ReadFailed:
                message = tr("Could not read the search source.");
                break;
            case EditorView::FindError::MayOutOfRange:
                message = tr("The search volume has reached its limit. Results "
                             "may be incomplete. We recommend searching by "
                             "segment");
                break;
            }

            const auto skipped = editor->findResult().skipped;
            if (skipped) {
                message += QStringLiteral("\n") +
                           tr("Strings over 1 MiB skipped: %1").arg(skipped);
            }
            Toast::toast(this,
                         theme.standardPixmap(ThemeManager::StandardIcon::Find),
                         message);

            if (editor == currentEditor()) {
                if (auto action =
                        m_findEncoding.value(editor->findResult().encoding)) {
                    action->setChecked(true);
                }
                m_findResultModel->refresh();
                m_find->raise();
            }
            Utilities::announce(this, message);
        });
    }
}

void MainWindow::on_gotoline() {
    auto editor = currentEditor();
    if (editor == nullptr) {
        return;
    }
    editor->triggerGoto();
}

void MainWindow::setTextMode(bool enabled) {
    if (auto *view = currentHexView()) {
        view->setViewMode(enabled ? QHexView::ViewMode::Text
                                  : QHexView::ViewMode::Hex);
    }
}

void MainWindow::updateTextMode() {
    auto *view = currentHexView();
    const bool text = view && view->viewMode() == QHexView::ViewMode::Text;
    m_textMode->setChecked(text);
    for (const auto &button : std::as_const(m_hexLayoutButtons)) {
        button->setEnabled(view && !text);
    }
    if (view) {
        on_editableAreaClicked(text ? QHexRenderer::Areas::AsciiArea
                                    : view->renderer()->selectedArea());
    }
}

void MainWindow::on_encoding() {
    auto hexeditor = currentHexView();
    if (hexeditor == nullptr) {
        return;
    }

    auto render = hexeditor->renderer();
    EncodingDialog d(render->stringEncoding());
    if (d.exec()) {
        render->setStringEncoding(d.getResult());
        updateStringDec();
    }
}

void MainWindow::on_checksum() {
    const QPointer<EditorView> editor(currentEditor());
    if (editor == nullptr) {
        return;
    }

    if (editor->isFindBusy()) {
        Toast::toast(this,
                     ThemeManager::instance().standardPixmap(
                         ThemeManager::StandardIcon::Checksum),
                     tr("A search is already running"));
        return;
    }

    static QVector<int> cs([]() -> QVector<int> {
        QVector<int> ret;
        auto total = int(CryptographicHash::Algorithm::NumAlgorithms);
        ret.reserve(total);
        for (int i = 0; i < total; ++i) {
            ret.append(i);
        }
        return ret;
    }());

    CheckSumDialog d(cs);
    if (d.exec() && editor && editor->isDocumentOpen()) {
        const auto status = showStatus(tr("Calculating checksums..."));
        cs = d.getResults();
        editor->getCheckSum(cs);
        m_hashModel->updateCheckSumData(editor->checkSumResult());

        auto header = m_hash->verticalHeader();
        auto total = int(CryptographicHash::Algorithm::NumAlgorithms);
        for (int i = 0; i < total; ++i) {
            header->hideSection(i);
        }
        for (const auto &c : std::as_const(cs)) {
            header->showSection(c);
        }

        m_hashtable->raise();
    }
}

void MainWindow::on_fileInfo() {
    auto editor = currentEditor();
    if (editor == nullptr) {
        return;
    }
    FileInfoDialog d(editor);
    d.exec();
}

void MainWindow::on_baseAddr() {
    auto hexeditor = currentHexView();
    if (hexeditor == nullptr) {
        return;
    }
    bool b;
    auto num = QInputDialog::getText(this, tr("Base address"),
                                     tr("Please enter the base address"),
                                     QLineEdit::Normal, QString(), &b);
    if (b) {
        quintptr qnum = num.toULongLong(&b, 0);
        if (b) {
            auto r = qnum + quintptr(hexeditor->documentBytes());
            if (qnum > r || quintptr(hexeditor->documentBytes()) > r) {
                Toast::toast(this,
                             ThemeManager::instance().standardPixmap(
                                 ThemeManager::StandardIcon::Address),
                             tr("The base address is too large, and the "
                                "address you obtain will be incorrect"));
            }
            hexeditor->setAddressBase(qnum);
        } else {
            Toast::toast(this,
                         ThemeManager::instance().standardPixmap(
                             ThemeManager::StandardIcon::Address),
                         tr("Invalid base address"));
        }
    }
}

void MainWindow::on_hexWidth() {
    auto view = currentHexView();
    if (view == nullptr) {
        return;
    }
    bool ok;
    auto doc = view->document();
    auto r = QInputDialog::getItem(
        this, tr("Bytes per line"), tr("Select an item:"),
        Utilities::hexLineWidthStrings(),
        Utilities::hexLineWidthIdx(doc->hexLineWidth()), false, &ok);
    if (ok) {
        auto v = Utilities::hexLineWidthValue(r);
        doc->setHexLineWidth(v);
    }
}

void MainWindow::on_cuthex() {
    auto hexeditor = currentHexView();
    if (hexeditor == nullptr) {
        return;
    }
    auto &theme = ThemeManager::instance();
    if (hexeditor->Cut(true)) {
        Toast::toast(this,
                     theme.standardPixmap(ThemeManager::StandardIcon::Cut),
                     tr("Data cut to clipboard"));
    } else {
        Toast::toast(this,
                     theme.standardPixmap(ThemeManager::StandardIcon::Cut),
                     tr("Could not cut data to the clipboard because it "
                        "exceeds the size limit"));
    }
}

void MainWindow::on_copyhex() {
    auto hexeditor = currentHexView();
    if (hexeditor == nullptr) {
        return;
    }
    auto &theme = ThemeManager::instance();
    if (hexeditor->copy(true)) {
        Toast::toast(this,
                     theme.standardPixmap(ThemeManager::StandardIcon::CopyHex),
                     tr("Copy to clipboard"));
    } else {
        Toast::toast(this,
                     theme.standardPixmap(ThemeManager::StandardIcon::CopyHex),
                     tr("Could not copy data to the clipboard because it "
                        "exceeds the size limit"));
    }
}

void MainWindow::on_pastehex() {
    auto hexeditor = currentHexView();
    if (hexeditor == nullptr) {
        return;
    }
    if (!hexeditor->Paste(true)) {
        Toast::toast(
            this,
            ThemeManager::instance().standardPixmap(
                ThemeManager::StandardIcon::CopyHex),
            tr("Paste failed. Please check permissions or content length"));
    }
}

void MainWindow::on_fill() {
    auto hexeditor = currentHexView();
    if (hexeditor == nullptr) {
        return;
    }
    bool b;
    auto in = QInputDialog::getText(this, tr("Fill"),
                                    tr("Enter the fill byte value:"),
                                    QLineEdit::Normal, QString(), &b);
    if (b) {
        auto v = in.toUInt(&b, 0);
        auto limit = std::numeric_limits<uchar>().max();
        if (v > limit) {
            Toast::toast(
                this,
                ThemeManager::instance().standardPixmap(
                    ThemeManager::StandardIcon::Fill),
                tr("The input value is too large and it will be truncated"));
        }
        auto ch = uchar(v);
        if (b) {
            auto doc = hexeditor->document();
            if (doc->isEmpty() || !hexeditor->hasSelection()) {
                return;
            }

            auto total = hexeditor->selectionCount();
            doc->beginMarco(QStringLiteral("[H*?G] {cnt: %1}").arg(total));
            for (int i = 0; i < total; ++i) {
                auto cursor = hexeditor->cursor();
                auto pos = cursor->selectionStart(i).offset();
                hexeditor->Replace(
                    pos, QByteArray(cursor->selectionLength(i), char(ch)));
            }
            doc->endMarco();
        } else {
            Toast::toast(this,
                         ThemeManager::instance().standardPixmap(
                             ThemeManager::StandardIcon::Fill),
                         tr("Invalid fill byte"));
        }
    }
}

void MainWindow::on_fillzero() {
    auto hexeditor = currentHexView();
    if (hexeditor == nullptr) {
        return;
    }
    auto doc = hexeditor->document();
    if (doc->isEmpty() || !hexeditor->hasSelection()) {
        return;
    }

    auto cur = hexeditor->cursor();
    auto total = cur->selectionCount();
    doc->beginMarco(QStringLiteral("[H*0G] {cnt: %1}").arg(total));
    for (int i = 0; i < total; ++i) {
        auto pos = cur->selectionStart(i).offset();
        hexeditor->Replace(pos, QByteArray(cur->selectionLength(i), char(0)));
    }
    doc->endMarco();
}

void MainWindow::on_bookmark() {
    auto hexeditor = currentHexView();
    if (hexeditor == nullptr) {
        return;
    }
    auto doc = hexeditor->document();
    if (doc->bookMarksCount() >= QHexDocument::BookmarkLimit) {
        Toast::toast(this,
                     ThemeManager::instance().standardPixmap(
                         ThemeManager::StandardIcon::Bookmark),
                     tr("The bookmark limit has been reached"));
        return;
    }

    auto pos = hexeditor->currentOffset();

    const bool exists = doc->existBookMark(pos);
    QInputDialog dialog(this);
    dialog.setWindowTitle(tr("Bookmark"));
    dialog.setLabelText(tr("Please enter your comment:"));
    dialog.setTextValue(exists ? doc->bookMark(pos) : QString());
    if (auto *edit = dialog.findChild<QLineEdit *>()) {
        edit->setMaxLength(QHEXVIEW_COMMENT_LIMIT);
    }
    if (exists) {
        hexeditor->renderer()->enableCursor();
    }
    if (dialog.exec() == QDialog::Accepted) {
        if (exists) {
            doc->ModBookMark(pos, dialog.textValue());
        } else {
            doc->AddBookMark(pos, dialog.textValue());
        }
    }
}

void MainWindow::on_bookmarkdel() {
    auto hexeditor = currentHexView();
    if (hexeditor == nullptr) {
        return;
    }
    auto &theme = ThemeManager::instance();
    auto doc = hexeditor->document();
    auto cursor = hexeditor->cursor();
    if (cursor->hasSelection()) {
        QList<qsizetype> rmOff;
        auto total = cursor->selectionCount();
        rmOff.reserve(total);
        for (int i = 0; i < total; ++i) {
            rmOff.append(doc->bookMarkRange(cursor->selectionStart(i).offset(),
                                            cursor->selectionEnd(i).offset()));
        }

        if (!rmOff.isEmpty()) {
            doc->beginMarco(QStringLiteral("[B-G] {cnt: %1}").arg(total));
            for (const auto &pos : rmOff) {
                doc->RemoveBookMark(pos);
            }
            doc->endMarco();
            Toast::toast(this,
                         theme.standardPixmap(
                             ThemeManager::StandardIcon::DeleteBookmark),
                         tr("Bookmark deleted successfully"));
            return;
        }
    } else {
        auto pos = cursor->position().offset();
        if (doc->bookMarkExists(pos)) {
            if (doc->RemoveBookMark(pos)) {
                Toast::toast(this,
                             theme.standardPixmap(
                                 ThemeManager::StandardIcon::DeleteBookmark),
                             tr("Bookmark deleted successfully"));
                return;
            }
        }
    }

    Toast::toast(
        this, theme.standardPixmap(ThemeManager::StandardIcon::DeleteBookmark),
        tr("No bookmarks to delete"));
}

void MainWindow::on_bookmarkcls() {
    auto hexeditor = currentHexView();
    if (hexeditor == nullptr) {
        return;
    }
    auto doc = hexeditor->document();
    doc->ClearBookMark();
    Toast::toast(this,
                 ThemeManager::instance().standardPixmap(
                     ThemeManager::StandardIcon::DeleteBookmark),
                 tr("Bookmarks cleared"));
}

void MainWindow::on_metadata() {
    auto hexeditor = currentHexView();
    if (hexeditor == nullptr) {
        return;
    }
    auto doc = hexeditor->document();
    auto meta = doc->metadata();

    if (hexeditor->documentBytes() > 0) {
        MetaDialog m(this);
        auto cur = hexeditor->cursor();
        if (cur->hasSelection()) {
            if (m.exec()) {
                const auto total = cur->selectionCount();
                const auto foreground = m.foreGroundColor();
                const auto background = m.backGroundColor();
                const auto comment = m.comment();
                QVector<QHexMetadataItem> items;
                items.reserve(total);
                for (int i = 0; i < total; ++i) {
                    items.emplaceBack(cur->selectionStart(i).offset(),
                                      cur->selectionEnd(i).offset(), foreground,
                                      background, comment);
                }
                if (!meta->Metadata(items)) {
                    Toast::toast(this,
                                 ThemeManager::instance().standardPixmap(
                                     ThemeManager::StandardIcon::Metadata),
                                 tr("The annotation limit has been reached"));
                    return;
                }
                cur->clearSelection();
            }
        } else {
            Toast::toast(this,
                         ThemeManager::instance().standardPixmap(
                             ThemeManager::StandardIcon::Metadata),
                         tr("Select some bytes first"));
        }
    }
}

void MainWindow::on_metadataedit() {
    auto hexeditor = currentHexView();
    if (hexeditor == nullptr) {
        return;
    }
    auto doc = hexeditor->document();

    if (hexeditor->documentBytes() > 0) {
        MetaDialog m(this);
        auto cur = hexeditor->cursor();
        auto mt = doc->metadata();
        auto idx = mt->getIndex(cur->position().offset());

        if (idx >= 0) {
            auto meta = mt->at(idx);
            auto begin = meta.begin;
            auto end = meta.end;
            m.setForeGroundColor(meta.foreground);
            m.setBackGroundColor(meta.background);
            m.setComment(meta.comment);
            if (m.exec()) {
                auto mi = hexeditor->document()->metadata();
                QHexMetadataItem o;
                o.begin = begin;
                o.end = end;
                o.foreground = m.foreGroundColor();
                o.background = m.backGroundColor();
                o.comment = m.comment();
                mi->ModifyMetadata(o, meta);
            }
        } else {
            Toast::toast(this,
                         ThemeManager::instance().standardPixmap(
                             ThemeManager::StandardIcon::Metadata),
                         tr("There is no annotation to edit"));
        }
    }
}

void MainWindow::on_metadatadel() {
    auto hexeditor = currentHexView();
    if (hexeditor == nullptr) {
        return;
    }
    auto &theme = ThemeManager::instance();
    auto doc = hexeditor->document();
    auto meta = doc->metadata();
    auto cursor = hexeditor->cursor();
    if (cursor->hasSelection()) {
        Toast::toast(
            this,
            theme.standardPixmap(ThemeManager::StandardIcon::DeleteMetadata),
            tr("Please clear your selection"));
        return;
    }
    auto pos = cursor->position().offset();
    if (meta->RemoveMetadata(pos)) {
        Toast::toast(
            this,
            theme.standardPixmap(ThemeManager::StandardIcon::DeleteMetadata),
            tr("Annotation deleted"));
    } else {
        Toast::toast(
            this,
            theme.standardPixmap(ThemeManager::StandardIcon::DeleteMetadata),
            tr("No annotations to delete"));
    }
}

void MainWindow::on_metadatacls() {
    auto hexeditor = currentHexView();
    if (hexeditor == nullptr) {
        return;
    }
    auto doc = hexeditor->document();
    doc->metadata()->Clear();
    Toast::toast(this,
                 ThemeManager::instance().standardPixmap(
                     ThemeManager::StandardIcon::ClearMetadata),
                 tr("Annotations cleared"));
}

void MainWindow::on_metadatafg(bool checked) {
    auto editor = currentEditor();
    if (editor == nullptr) {
        return;
    }
    auto hexeditor = editor->hexEditor();
    auto doc = hexeditor->document();
    doc->setMetafgVisible(checked);
}

void MainWindow::on_metadatabg(bool checked) {
    auto editor = currentEditor();
    if (editor == nullptr) {
        return;
    }
    auto hexeditor = editor->hexEditor();
    auto doc = hexeditor->document();
    doc->setMetabgVisible(checked);
}

void MainWindow::on_metadatacomment(bool checked) {
    auto editor = currentEditor();
    if (editor == nullptr) {
        return;
    }
    auto hexeditor = editor->hexEditor();
    auto doc = hexeditor->document();
    doc->setMetaCommentVisible(checked);
}

void MainWindow::on_metashowall() {
    auto editor = currentEditor();
    if (editor == nullptr) {
        return;
    }
    auto hexeditor = editor->hexEditor();
    auto doc = hexeditor->document();
    doc->setMetafgVisible(true);
    doc->setMetabgVisible(true);
    doc->setMetaCommentVisible(true);
}

void MainWindow::on_metahideall() {
    auto editor = currentEditor();
    if (editor == nullptr) {
        return;
    }
    auto hexeditor = editor->hexEditor();
    auto doc = hexeditor->document();
    doc->setMetafgVisible(false);
    doc->setMetabgVisible(false);
    doc->setMetaCommentVisible(false);
}

void MainWindow::on_togglelocked() {
    auto hexeditor = currentHexView();
    if (hexeditor == nullptr) {
        return;
    }
    if (!hexeditor->setLockedFile(!hexeditor->isLocked())) {
        Toast::toast(this, m_pixLock, tr("Could not lock editing"));
    }
}

void MainWindow::on_toggleover() {
    auto hexeditor = currentHexView();
    if (hexeditor == nullptr) {
        return;
    }
    const bool keepSize = !hexeditor->isKeepSize();
    if (!hexeditor->setKeepSize(keepSize)) {
        Toast::toast(this, keepSize ? m_pixCannotOver : m_pixCanOver,
                     keepSize ? tr("Could not lock the file size")
                              : tr("Could not unlock the file size"));
    }
}

void MainWindow::on_clearfindresult() {
    auto editor = currentEditor();
    if (editor == nullptr) {
        return;
    }
    m_findResultModel->clear();
}

void MainWindow::on_exportfindresult() {
    auto &theme = ThemeManager::instance();
    auto editor = currentEditor();
    if (editor == nullptr) {
        Toast::toast(this,
                     theme.standardPixmap(ThemeManager::StandardIcon::Export),
                     tr("There are no search results to export"));
        return;
    }

    auto findresitem = editor->findResult();

    auto c = findresitem.results.size();
    if (c == 0) {
        Toast::toast(this,
                     theme.standardPixmap(ThemeManager::StandardIcon::Export),
                     tr("There are no search results to export"));
        return;
    }
    const auto fileUrl = editor->fileNameUrl();
    auto status = showStatus(tr("Choose an export location"));
    auto filename = QFileDialog::getSaveFileName(
        this, tr("Please select the file save location"), m_lastusedpath,
        {"Json (*.json)"}, nullptr, fileDialogOptions());
    if (filename.isEmpty()) {
        return;
    }
    status.setText(tr("Search results are being exported..."));
    QFile f(filename);
    if (f.open(QFile::WriteOnly)) {
        QJsonObject fobj;
        fobj.insert(QStringLiteral("file"), fileUrl.url());
        fobj.insert(QStringLiteral("encoding"), findresitem.encoding);

        const auto &pattern = findresitem.pattern;
        fobj.insert(QStringLiteral("mode"), Search::modeName(pattern));
        fobj.insert(QStringLiteral("find"), Search::expression(pattern));
        if (const auto num = std::get_if<NumericQuery>(&pattern)) {
            fobj.insert(QStringLiteral("type"), int(num->type));
            fobj.insert(QStringLiteral("bigEndian"), num->bigEndian);
        }
        QJsonArray arr;
        for (int i = 0; i < c; i++) {
            auto data = findresitem.results.at(i);
            QJsonObject jobj;
            jobj.insert(QStringLiteral("line"), QString::number(data.line));
            jobj.insert(QStringLiteral("col"), QString::number(data.col));
            jobj.insert(QStringLiteral("offset"), QString::number(data.offset));
            jobj.insert(QStringLiteral("range"), findresitem.generateRange(i));
            jobj.insert(QStringLiteral("decoding"),
                        findresitem.generateDecoding(i));
            jobj.insert(QStringLiteral("length"), QString::number(data.length));
            if (data.encodings) {
                jobj.insert(QStringLiteral("encodings"),
                            QJsonArray::fromStringList(
                                Search::encodingNames(data.encodings)));
            }
            if (findresitem.numeric()) {
                jobj.insert(QStringLiteral("number"), data.value);
            }
            arr.append(jobj);
        }
        fobj.insert(QStringLiteral("data"), arr);

        QJsonDocument doc(fobj);
        if (f.write(doc.toJson(QJsonDocument::JsonFormat::Indented)) >= 0) {
            f.close();
            status.finish();
            Toast::toast(
                this, theme.standardPixmap(ThemeManager::StandardIcon::Export),
                tr("Search results exported successfully"));
        }
    } else {
        status.finish();
        Toast::toast(this,
                     theme.standardPixmap(ThemeManager::StandardIcon::Export),
                     tr("Export failed"));
    }
}

void MainWindow::on_locChanged() {
    auto hexeditor = currentHexView();
    if (hexeditor == nullptr) {
        return;
    }
    m_lblloc->setText(QStringLiteral("(%1,%2)")
                          .arg(hexeditor->currentRow())
                          .arg(hexeditor->currentColumn()));
    updateNumberTable(false);
    auto cursor = hexeditor->cursor();
    PluginSystem::instance().dispatchCursorPositionChangedEvent(
        cursor->position());
}

void MainWindow::on_selectionChanged() { updateStringDec(true); }

void MainWindow::on_editableAreaClicked(QHexRenderer::Areas area) {
    if (area == QHexRenderer::Areas::AsciiArea) {
        m_editArea->setText(QStringLiteral("STR"));
    } else {
        m_editArea->setText(QStringLiteral("HEX"));
    }
    updateOverwriteIndicator();
}

void MainWindow::on_fullScreen() {
    if (this->isFullScreen()) {
        this->showMaximized();
    } else {
        this->showFullScreen();
    }
}

void MainWindow::on_saveLayout() {
    const auto status = showStatus(tr("Layout saving..."));

    static auto suffix = QStringLiteral(".wing-layout");
    while (true) {
        bool ok;
        auto fileID =
            QInputDialog::getText(this, tr("Save layout"), tr("Enter a value:"),
                                  QLineEdit::Normal, {}, &ok);
        if (ok) {
            fileID = fileID.trimmed();
            auto &lm = LayoutManager::instance();
            if (lm.contains(fileID)) {
                QMessageBox::critical(
                    this, tr("Save layout"),
                    tr("Save failed for duplicated layout identifier"));
                continue;
            }

            auto layoutDir = LayoutManager::layoutDir();
            QFile f(layoutDir.absoluteFilePath(fileID + suffix));
            if (f.open(QFile::WriteOnly)) {
                auto layout = m_dock->saveState();
                f.write(layout);
                f.close();

                // append saved layout
                lm.addLayout(fileID, layout);

                auto menu =
                    m_toolBtneditors[ToolButtonIndex::LAYOUT_ACTION]->menu();
                Q_ASSERT(menu);
                auto actions = menu->actions();
                if (actions.size() <= 1) {
                    menu->addSeparator();
                }

                menu->addAction(
                    newAction(ThemeManager::StandardIcon::Layout, fileID,
                              [this, layout]() { restoreLayout(layout); }));

                Toast::toast(this,
                             ThemeManager::instance().standardPixmap(
                                 ThemeManager::StandardIcon::ExportLayout),
                             tr("Layout saved successfully"));
            } else {
                Toast::toast(this,
                             ThemeManager::instance().standardPixmap(
                                 ThemeManager::StandardIcon::ExportLayout),
                             tr("Could not save the layout"));
            }
        }
        break;
    }
}

void MainWindow::on_delLayout() {
    auto &theme = ThemeManager::instance();
    auto &lm = LayoutManager::instance();
    if (lm.layoutCount() == 0) {
        Toast::toast(this,
                     theme.standardPixmap(ThemeManager::StandardIcon::Save),
                     tr("No entry to remove"));
        return;
    }

    LayoutDelDialog d(lm.layoutNames(), this);
    bool ok = true;
    if (d.exec()) {
        auto dir = lm.layoutDir();
        auto menu = m_toolBtneditors[ToolButtonIndex::LAYOUT_ACTION]->menu();
        Q_ASSERT(menu);
        auto actions = menu->actions();
        const auto result = d.getResult();
        for (const auto &l : result) {
            auto r = dir.remove(l + QStringLiteral(".wing-layout"));
            if (r) {
                auto r = std::find_if(
                    actions.begin(), actions.end(),
                    [l](const QAction *a) { return a->text() == l; });
                if (r != actions.end()) {
                    auto a = *r;
                    menu->removeAction(a);
                    a->deleteLater();
                }
            }
            ok &= r;
        }
        if (ok) {
            Toast::toast(
                this,
                theme.standardPixmap(ThemeManager::StandardIcon::DeleteLayout),
                tr("Layout removed successfully"));
        } else {
            Toast::toast(
                this,
                theme.standardPixmap(ThemeManager::StandardIcon::DeleteLayout),
                tr("Could not remove the layout"));
        }
    }
}

void MainWindow::on_exportlog() {
    auto status = showStatus(tr("Choose an export location"));

    auto fileName = QFileDialog::getSaveFileName(
        this, tr("Export logs"), m_lastusedpath, tr("Logs (*.log)"), nullptr,
        fileDialogOptions());
    if (!fileName.isEmpty()) {
        status.setText(tr("Exporting logs..."));
        auto &theme = ThemeManager::instance();
        QFile lfile(fileName);
        if (lfile.open(QFile::WriteOnly | QFile::NewOnly | QFile::Text)) {
            auto data = m_logbrowser->toPlainText();
            lfile.write(data.toUtf8());
            lfile.close();
            status.finish();
            Toast::toast(this,
                         theme.standardPixmap(ThemeManager::StandardIcon::Log),
                         tr("Log export successful"));
        } else {
            status.finish();
            Toast::toast(this,
                         theme.standardPixmap(ThemeManager::StandardIcon::Log),
                         tr("Log export failed"));
        }
    }
}

void MainWindow::on_clslog() {
    Q_ASSERT(m_logbrowser);
    m_logbrowser->clear();
    Toast::toast(this,
                 ThemeManager::instance().standardPixmap(
                     ThemeManager::StandardIcon::ClearHistory),
                 tr("Logs successfully cleared"));
}

void MainWindow::on_inspectQt() {
    InspectQtLogHelper::instance().showLogWidget();
}

void MainWindow::on_scriptwindow() { createScriptDialog(nullptr); }

void MainWindow::on_compare() {
    if (!m_diffDialog) {
        m_diffDialog = new DiffDialog(this);
        connect(m_diffDialog.data(), &DiffDialog::sigOnSettingsRequested, this,
                &MainWindow::on_settingCompare);
        connect(m_diffDialog.data(), &DiffDialog::sigOnOpenFileRequested, this,
                &MainWindow::openComparisonSource);
        connect(m_diffDialog.data(), &DiffDialog::sigOnCloseFileRequested, this,
                &MainWindow::closeEditorWithPrompt);
    }
    if (const auto editor = currentEditor()) {
        m_diffDialog->selectEditor(editor);
    }
    m_diffDialog->show();
    m_diffDialog->raise();
    m_diffDialog->activateWindow();
}

void MainWindow::openComparisonSource(DiffDialog::Side side) {
    const QPointer<DiffDialog> dialog(m_diffDialog);
    if (!dialog) {
        return;
    }
    auto status = showStatus(tr("Choose files to open"));
    const auto path =
        QFileDialog::getOpenFileName(dialog, tr("Open file"), m_lastusedpath,
                                     {}, nullptr, fileDialogOptions());
    if (path.isEmpty()) {
        return;
    }
    status.finish();
    auto editor = openSelectedDocument(path, false);
    if (dialog && editor) {
        dialog->selectEditor(editor, side);
    }
}

void MainWindow::on_settingCompare() {
    showSettingsPage(DiffSettingDialog::PageId);
}

void MainWindow::on_settingGeneral() {
    showSettingsPage(GeneralSettingDialog::PageId);
}

void MainWindow::on_settingPlugin() {
    showSettingsPage(PluginSettingDialog::PageId);
}

void MainWindow::on_about() { AboutSoftwareDialog().exec(); }

void MainWindow::on_sponsor() {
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

void MainWindow::on_wiki() {
    if (LanguageManager::instance().defaultLocale().territory() ==
        QLocale::China) {
        QDesktopServices::openUrl(QUrl(QStringLiteral(
            "https://wing-summer.github.io/WingHexExplorer2Wiki/docs/")));
    } else {
        QDesktopServices::openUrl(QUrl(QStringLiteral(
            "https://wing-summer.github.io/WingHexExplorer2Wiki/en/docs/")));
    }
}

void MainWindow::on_update() { checkForUpdates(true); }

void MainWindow::checkForUpdates(bool manual) {
    const auto pending = m_updateCheckMode != UpdateCheckMode::Idle;
    if (manual && m_updateCheckMode != UpdateCheckMode::Manual) {
        m_updateCheckMode = UpdateCheckMode::Manual;
        refreshOperationStatus(true);
    }
    if (pending) {
        return;
    }
    if (!manual) {
        m_updateCheckMode = UpdateCheckMode::Automatic;
    }

    const bool preferGitee = QLocale::system().territory() == QLocale::China;
    ExecAsync<WingUpdater::CheckResult>(
        [preferGitee] { return WingUpdater::checkForUpdate(preferGitee); },
        [this](const WingUpdater::CheckResult &result) {
            const auto mode =
                std::exchange(m_updateCheckMode, UpdateCheckMode::Idle);
            const auto manual = mode == UpdateCheckMode::Manual;
            if (manual) {
                refreshOperationStatus();
            }

            if (!result.succeeded()) {
                if (manual) {
                    QMessageBox::critical(
                        this, qAppName(),
                        tr("Unable to check for updates.\n\nDetails: %1")
                            .arg(result.errorMessage));
                }
                return;
            }

            if (!result.release.updateAvailable) {
                if (manual) {
                    QMessageBox::information(
                        this, qAppName(),
                        tr("You are using the latest version."));
                }
                return;
            }

            UpdateAvailableDialog dialog(result.release, this);
            dialog.exec();
        });
}

bool MainWindow::try2CloseHexViews(const QList<EditorView *> views) {
    QList<QPointer<EditorView>> documents;
    for (auto *view : views) {
        if (view && view->isDocumentOpen()) {
            documents.append(view);
        }
    }
    QList<MutiSaveDialog::Entry> pending;
    for (const auto &view : std::as_const(documents)) {
        if (!view || !view->isDocumentOpen()) {
            continue;
        }
        if (view->isCloneFile() || view->isSaved()) {
            closeEditor(view, true);
        } else {
            pending.append(MutiSaveDialog::entryFor(
                view.data(), view->icon(), this, &MainWindow::saveAndClose,
                &MainWindow::discardAndClose));
        }
    }
    if (pending.isEmpty()) {
        return true;
    }
    const auto status = showStatus(tr("Review unsaved changes"));
    MutiSaveDialog dialog(std::move(pending), this);
    return dialog.exec() == QDialog::Accepted;
}

bool MainWindow::try2CloseScriptViews(const QList<ScriptEditor *> views) {
    if (m_scriptDialog) {
        return m_scriptDialog->try2CloseScriptViews(views);
    }
    return false;
}

ads::CDockWidget *MainWindow::buildDockWidget(ads::CDockManager *dock,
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
    m_toolBtneditors[index]->menu()->addAction(dw->toggleViewAction());
    return dw;
}

EditorView *MainWindow::findEditorView(const QUrl &filename) {
    const auto &views = EditorView::instances();
    for (const auto &p : views) {
        if (p->isDocumentOpen() && !p->isClosed() &&
            p->fileNameUrl() == filename) {
            return p;
        }
    }
    return nullptr;
}

bool MainWindow::newOpenFileSafeCheck() {
    const auto &views = EditorView::instances();
    if (views.size() >= std::numeric_limits<size_t>::max() - 1) {
        QMessageBox::critical(this, tr("Error"),
                              tr("Too many files are open."));
        return false;
    }
    return true;
}

EditorView *MainWindow::installOpenedEditor(EditorView *editor) {
    Q_ASSERT(editor && editor->isDocumentOpen());
    const QPointer<EditorView> view(editor);
    const auto pluginWidgets = m_editorViewWidgets;
    for (const auto &widgets : pluginWidgets) {
        for (const auto &entry : widgets) {
            installEditorViewWidget(editor, entry);
            if (!view || !view->isDocumentOpen()) {
                return nullptr;
            }
        }
    }

    for (const auto &m : std::as_const(m_scriptContexts)) {
        editor->registerQMenu(m);
    }

    for (const auto &m : std::as_const(m_hexContextMenu)) {
        editor->registerQMenu(m);
    }

    auto &set = SettingManager::instance();
    editor->setCopyLimit(set.copylimit());
    editor->setFontSize(set.editorfontSize());
    editor->setHexLineWidth(set.editorHexLineWidth());

    connect(editor, &EditorView::closeRequested, this,
            &MainWindow::closeRequestedEditor);

    auto ev = m_toolBtneditors[ToolButtonIndex::EDITOR_VIEWS];
    auto menu = ev->menu();
    Q_ASSERT(menu);
    auto ta = editor->toggleViewAction();
    menu->addAction(ta);
    ev->setEnabled(true);

    const auto url = view->fileNameUrl();
    PluginSystem::instance().dispatchFileOpenedEvent(
        getEditorViewFileType(view), url);
    if (!view || !view->isDocumentOpen()) {
        return nullptr;
    }
    m_dock->addDockWidget(ads::CenterDockWidgetArea, view, editorViewArea());
    if (!view || !view->isDocumentOpen()) {
        return nullptr;
    }
    view->setFocus();
    return view && view->isDocumentOpen() ? view.data() : nullptr;
}

void MainWindow::closeRequestedEditor() {
    closeEditorWithPrompt(qobject_cast<EditorView *>(sender()));
}

void MainWindow::closeEditorWithPrompt(EditorView *view) {
    const QPointer<EditorView> editor(view);
    if (!editor || !editor->isDocumentOpen()) {
        return;
    }
    if (!editor->processWingEditorViewClosing() || !editor ||
        !editor->isDocumentOpen()) {
        return;
    }
    if (editor->hasCloneChildren() &&
        QMessageBox::question(
            this, tr("Warning"),
            tr("This edit page has been cloned for editing. Closing it "
               "will also close the associated pages. Are you sure to "
               "proceed?")) == QMessageBox::No) {
        return;
    }
    if (!editor || !editor->isDocumentOpen()) {
        return;
    }
    const auto result = closeEditor(editor, false);
    if (result == ErrFile::UnSaved || result == ErrFile::WorkSpaceUnSaved) {
        const auto answer = saveRequest();
        if (!editor || !editor->isDocumentOpen() ||
            answer == QMessageBox::Cancel) {
            return;
        }
        if (answer == QMessageBox::Yes) {
            const auto saved = saveDocument(editor);
            if (saved.status == EditorSaveResult::Status::Cancelled) {
                return;
            }
            if (!saved && editor && editor->isDocumentOpen() &&
                QMessageBox::critical(
                    this, tr("Error"),
                    tr("%1 Close anyway?").arg(saved.reason.toHtmlEscaped()),
                    QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes) {
                return;
            }
        }
        if (editor && editor->isDocumentOpen()) {
            closeEditor(editor, true);
        }
    }
    if (EditorView::isAllClosed()) {
        updateEditModeEnabled();
    }
}

void MainWindow::registerClonedEditorView(EditorView *editor) {
    for (auto *menu : std::as_const(m_scriptContexts)) {
        editor->registerQMenu(menu);
    }
    for (const auto &m : std::as_const(m_hexContextMenu)) {
        editor->registerQMenu(m);
    }

    auto ev = m_toolBtneditors[ToolButtonIndex::EDITOR_VIEWS];
    auto menu = ev->menu();
    Q_ASSERT(menu);
    auto ta = editor->toggleViewAction();
    menu->addAction(ta);
    ev->setEnabled(true);

    connect(editor, &EditorView::closeRequested, this, [this, editor]() {
        adjustEditorFocus(editor);
        editor->closeDockWidget();
    });
}

void MainWindow::swapEditor(EditorView *old, EditorView *cur) {
    if (old == cur) {
        return;
    }
    m_numberView.clear();

    if (!m_curConnections.isEmpty()) {
        for (const auto &c : std::as_const(m_curConnections)) {
            disconnect(c);
        }
        m_curConnections.clear();
    }

    if (old) {
        auto &dbp = old->scrollPoints();
        dbp[int(EditorView::ScrollPoint::FindResult)] =
            QPoint(m_findresult->horizontalScrollBar()->value(),
                   m_findresult->verticalScrollBar()->value());
        dbp[int(EditorView::ScrollPoint::CheckSum)] =
            QPoint(m_hash->horizontalScrollBar()->value(),
                   m_hash->verticalScrollBar()->value());
        dbp[int(EditorView::ScrollPoint::UndoStack)] =
            QPoint(m_undoView->horizontalScrollBar()->value(),
                   m_undoView->verticalScrollBar()->value());
        dbp[int(EditorView::ScrollPoint::BookMark)] =
            QPoint(m_bookMark->horizontalScrollBar()->value(),
                   m_bookMark->verticalScrollBar()->value());
        dbp[int(EditorView::ScrollPoint::MetaData)] =
            QPoint(m_metadata->horizontalScrollBar()->value(),
                   m_metadata->verticalScrollBar()->value());
        dbp[int(EditorView::ScrollPoint::DecodeStr)] =
            QPoint(m_txtDecode->horizontalScrollBar()->value(),
                   m_txtDecode->verticalScrollBar()->value());
    }

    if (cur == nullptr) {
        return;
    }

    m_editorLock.lockForWrite();

    m_curConnections << connect(cur, &EditorView::sigOnFill, this,
                                &MainWindow::on_fill);
    m_curConnections << connect(cur, &EditorView::sigOnCutHex, this,
                                &MainWindow::on_cuthex);
    m_curConnections << connect(cur, &EditorView::sigOnDelete, this,
                                &MainWindow::on_delete);
    m_curConnections << connect(cur, &EditorView::sigOnCopyHex, this,
                                &MainWindow::on_copyhex);
    m_curConnections << connect(cur, &EditorView::sigOnCutFile, this,
                                &MainWindow::on_cutfile);
    m_curConnections << connect(cur, &EditorView::sigOnBookMark, this,
                                &MainWindow::on_bookmark);
    m_curConnections << connect(cur, &EditorView::sigOnEncoding, this,
                                &MainWindow::on_encoding);
    m_curConnections << connect(cur, &EditorView::sigOnCheckSum, this,
                                &MainWindow::on_checksum);
    m_curConnections << connect(cur, &EditorView::sigOnCopyFile, this,
                                &MainWindow::on_copyfile);
    m_curConnections << connect(cur, &EditorView::sigOnFindFile, this,
                                &MainWindow::on_findfile);
    m_curConnections << connect(cur, &EditorView::sigOnDiff, this,
                                &MainWindow::on_compare);
    m_curConnections << connect(cur, &EditorView::sigOnGoToLine, this,
                                &MainWindow::on_gotoline);
    m_curConnections << connect(cur, &EditorView::sigOnMetadata, this, [this] {
        auto *hexeditor = currentHexView();
        if (hexeditor == nullptr || hexeditor->documentBytes() <= 0) {
            return;
        }
        if (hexeditor->hasSelection()) {
            on_metadata();
        } else {
            on_metadataedit();
        }
    });
    m_curConnections << connect(cur, &EditorView::sigOnPasteHex, this,
                                &MainWindow::on_pastehex);
    m_curConnections << connect(cur, &EditorView::sigOnPasteFile, this,
                                &MainWindow::on_pastefile);
    m_curConnections << connect(cur, &EditorView::sigOnAddress, this,
                                &MainWindow::on_baseAddr);
    m_curConnections << connect(cur, &EditorView::sigOnHexWidth, this,
                                &MainWindow::on_hexWidth);

    auto hexeditor = cur->hexEditor();
    m_curConnections << connect(hexeditor, &QHexView::sigOnViewModeChanged,
                                this, &MainWindow::updateTextMode);
    updateTextMode();
    m_curConnections << connect(hexeditor,
                                &QHexView::sigOnCursorLocationChanged, this,
                                &MainWindow::on_locChanged);
    m_curConnections << connect(hexeditor,
                                &QHexView::sigOnCursorSelectionChanged, this,
                                &MainWindow::on_selectionChanged);
    m_curConnections << connect(hexeditor, &QHexView::sigOnEditableAreaClicked,
                                this, &MainWindow::on_editableAreaClicked);
    m_curConnections << connect(hexeditor, &QHexView::sigOnInsertionModeChanged,
                                this, &MainWindow::updateOverwriteIndicator);
    m_curConnections << connect(
        hexeditor, &QHexView::sigOnCanUndoChanged, this, [this](bool b) {
            m_toolBtneditors[ToolButtonIndex::UNDO_ACTION]->setEnabled(b);
        });
    m_curConnections << connect(
        hexeditor, &QHexView::sigOnCanRedoChanged, this, [this](bool b) {
            m_toolBtneditors[ToolButtonIndex::REDO_ACTION]->setEnabled(b);
        });
    m_curConnections << connect(
        hexeditor, &QHexView::sigOnDocumentSaved, this, [this](bool b) {
            const auto &icon = b ? m_infoSaved : m_infoUnsaved;
            m_iSaved->setIcon(icon);
            m_sSaved->setIcon(icon);
            if (b) {
                auto cur = currentEditor();
                if (cur) {
                    auto fn = cur->fileNameUrl();
                    m_sSaved->setToolTip(fn.url());
                    updateWindowTitle(cur);
                }
            }
        });
    m_curConnections << connect(
        hexeditor, &QHexView::sigOnDocumentKeepSize, this, [this](bool b) {
            const auto &icon = b ? m_infoCannotOver : m_infoCanOver;
            m_iCanOver->setIcon(icon);
            m_sCanOver->setIcon(icon);
        });
    m_curConnections << connect(
        hexeditor, &QHexView::sigOnDocumentLockedFile, this, [this](bool b) {
            const auto &icon = b ? m_infoLock : m_infoUnLock;
            m_iLocked->setIcon(icon);
            m_sLocked->setIcon(icon);
        });
    m_curConnections << connect(
        hexeditor, &QHexView::sigOnCopyLimitRaised, this, [this] {
            Toast::toast(this,
                         ThemeManager::instance().standardPixmap(
                             ThemeManager::StandardIcon::Copy),
                         tr("The copy limit has been reached"));
        });
    m_curConnections << connect(
        hexeditor, &QHexView::sigOnScaleRateChanged, this, [this] {
            auto hexeditor = qobject_cast<QHexView *>(QObject::sender());
            Q_ASSERT(hexeditor);
            Toast::toast(this,
                         ThemeManager::instance().standardPixmap(
                             ThemeManager::StandardIcon::Scale),
                         QString::number(hexeditor->scaleRate() * 100) +
                             QStringLiteral("%"));
        });
    m_curConnections << connect(
        hexeditor, &QHexView::sigOnInputTextHitLimit, this, [this]() {
            auto hexeditor = qobject_cast<QHexView *>(QObject::sender());
            constexpr auto count = 3;
            constexpr auto interval = 200;
            QPixmap icon;

            if (hexeditor->isLocked()) {
                blinkWidget(m_iLocked, count, interval);
                blinkWidget(m_sLocked, count, interval);
                icon = m_pixLock;
            } else if (hexeditor->isKeepSize()) {
                blinkWidget(m_iCanOver, count, interval);
                blinkWidget(m_sCanOver, count, interval);
                icon = m_pixCannotOver;
            } else {
                blinkWidget(m_iReadWrite, count, interval);
                blinkWidget(m_sReadWrite, count, interval);
                icon = m_pixReadonly;
            }

            QTimer::singleShot(0, this, [icon, this]() {
                Toast::toast(this, icon,
                             tr("Permission restricted. Please adjust"));
            });
        });

    auto menu = m_toolBtneditors[EDITOR_WINS]->menu();
    const auto as = menu->actions();
    for (const auto &a : as) {
        auto id = a->property("__ID__").toString();
        if (id.isEmpty()) {
            continue;
        }
        a->setEnabled(cur->isWingEditorViewEnabled(id));
    }

    m_curConnections << connect(
        hexeditor, &QHexView::sigOnDocumentContentsChanged, this, [this] {
            m_numberView.clear();
            updateNumberTable(false);
        });

    auto doc = hexeditor->document().get();
    m_aShowMetabg->setChecked(doc->metabgVisible());
    m_aShowMetafg->setChecked(doc->metafgVisible());
    m_aShowMetaComment->setChecked(doc->metaCommentVisible());
    m_curConnections << connect(doc, &QHexDocument::sigOnMetaBgVisibleChanged,
                                m_aShowMetabg, &QAction::setChecked);
    m_curConnections << connect(doc, &QHexDocument::sigOnMetaFgVisibleChanged,
                                m_aShowMetafg, &QAction::setChecked);
    m_curConnections << connect(doc,
                                &QHexDocument::sigOnMetaCommentVisibleChanged,
                                m_aShowMetaComment, &QAction::setChecked);

    auto icon = hexeditor->isReadOnly() ? m_infoReadonly : m_infoWriteable;
    m_iReadWrite->setIcon(icon);
    m_sReadWrite->setIcon(icon);
    const auto access =
        hexeditor->isReadOnly() ? tr("Read-only") : tr("Read/write");
    m_iReadWrite->setToolTip(access);
    m_iReadWrite->setAccessibleName(access);
    m_sReadWrite->setToolTip(access);
    m_sReadWrite->setAccessibleName(access);

    loadFindResult(cur);
    m_bookMarkModel->setDocument(doc);
    m_metadataModel->setDocument(doc);

    auto header = m_hash->verticalHeader();
    const auto &headerV = cur->checkSumVisible();
    auto total = headerV.size();
    for (int i = 0; i < total; ++i) {
        header->setSectionHidden(i, !headerV[i]);
    }
    m_hashModel->updateCheckSumData(cur->checkSumResult());

    auto &plgsys = PluginSystem::instance();
    plgsys.setSwitchingContext(true);
    for (const auto &menu : std::as_const(m_hexContextMenu)) {
        menu->setProperty("__CONTEXT__", quintptr(cur->editorContext()));
    }
    plgsys.setSwitchingContext(false);

    m_undoView->setStack(doc->undoStack());

    m_curEditor = cur;
    hexeditor->getStatus();
    updateStringDec();

    if (old) {
        // reload new scroll offset
        QTimer::singleShot(0, this, [this, cur]() {
            auto &dbp = cur->scrollPoints();
            auto p = dbp[int(EditorView::ScrollPoint::FindResult)];
            m_findresult->horizontalScrollBar()->setValue(p.x());
            m_findresult->verticalScrollBar()->setValue(p.y());

            p = dbp[int(EditorView::ScrollPoint::CheckSum)];
            m_hash->horizontalScrollBar()->setValue(p.x());
            m_hash->verticalScrollBar()->setValue(p.y());

            p = dbp[int(EditorView::ScrollPoint::UndoStack)];
            m_undoView->horizontalScrollBar()->setValue(p.x());
            m_undoView->verticalScrollBar()->setValue(p.y());

            p = dbp[int(EditorView::ScrollPoint::BookMark)];
            m_bookMark->horizontalScrollBar()->setValue(p.x());
            m_bookMark->verticalScrollBar()->setValue(p.y());

            p = dbp[int(EditorView::ScrollPoint::MetaData)];
            m_metadata->horizontalScrollBar()->setValue(p.x());
            m_metadata->verticalScrollBar()->setValue(p.y());

            p = dbp[int(EditorView::ScrollPoint::DecodeStr)];
            m_txtDecode->horizontalScrollBar()->setValue(p.x());
            m_txtDecode->verticalScrollBar()->setValue(p.y());
        });
    }

    PluginSystem::instance().dispatchFileSwitchedEvent(
        cur->fileNameUrl(), (old ? old->fileNameUrl() : QUrl()));

    m_editorLock.unlock();
}

void MainWindow::updateWindowTitle(EditorView *view) {
    static auto title = tr("WingHexExplorer");
    QString path;
    if (view) {
        auto fn = view->fileNameUrl();
        if (view->isExtensionFile()) {
            path = fn.authority() + fn.path();
        } else {
            path = fn.fileName();
        }

        auto idx = view->cloneIndex();
        if (idx >= 0) {
            path += QString::number(idx + 1)
                        .prepend(QStringLiteral(" ["))
                        .append(']');
        }
    }
    if (path.isEmpty()) {
        this->setWindowTitle(title);
    } else {
        this->setWindowTitle(title + QStringLiteral(" - ") + path);
    }
}

void MainWindow::loadFindResult(EditorView *view) {
    auto &result = view->findResult();
    m_findResultModel->updateData(result);
    m_findEncoding.value(result.encoding)->setChecked(true);
}

void MainWindow::openFiles(const QStringList &files) {
    auto status = showStatus(tr("Opening..."));
    QStringList errof;
    for (const auto &file : files) {
        bool isWs;
        const auto result =
            AppManager::instance()->openFile(file, true, true, &isWs);
        if (result != ErrFile::Success && result != ErrFile::AlreadyOpened) {
            errof.append(file);
        }
    }

    show();
    raise();
    activateWindow();

    status.finish();
    if (!errof.isEmpty()) {
        QMessageBox::critical(
            this, tr("Error"),
            tr("Could not open the following file. Check that it exists and "
               "that you have permission to read it:") +
                QStringLiteral("\n") + errof.join('\n'));
    }
}

ErrFile MainWindow::openFile(const QString &file, EditorView **editor) {
    auto e = findEditorView(QUrl::fromLocalFile(file));
    if (e) {
        m_lastusedpath = Utilities::getAbsoluteDirPath(file);
        if (editor) {
            *editor = e;
        }
        return ErrFile::AlreadyOpened;
    }

    // ok, going on
    if (!newOpenFileSafeCheck()) {
        return ErrFile::Error;
    }

    QFileInfo finfo(file);
    auto filename = finfo.absoluteFilePath();

    auto ev = std::make_unique<EditorView>(this);
    auto res = ev->openFile(filename);

    if (res != ErrFile::Success) {
        return res;
    }

    auto *view = installOpenedEditor(ev.release());
    if (!view) {
        return ErrFile::Error;
    }
    m_lastusedpath = finfo.absolutePath();
    if (editor) {
        *editor = view;
    }
    return ErrFile::Success;
}

ErrFile MainWindow::openExtFile(const QString &ext, const QString &file,
                                EditorView **editor) {
    if (PluginSystem::instance().isDevelopmentDeviceStopping(ext)) {
        return ErrFile::DevNotFound;
    }
    auto e = findEditorView(WingHex::deviceUrl(ext, file));
    if (e) {
        if (editor) {
            *editor = e;
        }
        return ErrFile::AlreadyOpened;
    }

    auto ev = std::make_unique<EditorView>(this);
    auto res = ev->openExtFile(ext, file);

    if (res != ErrFile::Success) {
        return res;
    }

    auto *view = installOpenedEditor(ev.release());
    if (!view) {
        return ErrFile::Error;
    }
    if (editor) {
        *editor = view;
    }
    return ErrFile::Success;
}

ErrFile MainWindow::openWorkSpace(const QString &file, EditorView **editor) {
    // different from other common files
    WorkSpaceData workspace;
    QString error;
    if (!WorkSpaceManager::loadWorkSpace(file, workspace, &error)) {
        Logger::warning(error);
        return ErrFile::InvalidFormat;
    }
    const auto fName = workspace.file;
    if (!fName.isValid()) {
        return ErrFile::InvalidFormat;
    }

    auto p = findEditorView(fName);
    if (p) {
        m_lastusedpath = Utilities::getAbsoluteDirPath(file);
        if (editor) {
            *editor = p;
        }
        return ErrFile::AlreadyOpened;
    }

    // ok, going on
    if (!newOpenFileSafeCheck()) {
        return ErrFile::Error;
    }

    QFileInfo finfo(file);
    auto filename = finfo.absoluteFilePath();

    auto ev = std::make_unique<EditorView>(this);
    auto res = ev->openWorkSpace(filename, workspace);

    bool failed = (res != ErrFile::Success && res != ErrFile::WorkSpaceUnSaved);
    if (failed) {
        return res;
    }

    const QPointer<EditorView> view(installOpenedEditor(ev.release()));
    if (!view) {
        return ErrFile::Error;
    }

    if (res == ErrFile::WorkSpaceUnSaved) {
        QMessageBox::warning(
            this, qAppName(),
            tr("File fingerprint match failed. Please verify whether the file "
               "you opened has been modified externally."));
    }
    if (!view || !view->isDocumentOpen()) {
        return ErrFile::Error;
    }
    m_lastusedpath = finfo.absolutePath();
    if (editor) {
        *editor = view;
    }
    return ErrFile::Success;
}

ErrFile MainWindow::saveEditor(EditorView *editor, const QString &filename,
                               bool isExport, bool forceWorkspace) {
    if (!editor || !editor->isDocumentOpen()) {
        return ErrFile::Error;
    }

    const QPointer<EditorView> view(
        editor->isCloneFile() ? editor->cloneParent() : editor);
    Q_ASSERT(view);
    editor = view;
    auto isNewFile = editor->isNewFile();
    if (isNewFile && filename.isEmpty()) {
        return ErrFile::IsNewFile;
    }

    auto url = editor->fileNameUrl();
    QString newName;
    if (filename.isEmpty()) {
        if (url.isLocalFile()) {
            if (!EditorView::isNewFileUrl(url)) {
                newName = url.toLocalFile();
            }
        } else {
            static QRegularExpression regex(QStringLiteral("[/*?:<>|\"\\\\]"));
            newName = QString(url.authority() + url.path())
                          .replace(regex, QStringLiteral("_"));
            if (!m_lastusedpath.isEmpty()) {
                newName.prepend(QDir::separator()).prepend(m_lastusedpath);
            }
        }
    } else {
        newName = filename;
    }

    QString workspace = editor->workSpaceName();
    const bool chooseWorkspace =
        forceWorkspace || (workspace.isEmpty() && editor->change2WorkSpace());
    if (!view || !view->isDocumentOpen()) {
        return ErrFile::Error;
    }
    if (chooseWorkspace) {
        const auto status = showStatus(tr("Choose a workspace location"));
        QString curFile = newName + PROEXT;
        auto wsfile = QFileDialog::getSaveFileName(
            this, tr("Save workspace"), curFile,
            tr("WingHex workspaces (*.wingpro)"), nullptr, fileDialogOptions());
        if (wsfile.isEmpty()) {
            return ErrFile::UnSaved;
        }
        if (!view || !view->isDocumentOpen()) {
            return ErrFile::Error;
        }
        workspace = wsfile;
    }

    const auto status = showStatus(isExport ? tr("Exporting...")
                                   : forceWorkspace && filename.isEmpty()
                                       ? tr("Converting to workspace...")
                                       : tr("Saving..."));
    const auto fileType = getEditorViewFileType(editor);
    auto ret = editor->save(workspace, filename, isExport,
                            forceWorkspace
                                ? EditorView::SaveWorkSpaceAttr::ForceWorkSpace
                                : EditorView::SaveWorkSpaceAttr::AutoWorkSpace);
    if (ret == ErrFile::Success) {
        PluginSystem::instance().dispatchFileSavedEvent(
            view && view->isDocumentOpen() ? getEditorViewFileType(view)
                                           : fileType,
            QUrl::fromLocalFile(newName), url, isExport);
    }
    return ret;
}

ErrFile MainWindow::closeEditor(EditorView *editor, bool force) {
    if (!editor || !editor->isDocumentOpen() ||
        m_closingEditors.contains(editor)) {
        return ErrFile::Error;
    }

    m_closingEditors.insert(editor);
    const auto closing =
        qScopeGuard([this, editor] { m_closingEditors.remove(editor); });
    const QPointer<EditorView> view(editor);
    const auto fileName = editor->fileNameUrl();
    const auto fileType = getEditorViewFileType(editor);
    updateRecentFile(editor);
    auto r = editor->closeFile(force);
    if (!force && r != ErrFile::Success) {
        return r;
    }

    if (currentEditor() == editor) {
        m_editorLock.lockForWrite();
        m_curEditor = nullptr;
        m_editorLock.unlock();
    }

    auto &plgsys = PluginSystem::instance();
    if (view && view->isDocumentOpen()) {
        plgsys.cleanUpEditorViewHandle(view);
    }
    if (view && view->isDocumentOpen()) {
        view->closeDockWidget();
    }

    const auto &views = EditorView::instances();
    m_toolBtneditors[ToolButtonIndex::EDITOR_VIEWS]->setEnabled(views.size() !=
                                                                0);
    if (view) {
        adjustEditorFocus(view);
    }

    refreshOperationStatus();
    plgsys.dispatchFileClosedEvent(fileType, fileName);
    return ErrFile::Success;
}

void MainWindow::openScriptDocument(const QString &path, SplashDialog *splash) {
    createScriptDialog(splash);
    m_scriptDialog->openDocumentWithHistory(path);
    QTimer::singleShot(100, this, [this] { m_scriptDialog->raise(); });
}

IWingPlugin::FileType MainWindow::getEditorViewFileType(EditorView *view) {
    Q_ASSERT(view);

    switch (view->documentType()) {
    case EditorView::DocumentType::File:
        return IWingPlugin::FileType::File;
    case EditorView::DocumentType::Extension:
        return IWingPlugin::FileType::Extension;
    case EditorView::DocumentType::Cloned:
        return getEditorViewFileType(view->cloneParent());
        break;
    default:
        Q_ASSERT(false);
        break;
    }

    return IWingPlugin::FileType::Invalid;
}

void MainWindow::updateEditModeEnabled() {
    updateTextMode();
    refreshOperationStatus();
    auto editor = currentEditor();
    auto b = (editor != nullptr);
    for (const auto &item : std::as_const(m_editStateWidgets)) {
        item->setEnabled(b);
    }
    m_toolBtneditors[ToolButtonIndex::EDITOR_VIEWS]->setEnabled(b);

    if (b) {
        auto hexeditor = editor->hexEditor();
        auto doc = hexeditor->document();
        m_toolBtneditors[ToolButtonIndex::REDO_ACTION]->setEnabled(
            doc->canRedo());
        m_toolBtneditors[ToolButtonIndex::UNDO_ACTION]->setEnabled(
            doc->canUndo());
        m_editArea->setCursor(Qt::PointingHandCursor);
        m_lblloc->setCursor(Qt::PointingHandCursor);
        updateWindowTitle(editor);
    } else {
        auto &plgsys = PluginSystem::instance();
        plgsys.setSwitchingContext(true);
        for (const auto &menu : std::as_const(m_hexContextMenu)) {
            menu->setProperty("__CONTEXT__", {});
        }
        plgsys.setSwitchingContext(false);
        updateStringDec();
        m_findResultModel->reset();
        m_bookMarkModel->setDocument(nullptr);
        m_metadataModel->setDocument(nullptr);
        m_hashModel->clearData();
        m_txtDecode->clear();
        m_aDelBookMark->setEnabled(false);
        m_aDelMetaData->setEnabled(false);
        m_undoView->setStack(nullptr);

        m_lblloc->setText(QStringLiteral("(0,0)"));
        m_lblsellen->setText(QStringLiteral("0 - 0x0"));
        m_numsitem->clear();
        on_editableAreaClicked(QHexRenderer::Areas::ExtraArea);
        m_editArea->unsetCursor();
        m_lblloc->unsetCursor();
        updateWindowTitle(nullptr);
    }
}

void MainWindow::setCurrentHexEditorScale(qreal rate) {
    auto hexeditor = currentHexView();
    if (hexeditor == nullptr) {
        return;
    }
    hexeditor->setScaleRate(rate);
}

EditorView *MainWindow::currentEditor() {
    if (QThread::currentThread() != this->thread()) {
        m_editorLock.lockForRead();
        auto ret = m_curEditor;
        m_editorLock.unlock();
        return ret;
    }
    return m_curEditor;
}

void MainWindow::adjustEditorFocus(EditorView *closedEditor) {
    if (m_dock->focusedDockWidget() == closedEditor) {
        const auto &views = EditorView::instances();
        if (!views.isEmpty()) {
            for (const auto &ev : views) {
                if (ev != closedEditor && ev->isCurrentTab()) {
                    ev->setFocus();
                }
            }
        }
    }
}

void MainWindow::saveTableContent(QAbstractItemModel *model) {
    if (!model || model->rowCount() == 0) {
        Toast::toast(this,
                     ThemeManager::instance().standardPixmap(
                         ThemeManager::StandardIcon::Save),
                     tr("There is nothing to save"));
        return;
    }

    auto status = showStatus(tr("Choose an export location"));
    QString selFilter;
    auto filename = QFileDialog::getSaveFileName(
        this, tr("Please select the file save location"), m_lastusedpath,
        QStringLiteral("Json (*.json);;CSV (*.csv)"), &selFilter,
        fileDialogOptions());
    if (filename.isEmpty()) {
        return;
    }

    status.setText(tr("Exporting..."));
    if (selFilter.startsWith(QStringLiteral("Json"))) {
        QJsonArray jsonData;

        // Add header row
        QStringList headers;
        for (int col = 0; col < model->columnCount(); ++col) {
            headers.append(model->headerData(col, Qt::Horizontal, Qt::UserRole)
                               .toString());
        }

        // Add data rows
        for (int row = 0; row < model->rowCount(); ++row) {
            QJsonObject rowData;
            for (int col = 0; col < model->columnCount(); ++col) {
                QModelIndex index = model->index(row, col);
                rowData.insert(headers.at(col), model->data(index).toString());
            }
            jsonData.append(rowData);
        }

        // Create JSON document
        QJsonDocument jsonDocument(jsonData);

        // Write to file
        QFile file(filename);
        if (!file.open(QFile::WriteOnly | QFile::Text)) {
            status.finish();
            QMessageBox::critical(
                this, tr("Error"),
                tr("You do not have permission to access this file."));
            return;
        }

        file.write(jsonDocument.toJson(QJsonDocument::Indented));
        file.close();
    } else {
        QFile file(filename);
        if (!file.open(QFile::WriteOnly | QFile::Text)) {
            status.finish();
            QMessageBox::critical(
                this, tr("Error"),
                tr("You do not have permission to access this file."));
            return;
        }

        QTextStream stream(&file);

        // Write headers
        QStringList headers;
        for (int col = 0; col < model->columnCount(); ++col) {
            auto content =
                model->headerData(col, Qt::Horizontal, Qt::UserRole).toString();
            content.prepend('"').append('"');
            headers << content;
        }
        stream << headers.join(',') << Qt::endl;

        // Write data rows
        for (int row = 0; row < model->rowCount(); ++row) {
            QStringList rowData;
            for (int col = 0; col < model->columnCount(); ++col) {
                QModelIndex index = model->index(row, col);
                auto content = model->data(index).toString();
                content.prepend('"').append('"');
                rowData << content;
            }
            stream << rowData.join(',') << Qt::endl;
        }

        file.close();
    }

    Toast::toast(this,
                 ThemeManager::instance().standardPixmap(
                     ThemeManager::StandardIcon::Save),
                 tr("File saved"));
}

void MainWindow::updateNumberTable(bool force) {
    if (!m_numshowtable->isVisible()) {
        return;
    }

    auto hexeditor = currentHexView();
    if (hexeditor == nullptr) {
        return;
    }

    const auto offset = hexeditor->currentOffset();
    if (!force && m_numberView == hexeditor && m_numberOffset == offset) {
        return;
    }
    m_numberView = hexeditor;
    m_numberOffset = offset;

    const auto bytes =
        hexeditor->document()->read(offset, NumberTableReadLimit);
    using Index = NumShowModel::NumTableIndex;
    auto &model = *m_numsitem;
    updateIntegerPreview<quint8>(model, bytes, m_islittle, m_unsignedHex,
                                 Index::Byte, Index::Char);
    updateIntegerPreview<quint16>(model, bytes, m_islittle, m_unsignedHex,
                                  Index::Ushort, Index::Short);
    const auto bits32 = updateIntegerPreview<quint32>(
        model, bytes, m_islittle, m_unsignedHex, Index::Uint32, Index::Int32);
    const auto bits64 = updateIntegerPreview<quint64>(
        model, bytes, m_islittle, m_unsignedHex, Index::Uint64, Index::Int64);
    updateFloatPreview<float>(model, bytes.size(), bits32, Index::Float32);
    updateFloatPreview<double>(model, bytes.size(), bits64, Index::Double64);

    QStringDecoder utf16(m_islittle ? QStringDecoder::Utf16LE
                                    : QStringDecoder::Utf16BE);
    QStringDecoder utf32(m_islittle ? QStringDecoder::Utf32LE
                                    : QStringDecoder::Utf32BE);
    model.setNumData(Index::ASCII_STR, QString::fromLatin1(bytes));
    model.setNumData(Index::UTF8_STR, QString::fromUtf8(bytes));
    model.setNumData(Index::UTF16_STR, utf16.decode(bytes));
    model.setNumData(Index::UTF32_STR, utf32.decode(bytes));

    // A failed script callback can deactivate its plugin and remove rows.
    const auto rows = m_numberTableRows;
    for (int i = 0; i < rows.size(); ++i) {
        const auto value = rows.at(i).formatter(bytes, m_islittle);
        if (!rows.isSharedWith(m_numberTableRows)) {
            m_numberView = nullptr;
            return;
        }
        model.setCustomNumData(i, value);
    }
}

void MainWindow::updateStringDec(bool notifyPlugins) {
    auto *view = currentHexView();
    auto &plugins = PluginSystem::instance();
    if (!view) {
        m_txtDecode->setWindowTitle(tr("Decoded text"));
        if (notifyPlugins) {
            plugins.dispatchSelectionChangedEvent({}, false);
        }
        return;
    }

    const auto length = view->currentSelectionLength();
    m_lblsellen->setText(QStringLiteral("%1 - 0x%2")
                             .arg(length)
                             .arg(QString::number(length, 16).toUpper()));

    const bool visible = m_txtDecode->isVisible();
    const bool dispatch = notifyPlugins && plugins.hasSelectionListeners();
    if (!visible && !dispatch) {
        return;
    }
    const auto *cursor = view->cursor();
    const bool preview =
        cursor->hasPreviewSelection() &&
        cursor->previewSelectionMode() != QHexCursor::SelectionRemove;
    const bool decode =
        visible &&
        length <= SettingManager::instance().decodeStrlimit() * 1024 * 1024;
    QByteArrayList buffer;
    if (length && (decode || dispatch)) {
        if (preview) {
            buffer.append(view->previewSelectedBytes());
        } else {
            buffer = view->selectedBytes();
        }
    }

    if (visible) {
        const auto enc = view->renderer()->stringEncoding();
        m_txtDecode->setWindowTitle(tr("Decoded text") + QStringLiteral(" (") +
                                    Utilities::stringEncodingName(enc) +
                                    QStringLiteral(")"));
        m_txtDecode->clear();
        if (!decode) {
            m_txtDecode->insertHtml(
                QStringLiteral("<font color='red'>%1</font><br />")
                    .arg(tr("Decode limit reached")));
        } else if (!buffer.isEmpty()) {
            auto text = m_txtDecode->textCursor();
            text.beginEditBlock();
            const auto total = buffer.size();
            for (qsizetype i = 0; i < total; ++i) {
                if (!preview) {
                    text.insertHtml(
                        QStringLiteral(
                            "<font color='gold'>[ %1 / %2 ]</font><br />")
                            .arg(i + 1)
                            .arg(total));
                }
                text.insertText(Utilities::decodingString(buffer.at(i), enc));
                text.insertText(QStringLiteral("\n"));
            }
            text.endEditBlock();
        }
    }
    if (dispatch) {
        plugins.dispatchSelectionChangedEvent(buffer, preview);
    }
}

void MainWindow::updateUI() {
    // SplashDialog pumps progress between startup phases. Pumping the whole
    // queue for each hidden control/page repeatedly polishes partial layouts.
    if (!m_initializing) {
        QApplication::processEvents();
    }
}

void MainWindow::createScriptDialog(SplashDialog *d) {
    if (m_scriptDialog == nullptr) {
        QPointer<SplashDialog> splash(d ? d : new SplashDialog(this));
        splash->setInfoText(tr("Initializing script editor"));

        m_scriptDialog = new ScriptingDialog(
            ScriptingDialog::CloseBehavior::HideWithOpenEditors, this);
        connect(m_scriptDialog, &ScriptingDialog::sigOnSettingsRequested, this,
                &MainWindow::showSettingsPage);
        connect(m_scriptDialog, &ScriptingDialog::destroyed, this,
                [this]() { m_scriptDialog = nullptr; });
        m_scriptDialog->initConsole();

        // A caller-supplied startup splash belongs to AppManager. Closing it
        // here would lose progress/lifetime tracking while more files open.
        if (!d && splash) {
            splash->finish();
        }
    }
    m_scriptDialog->show();
    m_scriptDialog->raise();
}

void MainWindow::updateOverwriteIndicator() {
    bool underline = false;
    auto view = currentHexView();
    if (view) {
        underline = view->cursor()->insertionMode() == QHexCursor::InsertMode;
    }
    auto font = m_editArea->font();
    font.setUnderline(underline);
    m_editArea->setFont(font);
}

QHexView *MainWindow::currentHexView() {
    auto editor = currentEditor();
    if (editor == nullptr) {
        return nullptr;
    }
    return editor->hexEditor();
}

void MainWindow::loadCacheIcon() {
    auto &theme = ThemeManager::instance();
    m_infoSaved = theme.standardIcon(ThemeManager::StandardIcon::Saved);
    m_infoUnsaved = theme.standardIcon(ThemeManager::StandardIcon::Unsaved);

    m_infoWriteable = theme.standardIcon(ThemeManager::StandardIcon::Writable);
    m_infoReadonly = theme.standardIcon(ThemeManager::StandardIcon::ReadOnly);

    m_infoUnLock = theme.standardIcon(ThemeManager::StandardIcon::Unlocked);
    m_infoLock = theme.standardIcon(ThemeManager::StandardIcon::Locked);

    m_infoCanOver =
        theme.standardIcon(ThemeManager::StandardIcon::OverwriteAllowed);
    m_infoCannotOver =
        theme.standardIcon(ThemeManager::StandardIcon::OverwriteForbidden);

    m_pixLock = theme.standardPixmap(ThemeManager::StandardIcon::Locked);
    m_pixReadonly = theme.standardPixmap(ThemeManager::StandardIcon::ReadOnly);

    m_pixCanOver =
        theme.standardPixmap(ThemeManager::StandardIcon::OverwriteAllowed);
    m_pixCannotOver =
        theme.standardPixmap(ThemeManager::StandardIcon::OverwriteForbidden);
}

QMessageBox::StandardButton MainWindow::saveRequest() {
    const auto status = showStatus(tr("Review unsaved changes"));
    auto ret = QMessageBox::warning(
        this, qAppName(),
        tr("Save changes to the modified files and workspaces?"),
        QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel);
    return ret;
}

bool MainWindow::reportErrFileError(ErrFile err, const QPixmap &toastIcon,
                                    const QString &okMsg,
                                    const QString &errMsg) {
    switch (err) {
    case WingHex::UnSaved:
    case ErrFile::WorkSpaceUnSaved:
        // these flags are no need to report with GUI
        break;
    case ErrFile::Success: {
        if (!okMsg.isEmpty()) {
            Toast::toast(this, toastIcon, okMsg);
        }
        return true;
    } break;
    case WingHex::AlreadyOpened: {
        Toast::toast(this,
                     ThemeManager::instance().standardPixmap(
                         ThemeManager::StandardIcon::File),
                     tr("This file is already open"));
        return true;
    } break;
    case WingHex::DevNotFound: {
        QMessageBox::critical(this, tr("Error"), tr("No devices found."));
    } break;
    case WingHex::Permission: {
        QMessageBox::critical(
            this, tr("Error"),
            tr("You do not have permission to access this file."));
    } break;
    case WingHex::NotExist: {
        QMessageBox::critical(this, tr("Error"),
                              tr("The file does not exist."));
    } break;
    case WingHex::IsNewFile: {
        QMessageBox::critical(this, tr("Error"),
                              tr("Could not save the workspace."));
    } break;
    case WingHex::InvalidFormat: {
        QMessageBox::critical(this, tr("Error"), tr("Unsupported file format"));
    } break;
    case WingHex::TooManyOpenedFile: {
        QMessageBox::critical(this, tr("Error"),
                              tr("Too many files are open."));
    } break;
    case WingHex::NotAllowedInNoneGUIThread:
    case WingHex::ClonedFile:
    case WingHex::Error: {
        auto e = QMetaEnum::fromType<ErrFile>();
        if (errMsg.isEmpty()) {
            QMessageBox::critical(this, tr("Error"),
                                  tr("An unknown error occurred.") +
                                      QStringLiteral(" - ") +
                                      QString::fromLatin1(e.valueToKey(err)));
        } else {
            QMessageBox::critical(this, tr("Error"),
                                  errMsg + QStringLiteral(" - ") +
                                      QString::fromLatin1(e.valueToKey(err)));
        }
        break;
    } break;
    }

    return false;
}

void MainWindow::addRecentFile(EditorView *editor, const QString &fileName,
                               bool isWorkspace) {
    RecentFileManager::RecentInfo info;
    info.url = QUrl::fromLocalFile(fileName);
    info.isWorkSpace = isWorkspace;
    if (editor) {
        info.lastUseEncoding = editor->stringEncoding();
        editor->setTabToolTip(RecentHistory::getDisplayTooltip(info, false));
    }
    m_recentmanager->addRecentFile(info);
}

void MainWindow::updateRecentFile(EditorView *editor) {
    Q_ASSERT(editor);
    if (editor->isCloneFile()) {
        return;
    }
    RecentFileManager::RecentInfo info;

    if (editor->isWorkSpace()) {
        info.url = QUrl::fromLocalFile(editor->workSpaceName());
        info.isWorkSpace = true;
    } else {
        info.url = editor->fileNameUrl();
        info.isWorkSpace = false;
    }

    auto sv = editor->scrollHexViewValue();
    info.scroll = sv;
    auto cp = editor->cursorPosValue();
    info.cursorRow = cp.first;
    info.cursorCol = cp.second;
    info.view = editor->currentView();
    info.lastUseEncoding = editor->stringEncoding();
    info.lineWidth = editor->hexLineWidth();
    m_recentmanager->updateRecentFile(info);
}

ads::CDockAreaWidget *MainWindow::editorViewArea() const {
    return m_dock->centralWidget()->dockAreaWidget();
}

void MainWindow::restoreLayout(const QByteArray &layout) {
    const auto status = showStatus(tr("Restoring layout..."));
    updateUI();

    const auto &views = EditorView::instances();
    if (views.isEmpty()) {
        m_dock->restoreState(layout);
    } else {
        auto curEditor = m_curEditor;
        if (curEditor) {
            auto notSameContainer = std::any_of(
                views.begin(), views.end(), [curEditor](EditorView *view) {
                    return curEditor->dockAreaWidget() !=
                           view->dockAreaWidget();
                });
            if (notSameContainer) {
                auto ret = QMessageBox::warning(
                    this, qAppName(),
                    tr("The editing views are not in the same area. Restoring "
                       "the layout will disrupt the current simultaneous "
                       "editing view arrangement. After restoration, they will "
                       "be merged. Confirm to proceed?"),
                    QMessageBox::Yes | QMessageBox::No);
                if (ret == QMessageBox::No) {
                    return;
                }
            }
        }

        // remove temperaily
        QSet<EditorView *> hiddenView;
        for (const auto &view : views) {
            if (view->isClosed()) {
                hiddenView.insert(view);
            }
            m_dock->removeDockWidget(view);
        }

        m_dock->restoreState(layout);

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
}

void MainWindow::resumeCloseAfterBackgroundStop() {
    if (m_backgroundCloseState == BackgroundCloseState::Stopping &&
        !ScriptMachine::instance().isRunning(ScriptMachine::Background)) {
        m_backgroundCloseState = BackgroundCloseState::Ready;
        QTimer::singleShot(0, this, &QWidget::close);
    }
}

void MainWindow::closeEvent(QCloseEvent *event) {
    if (m_backgroundCloseState == BackgroundCloseState::Stopping) {
        event->ignore();
        return;
    }
    auto &sm = ScriptMachine::instance();
    if (sm.hasPluginSession()) {
        if (ScriptingDialog::requestStop(sm, this) && sm.isPluginStopping()) {
            connect(&sm, &ScriptMachine::sigOnPluginSessionStopped, this,
                    &QWidget::close, Qt::SingleShotConnection);
        }
        event->ignore();
        return;
    }
    const bool approved = m_backgroundCloseState == BackgroundCloseState::Ready;
    m_backgroundCloseState = BackgroundCloseState::Idle;
    if (!approved) {
        // Check plugin and scripting-dialog vetoes before asking to stop tasks.
        if (!m_scriptEnvironment->requestClose()) {
            event->ignore();
            return;
        }
        if (m_scriptDialog) {
            if (!m_scriptDialog->about2Close()) {
                event->ignore();
                return;
            }
            sm.abortDbgScript();
            m_scriptDialog->close();
        }
        if (sm.isRunning(ScriptMachine::Interactive) ||
            sm.isRunning(ScriptMachine::Background)) {
            const auto result = QMessageBox::warning(
                this, qAppName(), tr("A script is still running. Exit anyway?"),
                QMessageBox::Yes | QMessageBox::No);
            if (result == QMessageBox::No) {
                event->ignore();
                return;
            }
            sm.abortScript(ScriptMachine::Interactive);
        }
    }
    if (sm.isRunning(ScriptMachine::Background)) {
        m_backgroundCloseState = BackgroundCloseState::Stopping;
        sm.abortScript(ScriptMachine::Background);
        // Return to the caller so a yielded script's modal input can unwind.
        // The task notification resumes closing only after cleanup completes.
        event->ignore();
        return;
    }

    const auto &views = EditorView::instances();
    if (!try2CloseHexViews(views)) {
        event->ignore();
        return;
    }

    auto &set = SettingManager::instance();
    set.setDockLayout(m_dock->saveState());
    if (m_recentmanager->isDirty()) {
        set.setRecentFiles(m_recentmanager->saveRecent());
    }
    set.setLastUsedPath(m_lastusedpath);

    QMainWindow::closeEvent(event);
    Q_EMIT sigOnClosed();
}

void MainWindow::showEvent(QShowEvent *event) {
    QMainWindow::showEvent(event);
    static bool firstInit = true;
    if (firstInit) {
        PluginSystem::instance().dispatchAppReadyEvent();
        firstInit = false;
    }
    if (!isMinimized()) {
        Q_EMIT sigOnWindowShown();
    }
}

void MainWindow::showPluginDefinitionWarning() {
    if (QCoreApplication::closingDown()) {
        return;
    }
    if (!isVisible() || isMinimized()) {
        connect(this, &MainWindow::sigOnWindowShown, this,
                &MainWindow::showPluginDefinitionWarning,
                Qt::ConnectionType(Qt::QueuedConnection | Qt::UniqueConnection |
                                   Qt::SingleShotConnection));
        return;
    }

    Toast::toast(
        this,
        ThemeManager::instance().standardPixmap(WingHex::StandardIcon::Luau),
        tr("Luau plugin definition loading failed. See the Qt log "
           "for details."));
}

void MainWindow::mousePressEvent(QMouseEvent *event) {
    if (event->modifiers() == Qt::NoModifier) {
        auto key = event->button();
        if (key == Qt::XButton1 || key == Qt::XButton2) {
            auto view = currentEditor();
            if (view) {
                view->switchViewStackLoop(key == Qt::XButton2);
            }
            event->ignore();
        }
    }
    QMainWindow::mousePressEvent(event);
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event) {
    Q_UNUSED(watched);
    if (isVisible()) {
        switch (event->type()) {
        case QEvent::Shortcut: {
            auto e = reinterpret_cast<QShortcutEvent *>(event);
            if (m_scriptConsole) {
                if (m_scriptConsole->hasFocus()) {
                    auto k = e->key()[0];
                    QKeyEvent ev(QEvent::KeyPress, k.key(),
                                 k.keyboardModifiers());
                    m_scriptConsole->processKeyEvent(&ev);
                    return true;
                }
            }
        } break;
        case QEvent::Show: {
            if (watched == m_bgScriptOutput) {
                m_hlAnim->stop();
            } else if (watched == m_scriptConsole) {
                m_console->setIcon({});
            } else if (watched == m_numshowtable) {
                updateNumberTable(false);
            } else if (watched == m_txtDecode) {
                updateStringDec();
            }
        } break;
        case QEvent::Hide: {
            if (watched == m_scriptConsole) {
                if (ScriptMachine::instance().isRunning(
                        ScriptMachine::Interactive)) {
                    m_console->setIcon(ThemeManager::instance().standardIcon(
                        ThemeManager::StandardIcon::DebugRun));
                }
            }
        } break;
        case QEvent::MouseButtonDblClick: {
            if (watched == m_sLocked) {
                on_togglelocked();
                return true;
            } else if (watched == m_sCanOver) {
                on_toggleover();
                return true;
            } else if (watched == m_editArea) {
                auto hex = currentHexView();
                if (hex) {
                    hex->cursor()->switchInsertionMode();
                }
                return true;
            } else if (watched == m_lblloc) {
                auto hex = currentHexView();
                if (hex) {
                    hex->ensureCurrentLineVisible();
                }
                return true;
            }
        } break;
        case QEvent::Wheel: {
            if (watched == m_editArea) {
                auto hex = currentHexView();
                if (hex) {
                    hex->toggleArea();
                }
                return true;
            }
        } break;
        default:
            break;
        }
    }
    return QMainWindow::eventFilter(watched, event);
}

EditorSaveResult MainWindow::saveDocument(EditorView *editor, bool saveAs) {
    using Status = EditorSaveResult::Status;
    Q_ASSERT(editor && editor->isDocumentOpen());
    const QPointer<EditorView> view(
        editor->isCloneFile() ? editor->cloneParent() : editor);
    const bool isNewFile = view->isNewFile();
    saveAs = saveAs || isNewFile;
    QString filename;
    if (saveAs) {
        const auto status = showStatus(tr("Choose a save location"));
        const auto lastPath = isNewFile || view->isExtensionFile()
                                  ? m_lastusedpath
                                  : view->fileNameUrl().toLocalFile();
        filename = QFileDialog::getSaveFileName(
            this, tr("Please select the file save location"), lastPath, {},
            nullptr, fileDialogOptions());
        if (filename.isEmpty()) {
            return {Status::Cancelled, tr("No file path was selected.")};
        }
        if (!view || !view->isDocumentOpen()) {
            return {Status::Failed, tr("The document was closed.")};
        }
    }

    const bool wasWorkspace = view->isWorkSpace();
    const auto result =
        saveEditor(view, filename, false, saveAs && wasWorkspace);
    switch (result) {
    case ErrFile::UnSaved:
        return {Status::Cancelled, tr("No workspace path was selected.")};
    case ErrFile::Success:
        if (view && view->isDocumentOpen()) {
            const auto workspace = view->workSpaceName();
            if (!workspace.isEmpty() && (saveAs || !wasWorkspace)) {
                addRecentFile(view, workspace, true);
            } else if (saveAs) {
                addRecentFile(view, filename, false);
            }
        }
        return {};
    case ErrFile::Error:
        if (!view || !view->isDocumentOpen()) {
            return {Status::Failed, tr("The document was closed.")};
        }
        return {Status::Failed, tr("Could not save the file.")};
    case ErrFile::WorkSpaceUnSaved:
        return {Status::Failed, tr("Could not save the workspace.")};
    case ErrFile::NotExist:
        return {Status::Failed, tr("The file does not exist.")};
    case ErrFile::DevNotFound:
        return {Status::Failed, tr("No devices found.")};
    case ErrFile::InvalidFormat:
        return {Status::Failed, tr("Unsupported file format")};
    case ErrFile::Permission:
        return {Status::Failed, tr("Could not write the file.")};
    default:
        return {Status::Failed, tr("Could not save the file.")};
    }
}

void MainWindow::reportSaveResult(const EditorSaveResult &result) {
    if (result) {
        Toast::toast(this,
                     ThemeManager::instance().standardPixmap(
                         ThemeManager::StandardIcon::Save),
                     tr("File saved."));
    } else if (result.status == EditorSaveResult::Status::Failed) {
        QMessageBox::critical(this, qAppName(), result.reason.toHtmlEscaped());
    }
}

EditorSaveResult MainWindow::saveAndClose(EditorView *view) {
    const QPointer<EditorView> editor(view);
    if (!editor->isDocumentOpen()) {
        return {};
    }
    const auto result = saveDocument(view);
    if (result && editor && editor->isDocumentOpen()) {
        closeEditor(editor, true);
    }
    return result;
}

void MainWindow::discardAndClose(EditorView *view) {
    if (view->isDocumentOpen()) {
        closeEditor(view, true);
    }
}
