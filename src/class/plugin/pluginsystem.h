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

#ifndef PLUGINSYSTEM_H
#define PLUGINSYSTEM_H

#include <memory>
#include <optional>

#include <QAction>
#include <QDir>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QMenu>
#include <QObject>
#include <QPointer>
#include <QQueue>
#include <QSet>
#include <QSharedPointer>
#include <QStringView>
#include <QVariant>

#include "lua.h"

#include "QWingRibbon/ribbonbuttongroup.h"
#include "QWingRibbon/ribbontabcontent.h"
#include "WingPlugin/iwingdevice.h"
#include "WingPlugin/iwingplugin.h"
#include "WingPlugin/settingpage.h"
#include "WingPlugin/wingplugincalls_p.h"

#include "control/editorview.h"
#include "luau/plugin/scriptpluginpackage.h"
#include "luau/runtime/scriptdocumentregistry.h"

using namespace WingHex;

class LuauDebugger;
class MainWindow;

// Public slots form the plugin API.
class PluginSystem : public QObject {
    Q_OBJECT
    friend class PluginDocumentHostProbe;
    friend class PluginLoader;

public:
    enum class PluginStatus : int {
        Valid,
        SDKVersion,
        InvalidPlugin,
        InvalidID,
        DupID,
        LackDependencies,
        CertNotPassed,
        Blocked,
        InitFailed
    };
    Q_ENUM(PluginStatus)

    struct DependencyMap {
        using Map = QList<QList<int>>;
        Map host; // all dependencies
        Map dep;  // all plugins depend on it
    };

    struct BlockInfo {
        PluginStatus status;
        PluginInfo info;
    };

private:
    class DocumentHandlePool {
        friend class PluginDocumentHostProbe;

    public:
        int acquire();
        void release(int handle);

    private:
        int m_nextId = 0;
        QQueue<int> m_releasedIds;
    };

    struct PluginFileContext {
        explicit PluginFileContext(QSharedPointer<DocumentHandlePool> pool);
        ~PluginFileContext();

        const int fid;
        QPointer<EditorView> view;

    private:
        QSharedPointer<DocumentHandlePool> m_handlePool;
        Q_DISABLE_COPY_MOVE(PluginFileContext)
    };

    struct PluginFile {
        QVector<QSharedPointer<PluginFileContext>> contexts;
        int currentFID = -1;

        QVector<QSharedPointer<PluginFileContext>>::const_iterator
        findHandle(int handle) const;
    };

    struct ViewBind {
        QList<IWingPlugin *> linkedplg;
        QList<QPair<QUndoCommand *, IWingPlugin *>> undoStackPlg;

        inline ~ViewBind() {
            if (!undoStackPlg.isEmpty()) {
                delete undoStackPlg.first().first;
            }
            undoStackPlg.clear();
        }
    };

    struct PluginUiRegistration {
        struct RibbonGroup {
            QPointer<RibbonTabContent> tab;
            QPointer<RibbonButtonGroup> group;
        };

        QList<RibbonGroup> ribbonGroups;
        QList<QPointer<QAction>> actions;
    };

    struct DevelopmentPluginSession;

public:
    static PluginSystem &instance();

    void setMainWindow(MainWindow *win);
    QWidget *mainWindow() const;

    void loadAllPlugins();
    void destory();
    bool doneRegisterScriptService();

public:
    ScriptPluginResult
    startDevelopmentPlugin(std::shared_ptr<ScriptPluginPackage> package,
                           LuauDebugger *debugger);
    ScriptPluginResult
    stopDevelopmentPlugin(bool discardDeviceDocuments = false);
    bool hasDevelopmentDeviceDocuments() const;
    bool isDevelopmentDeviceStopping(const QString &id) const;
    bool hasDevelopmentPlugin() const;
    bool developmentPluginHandledServiceCall() const;
    IWingPluginBase *developmentPlugin() const;

public:
    QList<IWingPlugin *> plugins() const;
    IWingPlugin *plugin(qsizetype index) const;

    QList<IWingDevice *> devices() const;
    IWingDevice *device(qsizetype index) const;

    void cleanUpEditorViewHandle(EditorView *view);

    IWingDevice *ext2Device(const QString &ext);

