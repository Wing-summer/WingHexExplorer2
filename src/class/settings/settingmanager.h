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

#ifndef SETTINGMANAGER_H
#define SETTINGMANAGER_H

#include <QByteArray>
#include <QFont>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>

#include "class/diff/diffconstants.h"
#include "class/file/recentfilemanager.h"

class SettingManager : public QObject {
    Q_OBJECT

public:
    enum Setting {
        None = 0,
        App = 1,
        Plugin = 2,
        Editor = 4,
        Script = 8,
        Other = 16,
        Diff = 32,
        All = App | Plugin | Editor | Script | Other | Diff
    };
    Q_DECLARE_FLAGS(Settings, Setting)

public:
    static SettingManager &instance();
    virtual ~SettingManager();

public:
    void reset(Settings cat);

public:
    static bool canConfigurePluginSystem();
    static bool canConfigurePlugins();
    static bool canConfigureAdminPlugins();
    static bool canConfigureDeviceExtensions();
    static bool canConfigureAdminScripts();
    static bool isLogLevelForced();

public:
    QByteArray dockLayout() const;
    int themeID() const;
    QString defaultLang() const;
    bool enablePlgInRoot() const;
    int appfontSize() const;
    int editorfontSize() const;
    int editorHexLineWidth() const;
    int editorPayloadMemoryMiB() const;
    bool editorShowcol() const;
    bool editorShowtext() const;
    qsizetype copylimit() const;
    qsizetype decodeStrlimit() const;
    Qt::WindowState defaultWinState() const;

    QList<RecentFileManager::RecentInfo> recentHexFiles() const;
    bool enablePlugin() const;
    bool pluginSystemEnabled() const;
    bool ordinaryPluginsEnabled() const;
    bool deviceExtensionsEnabled() const;
    bool userScriptsAllowed() const;

    bool editorShowHeader() const;
    bool editorCursorSync() const;
    QString appFontFamily() const;
    QList<RecentFileManager::RecentInfo> recentScriptFiles() const;
    QList<RecentFileManager::RecentInfo> recentScriptProjects() const;

    QStringList usrHideCats() const;
    QStringList sysHideCats() const;

    QString lastUsedPath() const;
    QString lastUsedScriptPath() const;
    QByteArray scriptDockLayout() const;
    bool useNativeFileDialog() const;
    bool useNativeTitleBar() const;
    int logLevel() const;
    bool allowUsrScriptInRoot() const;
    bool scriptEnabled() const;
    bool dontUseSplash() const;
    bool checkUpdate() const;
    qsizetype logCount() const;

    bool scriptFileEnableOverwrite() const;
    bool scriptFileSystemWrite() const;

    QStringList enabledExtPlugins() const;
    QStringList enabledDevPlugins() const;

    quint64 diffFileLimit() const;
    quint64 diffMemoryLimit() const;
    quint64 diffDetailLimit() const;
    bool diffPrecise() const;
    bool diffVertical() const;
    bool diffSyncScroll() const;
    bool diffSyncCursor() const;

    QByteArray settingsLayout() const;
    QByteArray settingsScriptLayout() const;

    QStringList watchExpressions() const;
    bool findStrDecShow() const;
    QVector<bool> metaHeaderHidden() const;

public slots:
    void setThemeID(int newThemeID);
    void setDockLayout(const QByteArray &newDockLayout);
    void setDefaultLang(const QString &newDefaultLang);
    void setEnablePlgInRoot(bool newEnablePlgInRoot);
    void setAppfontSize(int newAppfontSize);
    void setEditorfontSize(int newEditorfontSize);
    void setEditorHexLineWidth(int newEditorHexLineWidth);
    void setEditorPayloadMemoryMiB(int value);
    void setEditorShowcol(bool newEditorShowcol);
    void setEditorShowtext(bool newEditorShowtext);
    void setEditorCursorSync(bool newEditorCursorSync);
    void setCopylimit(qsizetype newCopylimit);
    void setDecodeStrlimit(qsizetype newDecodeStrlimit);
    void setDefaultWinState(Qt::WindowState newDefaultWinState);
    void
    setRecentFiles(const QList<RecentFileManager::RecentInfo> &newRecentFiles);
    void setEnablePlugin(bool newEnablePlugin);
    void setEditorShowHeader(bool newEditorShowAddr);
    void setAppFontFamily(const QString &newAppFontFamily);
    void setRecentScriptProjects(
        const QList<RecentFileManager::RecentInfo> &projects);
    void setRecentScriptFiles(
        const QList<RecentFileManager::RecentInfo> &newRecentScriptFiles);
    void setSysHideCats(const QStringList &newSysHideCats);
    void setUsrHideCats(const QStringList &newUsrHideCats);
    void setLastUsedPath(const QString &newLastUsedPath);
    void setLastUsedScriptPath(const QString &newLastUsedPath);
    void setScriptDockLayout(const QByteArray &newScriptDockLayout);
    void setUseNativeFileDialog(bool newUseNativeFileDialog);
    void setUseNativeTitleBar(bool newUseNativeTitleBar);
    void setLogLevel(int newLogLevel);
    void setAllowUsrScriptInRoot(bool newAllowUsrScriptInRoot);
    void setScriptEnabled(bool newScriptEnabled);
    void setDontUseSplash(bool newDontUseSplash);
    void setCheckUpdate(bool newCheckUpdate);
    void setLogCount(qsizetype newLogCount);