    void installAPI(lua_State *L);
    void deactivatePlugin(IWingPluginBase *plugin);
    void installPluginAPI(lua_State *L, WingHex::IWingPluginBase *plugin);

public:
    bool hasSelectionListeners() const;
    void dispatchSelectionChangedEvent(const QByteArrayList &selections,
                                       bool isPreview);
    void dispatchCursorPositionChangedEvent(const QHexPosition &pos);
    void dispatchFileOpenedEvent(IWingPlugin::FileType type,
                                 const QUrl &newfileName);
    void dispatchFileClosedEvent(IWingPlugin::FileType type,
                                 const QUrl &fileName);
    void dispatchFileSavedEvent(IWingPlugin::FileType type,
                                const QUrl &newfileName,
                                const QUrl &oldfileName, bool isExported);
    void dispatchFileSwitchedEvent(const QUrl &newfileName,
                                   const QUrl &oldfileName);
    void dispatchAppReadyEvent();
    void dispatchPluginFileOpenedEvent(IWingPlugin *plg,
                                       IWingPlugin::FileType type,
                                       const QUrl &fileName, int id);
    void dispatchPluginFileClosedEvent(IWingPlugin *plg,
                                       IWingPlugin::FileType type,
                                       const QUrl &fileName, int id);
    bool dispatchAppClosingEvent();

    void dispatchHexEditorViewPaintEvent(QPainter *painter, QWidget *w,
                                         HexEditorContext *palette);

public:
    // Snapshot and release access in the caller's live Lua context only.
    QSet<int> scriptHandles(lua_State *L) const;
    void cleanScriptHandles(lua_State *L, const QSet<int> &handles);

    qsizetype pluginAPICount() const;

public:
    PluginInfo getPluginInfo(IWingPluginBase *plg) const;

    QString getPluginID(IWingPluginBase *plg) const;

    static QString getPUID(IWingPluginBase *p);

private:
    WingHex::IWingPluginBase *serviceHost(QStringView id) const;
    QSharedPointer<PluginFileContext> takeHandle(IWingPlugin *plg, int handle);
    bool releaseHandle(IWingPlugin *plg, int handle);

    void releasePluginView(IWingPlugin *plg, EditorView *view);
    QList<IWingPlugin *> boundPluginsForView(EditorView *view) const;

    EditorView *getCurrentPluginView(IWingPlugin *plg);

    EditorView *handle2EditorView(IWingPlugin *plg, int handle);

    int acquireDocumentHandle(IWingPlugin *plg, EditorView *view,
                              bool select = true);

private:
    PluginInfo parsePluginMetadata(const QJsonObject &meta, bool isScript);

    PluginStatus checkPluginMetadata(const PluginInfo &meta);

    void retranslateMetadata(IWingPluginBase *plg, PluginInfo &meta);

    void printErrorSummary(const QList<BlockInfo> &info);

private:
    void registerEvents(IWingPlugin *plugin,
                        IWingPlugin::RegisteredEvents events);

    void registerHexContextMenu(IWingPlugin *plugin, QMenu *menu);

    void applyFunctionTables(QObject *plg);
    void cleanUpPluginHandles(IWingPlugin *plg);

    bool isPluginLoaded(const WingDependency &d);

    bool isPluginLoaded(const QString &id);

    bool checkThreadAff();

    static QString packLogMessage(const char *header, const QString &msg);

    EditorView *pluginCurrentEditor(IWingPlugin *plg) const;

    QSharedPointer<PluginFileContext> pluginContextById(IWingPlugin *plg,
                                                        int fid) const;

    QSharedPointer<PluginFileContext>
    currentPluginContext(IWingPlugin *plg) const;

    QUndoCommand *currentUndoCmd(EditorView *view);

private:
    bool loadPlugin(IWingPlugin *p, PluginInfo &meta,
                    const std::optional<QDir> &setdir);
    bool loadPlugin(IWingDevice *p, PluginInfo &meta,
                    const std::optional<QDir> &setdir);

    void pollDevelopmentPlugin();
    void notifyAppReady(IWingPlugin *plugin);
    void removePluginEvents(IWingPlugin *plugin);
    void deactivatePluginDependents(IWingPluginBase *plugin);
    void removeNumberTableItems(IWingPluginBase *plugin);

private:
    void registerRibbonTools(const QList<WingRibbonToolBoxInfo> &tools,
                             IWingPluginBase *owner);
    void registerSettingPages(IWingPlugin *plugin,
                              const QList<SettingPage *> &pages);
    void
    registerPluginDockWidgets(const QList<WingDockWidgetInfo> &dockWidgets);
    void detachPluginUi(IWingPluginBase *plugin);

public:
    // fpr crash checking
    QString currentLoadingPlugin() const;

    const QList<BlockInfo> &blockedPlugins() const;
    const QList<BlockInfo> &blockedDevPlugins() const;

    DependencyMap generatePluginsDepMap() const;

    void setSwitchingContext(bool newSwitchingContext);

signals:
    void sigOnDevelopmentPluginChanged();
    void sigOnDevelopmentPluginStopped(const QString &error);
    void sigOnPluginLoading(const QString &plgName);

private:
    PluginSystem();
    ~PluginSystem();

    // IWingPluginBase API
public slots:
    void toast(const QObject *sender, const QPixmap &icon,
               const QString &message);

    // logging
    void logTrace(const QObject *sender, const QString &message);
    void logDebug(const QObject *sender, const QString &message);
    void logInfo(const QObject *sender, const QString &message);
    void logWarn(const QObject *sender, const QString &message);
    void logError(const QObject *sender, const QString &message);
    bool raiseDockWidget(const QObject *sender, QWidget *w);

    WingHex::AppTheme currentAppTheme(const QObject *sender);
    QIcon standardIcon(const QObject *sender, WingHex::StandardIcon icon);
    QPixmap appAuthorPixmap(const QObject *sender);
    QPixmap standardPixmap(const QObject *sender, WingHex::StandardIcon icon);
    QByteArray standardIconData(const QObject *sender,
                                WingHex::StandardIcon icon);

public slots:
    void msgAboutQt(const QObject *sender, QWidget *parent,
                    const QString &title);
    QMessageBox::StandardButton
    msgInformation(const QObject *sender, QWidget *parent, const QString &title,
                   const QString &text, QMessageBox::StandardButtons buttons,
                   QMessageBox::StandardButton defaultButton);
    QMessageBox::StandardButton
    msgQuestion(const QObject *sender, QWidget *parent, const QString &title,
                const QString &text, QMessageBox::StandardButtons buttons,
                QMessageBox::StandardButton defaultButton);
    QMessageBox::StandardButton
    msgWarning(const QObject *sender, QWidget *parent, const QString &title,
               const QString &text, QMessageBox::StandardButtons buttons,
               QMessageBox::StandardButton defaultButton);
    QMessageBox::StandardButton
    msgCritical(const QObject *sender, QWidget *parent, const QString &title,
                const QString &text, QMessageBox::StandardButtons buttons,
                QMessageBox::StandardButton defaultButton);
    void msgAbout(const QObject *sender, QWidget *parent, const QString &title,
                  const QString &text);
    QMessageBox::StandardButton
    msgbox(const QObject *sender, QWidget *parent, QMessageBox::Icon icon,
           const QString &title, const QString &text,
           QMessageBox::StandardButtons buttons,
           QMessageBox::StandardButton defaultButton);

public slots:
    QString dlgGetText(const QObject *sender, QWidget *parent,
                       const QString &title, const QString &label,
                       QLineEdit::EchoMode echo, const QString &text, bool *ok,
                       Qt::InputMethodHints inputMethodHints);
    QString dlgGetMultiLineText(const QObject *sender, QWidget *parent,
                                const QString &title, const QString &label,
                                const QString &text, bool *ok,
                                Qt::InputMethodHints inputMethodHints);
    QString dlgGetItem(const QObject *sender, QWidget *parent,
                       const QString &title, const QString &label,
                       const QStringList &items, int current, bool editable,
                       bool *ok, Qt::InputMethodHints inputMethodHints);
    int dlgGetInt(const QObject *sender, QWidget *parent, const QString &title,
                  const QString &label, int value, int minValue, int maxValue,
                  int step, bool *ok);
    double dlgGetDouble(const QObject *sender, QWidget *parent,
                        const QString &title, const QString &label,
                        double value, double minValue, double maxValue,
                        int decimals, bool *ok, double step);

public slots:
    QString dlgGetExistingDirectory(const QObject *sender, QWidget *parent,
                                    const QString &caption, const QString &dir,
                                    QFileDialog::Options options);
    QString dlgGetOpenFileName(const QObject *sender, QWidget *parent,
                               const QString &caption, const QString &dir,
                               const QString &filter, QString *selectedFilter,
                               QFileDialog::Options options);
    QStringList dlgGetOpenFileNames(const QObject *sender, QWidget *parent,
                                    const QString &caption, const QString &dir,
                                    const QString &filter,
                                    QString *selectedFilter,
                                    QFileDialog::Options options);
    QString dlgGetSaveFileName(const QObject *sender, QWidget *parent,
                               const QString &caption, const QString &dir,
                               const QString &filter, QString *selectedFilter,
                               QFileDialog::Options options);