    void setEnabledExtPlugins(const QStringList &newEnabledPlugins);
    void setEnabledDevPlugins(const QStringList &newEnabledDevPlugins);

    void setDiffFileLimit(quint64 value);
    void setDiffMemoryLimit(quint64 value);
    void setDiffDetailLimit(quint64 value);
    void setDiffPrecise(bool value);
    void setDiffVertical(bool value);
    void setDiffSyncScroll(bool value);
    void setDiffSyncCursor(bool value);

    void setSettingsLayout(const QByteArray &newSetLayout);
    void setSettingsScriptLayout(const QByteArray &newSetScriptLayout);
    void setWatchExpressions(const QStringList &newWatchExpressions);
    void setFindStrDecShow(bool newFindStrDecShow);
    void setMetaHeaderHidden(const QVector<bool> &newMetaHeaderHidden);

    void setScriptFileEnableOverwrite(bool b);
    void setScriptFileSystemWrite(bool b);

public:
    void checkWriteableAndWarn();

    QStringList readPluginRule(const QByteArray &data,
                               const QStringList &defaultValue);
    QByteArray savePluginRule(const QStringList &rules);

signals:
    void sigOnDiffSettingsChanged();
    void sigOnEditorFontSizeChanged(int v);
    void sigOnDecodeStrLimitChanged(int v);
    void sigOnCopyLimitChanged(int v);
    void sigOnHexCursorSync(bool b);

    void sigOnLogLevelChanged();

private:
    SettingManager();

    void load();
    void __reset(Settings cat);

    QList<RecentFileManager::RecentInfo>
    getDataFromVarList(const QVariantList &varlist) const;
    QVariantList
    getVarList(const QList<RecentFileManager::RecentInfo> &infos) const;

    Q_DISABLE_COPY_MOVE(SettingManager)
private:
    quint64 m_diffFileLimit = WingDiff::Limits::DefaultFileSize;
    quint64 m_diffMemoryLimit = WingDiff::Limits::DefaultMemoryBudget;
    quint64 m_diffDetailLimit = WingDiff::Limits::DefaultDetailedRanges;
    bool m_diffPrecise = false;
    bool m_diffPreviews = true;
    bool m_diffVertical = false;
    bool m_diffSyncScroll = true;
    bool m_diffSyncCursor = true;

    int m_themeID = 0;
    int m_appfontSize = 18;
    int m_editorfontSize = 18;
    bool m_enablePlugin = true;
    bool m_enablePlgInRoot = false;

    QString m_defaultLang;
    QByteArray m_dockLayout;
    QByteArray m_scriptDockLayout;
    QByteArray m_setLayout;
    QByteArray m_setScriptLayout;
    QString m_appFontFamily;

    QStringList m_watchExpressions;

    int m_editorHexLineWidth = 16;
    int m_editorPayloadMemoryMiB = 16; // HexStorage::DefaultMemoryMiB
    bool m_editorShowHeader = true;
    bool m_editorShowcol = true;
    bool m_editorShowtext = true;
    bool m_editorCursorSync = true;

    qsizetype m_copylimit = 100;
    qsizetype m_decodeStrlimit = 10;

    QList<RecentFileManager::RecentInfo> m_recentHexFiles;
    QList<RecentFileManager::RecentInfo> m_recentScriptFiles;
    QList<RecentFileManager::RecentInfo> m_recentScriptProjects;
    Qt::WindowState m_defaultWinState = Qt::WindowMaximized;

    bool m_scriptEnabled = true;
    bool m_allowUsrScriptInRoot = false;
    QStringList m_usrHideCats;
    QStringList m_sysHideCats;

    QStringList m_enabledExtPlugins;
    QStringList m_enabledDevPlugins;
    QString m_lastUsedPath;
    QString m_lastUsedScriptPath;

    bool m_scriptFileEnableOverwrite = false;
    bool m_scriptFileSystemWrite = false;

    bool m_dontUseSplash = false;
    bool m_useNativeFileDialog = true;
    bool m_useNativeTitleBar = false;
    bool m_checkUpdate = false;
    int m_logLevel = 0;
    qsizetype m_logCount = 20;

    QVector<bool> m_metaHeaderHidden; // fixed size = 5
    bool m_findStrDecShow = true;

private:
    QFont m_defaultFont;
};

#endif // SETTINGMANAGER_H