    QColor dlgGetColor(const QObject *sender, const QString &caption,
                       QWidget *parent);

    // IWingPlugin API
public slots:
    bool existsServiceHost(const QObject *sender, const QString &puid);

    bool invokeServiceImpl(const QObject *sender, const QString &puid,
                           const WingHex::MetaCallInfo &infos);

    bool isCurrentDocEditing(const QObject *sender);

    QUrl currentDocFile(const QObject *sender);
    QString currentDocFileName(const QObject *sender);
    QUrl currentDocWorkSpace(const QObject *sender);
    QString currentDocWorkSpaceName(const QObject *sender);

public slots:
    // document
    bool isReadOnly(const QObject *sender);

    bool isInsertionMode(const QObject *sender);

    bool isKeepSize(const QObject *sender);

    bool isLocked(const QObject *sender);

    qsizetype documentLines(const QObject *sender);

    qsizetype documentBytes(const QObject *sender);

    WingHex::HexPosition currentPos(const QObject *sender);

    qsizetype currentRow(const QObject *sender);

    qsizetype currentColumn(const QObject *sender);

    qsizetype currentOffset(const QObject *sender);

    qsizetype selectedLength(const QObject *sender);

    QByteArray selectedBytes(const QObject *sender, qsizetype index);

    QByteArrayList selectionBytes(const QObject *sender);

    WingHex::HexPosition selectionStart(const QObject *sender, qsizetype index);

    WingHex::HexPosition selectionEnd(const QObject *sender, qsizetype index);

    qsizetype selectionLength(const QObject *sender, qsizetype index);

    qsizetype selectionCount(const QObject *sender);

    bool stringVisible(const QObject *sender);

    bool addressVisible(const QObject *sender);

    bool headerVisible(const QObject *sender);

    quintptr addressBase(const QObject *sender);

    bool isModified(const QObject *sender);

    qint8 readInt8(const QObject *sender, qsizetype offset);

    qint16 readInt16(const QObject *sender, qsizetype offset);

    qint32 readInt32(const QObject *sender, qsizetype offset);

    qint64 readInt64(const QObject *sender, qsizetype offset);

    quint8 readUInt8(const QObject *sender, qsizetype offset);

    quint16 readUInt16(const QObject *sender, qsizetype offset);

    quint32 readUInt32(const QObject *sender, qsizetype offset);

    quint64 readUInt64(const QObject *sender, qsizetype offset);

    float readFloat(const QObject *sender, qsizetype offset);

    double readDouble(const QObject *sender, qsizetype offset);

    QString readString(const QObject *sender, qsizetype offset,
                       const QString &encoding);

    QByteArray readBytes(const QObject *sender, qsizetype offset,
                         qsizetype count);

    WingHex::SearchPage findStrings(const QObject *sender,
                                    const WingHex::StringsQuery &query);
    WingHex::SearchPage findString(const QObject *sender,
                                   const WingHex::StringQuery &query);
    WingHex::SearchPage findRegex(const QObject *sender,
                                  const WingHex::RegexQuery &query);
    WingHex::SearchPage findPattern(const QObject *sender,
                                    const WingHex::BinaryPatternQuery &query);
    WingHex::SearchPage findNumeric(const QObject *sender,
                                    const WingHex::NumericQuery &query);
    qsizetype findNext(const QObject *sender, qsizetype begin,
                       const QByteArray &ba);

    qsizetype findPrevious(const QObject *sender, qsizetype begin,
                           const QByteArray &ba);

    WingHex::MetadataInfo metadataInfo(const QObject *caller, qsizetype offset);
    WingHex::MetadataInfo metadataInfoByIndex(const QObject *sender,
                                              qsizetype index);
    qint64 bookMarkCount(const QObject *sender);
    qint64 bookMarkPos(const QObject *sender, qsizetype index);
    qint64 metadataCount(const QObject *sender);

    QString bookMarkComment(const QObject *sender, qsizetype pos);

    bool existBookMark(const QObject *sender, qsizetype pos);

    // document
    bool switchDocument(const QObject *sender, int handle);

    bool raiseDocument(const QObject *sender, int handle);

    bool setLockedFile(const QObject *sender, bool b);

    bool setKeepSize(const QObject *sender, bool b);

    bool setStringVisible(const QObject *sender, bool b);

    bool setAddressVisible(const QObject *sender, bool b);

    bool setHeaderVisible(const QObject *sender, bool b);

    bool setAddressBase(const QObject *sender, quintptr base);

    bool beginMarco(const QObject *sender, const QString &txt);

    bool endMarco(const QObject *sender);

    bool isMacroEmpty(const QObject *sender);

    bool resetMarco(const QObject *sender);

    bool writeInt8(const QObject *sender, qsizetype offset, qint8 value);

    bool writeInt16(const QObject *sender, qsizetype offset, qint16 value);

    bool writeInt32(const QObject *sender, qsizetype offset, qint32 value);

    bool writeInt64(const QObject *sender, qsizetype offset, qint64 value);

    bool writeUInt8(const QObject *sender, qsizetype offset, quint8 value);

    bool writeUInt16(const QObject *sender, qsizetype offset, quint16 value);

    bool writeUInt32(const QObject *sender, qsizetype offset, quint32 value);

    bool writeUInt64(const QObject *sender, qsizetype offset, quint64 value);

    bool writeFloat(const QObject *sender, qsizetype offset, float value);

    bool writeDouble(const QObject *sender, qsizetype offset, double value);

    bool writeString(const QObject *sender, qsizetype offset,
                     const QString &value, const QString &encoding);

    bool writeBytes(const QObject *sender, qsizetype offset,
                    const QByteArray &data);

    bool insertInt8(const QObject *sender, qsizetype offset, qint8 value);

    bool insertInt16(const QObject *sender, qsizetype offset, qint16 value);

    bool insertInt32(const QObject *sender, qsizetype offset, qint32 value);

    bool insertInt64(const QObject *sender, qsizetype offset, qint64 value);

    bool insertUInt8(const QObject *sender, qsizetype offset, quint8 value);

    bool insertUInt16(const QObject *sender, qsizetype offset, quint16 value);

    bool insertUInt32(const QObject *sender, qsizetype offset, quint32 value);

    bool insertUInt64(const QObject *sender, qsizetype offset, quint64 value);

    bool insertFloat(const QObject *sender, qsizetype offset, float value);

    bool insertDouble(const QObject *sender, qsizetype offset, double value);

    bool insertString(const QObject *sender, qsizetype offset,
                      const QString &value, const QString &encoding);

    bool insertBytes(const QObject *sender, qsizetype offset,
                     const QByteArray &data);

    bool appendInt8(const QObject *sender, qint8 value);

    bool appendInt16(const QObject *sender, qint16 value);

    bool appendInt32(const QObject *sender, qint32 value);

    bool appendInt64(const QObject *sender, qint64 value);

    bool appendUInt8(const QObject *sender, quint8 value);

    bool appendUInt16(const QObject *sender, quint16 value);

    bool appendUInt32(const QObject *sender, quint32 value);

    bool appendUInt64(const QObject *sender, quint64 value);

    bool appendFloat(const QObject *sender, float value);

    bool appendDouble(const QObject *sender, double value);

    bool appendString(const QObject *sender, const QString &value,
                      const QString &encoding);

    bool appendBytes(const QObject *sender, const QByteArray &data);

    bool removeBytes(const QObject *sender, qsizetype offset, qsizetype len);

    // cursor
    bool moveTo(const QObject *sender, qsizetype line, qsizetype column,
                int nibbleindex, bool clearSelection);

    bool moveTo(const QObject *sender, qsizetype offset, bool clearSelection);

    bool select(const QObject *sender, qsizetype offset, qsizetype length,
                WingHex::SelectionMode mode);

    bool setInsertionMode(const QObject *sender, bool isinsert);

    bool metadata(const QObject *sender, qsizetype begin, qsizetype length,
                  const QColor &fgcolor, const QColor &bgcolor,
                  const QString &comment);

    bool removeMetadata(const QObject *sender, qsizetype offset);

    bool clearMetadata(const QObject *sender);

    bool setMetaVisible(const QObject *sender, bool b);

    bool setMetafgVisible(const QObject *sender, bool b);

    bool setMetabgVisible(const QObject *sender, bool b);

    bool setMetaCommentVisible(const QObject *sender, bool b);

public slots:
    // mainwindow
    int openFile(const QObject *sender, const QUrl &file);
    int closeFile(const QObject *sender, int handle, bool force);
    int closeFileHandle(const QObject *sender, int handle);

    int openCurrent(const QObject *sender);
    int closeCurrent(const QObject *sender);

    WingHex::DocumentInfo documentInfo(const QObject *sender, int handle);

    bool isFileOpened(const QObject *sender, int handle);
    QList<QUrl> openedFiles(const QObject *sender);
    QList<QUrl> allOpenedFiles(const QObject *sender);

public slots:
    // bookmark
    bool addBookMark(const QObject *sender, qsizetype pos,
                     const QString &comment);

    bool modBookMark(const QObject *sender, qsizetype pos,
                     const QString &comment);

    bool removeBookMark(const QObject *sender, qsizetype pos);

    bool clearBookMark(const QObject *sender);

    WingHex::IWingPlugin *checkPluginAndReport(const QObject *sender,
                                               const char *func);

private:
    enum class DocumentUrlType { Invalid, File, Workspace, Device };
    static DocumentUrlType documentUrlType(const QUrl &file);

    int openDocument(const QUrl &file, EditorView **editor);
    int closeDocument(EditorView *view, bool force);

private:
    WingPluginCallsCorePrivate m_api;

private:
    MainWindow *m_win = nullptr;
    // Dependency order; unload in reverse order.
    QList<IWingPluginBase *> m_loadedPlugins;
    // Disabled objects retained until unload (e.g. devices used by editors).
    QSet<IWingPluginBase *> m_inactivePlugins;
    QHash<IWingPluginBase *, PluginInfo> m_pinfos;
    QHash<QWidget *, ads::CDockWidget *> m_raisedw;

    QHash<IWingPluginBase *, PluginUiRegistration> m_pluginUiRegistrations;
    std::unique_ptr<DevelopmentPluginSession> m_developmentSession;

    QStringList m_enabledExtIDs;
    QStringList m_enabledDevIDs;
    QList<BlockInfo> m_blkplgs;
    QList<BlockInfo> m_blkdevs;

    QMap<IWingPlugin::RegisteredEvent, QList<QPointer<IWingPlugin>>> m_evplgs;

    QHash<IWingPlugin *, PluginFile> m_plgviewMap;
    QHash<EditorView *, ViewBind> m_viewBindings;

    // Contexts keep the pool alive and return IDs after their last reference.
    QSharedPointer<DocumentHandlePool> m_documentHandlePool =
        QSharedPointer<DocumentHandlePool>::create();

    QString m_preLoadedPlg;
    // Weak VM index for snapshots and cleanup of callback-local handles.
    QHash<lua_State *, std::weak_ptr<ScriptDocumentRegistry>>
        m_scriptDocumentRegistries;
    bool m_appReady = false;
    bool m_unloading = false;
    bool m_switchingContext = false;

private:
    QString m_curLoadingPlg;

    Q_DISABLE_COPY_MOVE(PluginSystem)

    // QObject interface
public:
    virtual bool eventFilter(QObject *watched, QEvent *event) override;
};

#endif // PLUGINSYSTEM_H
