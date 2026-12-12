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

#include "settingmanager.h"

#include <QApplication>
#include <QDebug>
#include <QFileInfo>
#include <QMetaEnum>

#include "QHexView/document/buffer/qhexstorage.h"

#include "class/application/logger.h"
#include "class/util/environment.h"
#include "settings/settings.h"
#include "thememanager.h"
#include "utilities.h"

Q_GLOBAL_STATIC_WITH_ARGS(QString, DOCK_LAYOUT, ("dock.layout"))
Q_GLOBAL_STATIC_WITH_ARGS(QString, SCRIPT_DOCK_LAYOUT, ("script.layout"))
Q_GLOBAL_STATIC_WITH_ARGS(QString, APP_LASTUSED_PATH, ("app.lastusedpath"))
Q_GLOBAL_STATIC_WITH_ARGS(QString, APP_LASTUSED_SCRIPT_PATH,
                          ("app.script.lastusedpath"));
Q_GLOBAL_STATIC_WITH_ARGS(QString, SKIN_THEME, ("skin.theme"))
Q_GLOBAL_STATIC_WITH_ARGS(QString, APP_FONTFAMILY, ("app.fontfamily"))
Q_GLOBAL_STATIC_WITH_ARGS(QString, APP_FONTSIZE, ("app.fontsize"))
Q_GLOBAL_STATIC_WITH_ARGS(QString, APP_WINDOWSIZE, ("app.windowsize"))
Q_GLOBAL_STATIC_WITH_ARGS(QString, APP_LANGUAGE, ("app.lang"))
Q_GLOBAL_STATIC_WITH_ARGS(QString, APP_FINDSTRDEC_SHOW, ("app.find.strdec"))
Q_GLOBAL_STATIC_WITH_ARGS(QString, APP_METAHEADER_SHOW,
                          ("app.metaheader.visitems"))

Q_GLOBAL_STATIC_WITH_ARGS(QString, PLUGIN_ENABLE, ("plugin.enableplugin"))
Q_GLOBAL_STATIC_WITH_ARGS(QString, PLUGIN_ENABLE_ROOT,
                          ("plugin.rootenableplugin"))
Q_GLOBAL_STATIC_WITH_ARGS(QString, PLUGIN_ENABLEDPLUGINS_EXT, ("plugin.ext"))
Q_GLOBAL_STATIC_WITH_ARGS(QString, PLUGIN_ENABLEDPLUGINS_DEV, ("plugin.dev"))

Q_GLOBAL_STATIC_WITH_ARGS(QString, EDITOR_PAYLOAD_MEMORY,
                          ("editor.payloadMemoryMiB"))
Q_GLOBAL_STATIC_WITH_ARGS(QString, EDITOR_HEXLINE, ("editor.hexline"))
Q_GLOBAL_STATIC_WITH_ARGS(QString, EDITOR_FONTSIZE, ("editor.fontsize"))
Q_GLOBAL_STATIC_WITH_ARGS(QString, EDITOR_SHOW_ADDR, ("editor.showaddr"))
Q_GLOBAL_STATIC_WITH_ARGS(QString, EDITOR_SHOW_COL, ("editor.showcol"))
Q_GLOBAL_STATIC_WITH_ARGS(QString, EDITOR_SHOW_TEXT, ("editor.showtext"))
Q_GLOBAL_STATIC_WITH_ARGS(QString, EDITOR_CURSOR_SYNC, ("editor.cursorsync"))

Q_GLOBAL_STATIC_WITH_ARGS(QString, EDITOR_FIND_MAXCOUNT,
                          ("editor.findmaxcount"))
Q_GLOBAL_STATIC_WITH_ARGS(QString, EDITOR_COPY_LIMIT, ("editor.copylimit"))
Q_GLOBAL_STATIC_WITH_ARGS(QString, EDITOR_DECSTRLIMIT, ("editor.decstrlimit"))
Q_GLOBAL_STATIC_WITH_ARGS(QString, EDITOR_RECENTFILES, ("editor.recentfiles"))
Q_GLOBAL_STATIC_WITH_ARGS(QString, SCRIPT_RECENTFILES, ("script.recentfiles"))
Q_GLOBAL_STATIC_WITH_ARGS(QString, SCRIPT_RECENTPROJECTS,
                          ("script.recentprojects"))

Q_GLOBAL_STATIC_WITH_ARGS(QString, SCRIPT_ALLOW_USRSCRIPT_INROOT,
                          ("script.allowUsrScriptRoot"))
Q_GLOBAL_STATIC_WITH_ARGS(QString, SCRIPT_ENABLE, ("script.enable"))
Q_GLOBAL_STATIC_WITH_ARGS(QString, SCRIPT_USRHIDECATS, ("script.usrHideCats"))
Q_GLOBAL_STATIC_WITH_ARGS(QString, SCRIPT_SYSHIDECATS, ("script.sysHideCats"))
Q_GLOBAL_STATIC_WITH_ARGS(QString, SCRIPT_WATCH_VARS, ("script.watchexps"))
Q_GLOBAL_STATIC_WITH_ARGS(QString, SCRIPT_ENABLE_FILE_OVERWRITE,
                          ("script.filewrite"))
Q_GLOBAL_STATIC_WITH_ARGS(QString, SCRIPT_ENABLE_FILESYS_WRITE,
                          ("script.filesyswrite"))
Q_GLOBAL_STATIC_WITH_ARGS(QString, OTHER_USESYS_FILEDIALOG,
                          ("sys.nativeDialog"))
Q_GLOBAL_STATIC_WITH_ARGS(QString, OTHER_USE_NATIVE_TITLEBAR,
                          ("sys.nativeTitleBar"))
Q_GLOBAL_STATIC_WITH_ARGS(QString, OTHER_DONT_USE_SPLASH, ("sys.dontUseSplash"))
Q_GLOBAL_STATIC_WITH_ARGS(QString, OTHER_LOG_LEVEL, ("sys.loglevel"))
Q_GLOBAL_STATIC_WITH_ARGS(QString, OTHER_LOG_COUNT, ("sys.logCount"))
Q_GLOBAL_STATIC_WITH_ARGS(QString, OTHER_CHECK_UPDATE, ("sys.checkUpdate"))

Q_GLOBAL_STATIC_WITH_ARGS(QString, OTHER_SET_LAYOUT, ("set.layout"))
Q_GLOBAL_STATIC_WITH_ARGS(QString, OTHER_SET_SCRIPT_LAYOUT,
                          ("set.script.layout"))

Q_GLOBAL_STATIC_WITH_ARGS(QString, DIFF_FILE_LIMIT, ("diff.fileLimit"))
Q_GLOBAL_STATIC_WITH_ARGS(QString, DIFF_MEMORY_LIMIT, ("diff.memoryLimit"))
Q_GLOBAL_STATIC_WITH_ARGS(QString, DIFF_DETAIL_LIMIT, ("diff.detailLimit"))
Q_GLOBAL_STATIC_WITH_ARGS(QString, DIFF_PRECISE, ("diff.precise"))
Q_GLOBAL_STATIC_WITH_ARGS(QString, DIFF_VERTICAL, ("diff.vertical"))
Q_GLOBAL_STATIC_WITH_ARGS(QString, DIFF_SYNC_SCROLL, ("diff.syncScroll"))
Q_GLOBAL_STATIC_WITH_ARGS(QString, DIFF_SYNC_CURSOR, ("diff.syncCursor"))

SettingManager::SettingManager() {
    m_defaultFont = qApp->font();
    qRegisterMetaType<RecentFileManager::RecentInfo>();
    load();
}

QString SettingManager::lastUsedPath() const { return m_lastUsedPath; }

QString SettingManager::lastUsedScriptPath() const {
    return m_lastUsedScriptPath;
}

void SettingManager::setLastUsedPath(const QString &newLastUsedPath) {
    if (m_lastUsedPath != newLastUsedPath) {
        HANDLE_CONFIG;
        WRITE_CONFIG(APP_LASTUSED_PATH, newLastUsedPath);
        m_lastUsedPath = newLastUsedPath;
    }
}

void SettingManager::setLastUsedScriptPath(const QString &newLastUsedPath) {
    if (m_lastUsedScriptPath != newLastUsedPath) {
        HANDLE_CONFIG;
        WRITE_CONFIG(APP_LASTUSED_SCRIPT_PATH, newLastUsedPath);
        m_lastUsedScriptPath = newLastUsedPath;
    }
}

void SettingManager::load() {
    auto defaultFontSize = m_defaultFont.pointSize();
    Q_ASSERT(defaultFontSize > 0);
    HANDLE_CONFIG;

    READ_CONFIG_INT(m_themeID, SKIN_THEME, 0);
    m_themeID = qBound(0, m_themeID, 2);
    ThemeManager::instance().setTheme(ThemeManager::Theme(m_themeID));

    m_defaultLang = READ_CONFIG(APP_LANGUAGE, {}).toString();

    m_dockLayout = READ_CONFIG(DOCK_LAYOUT, {}).toByteArray();
    m_scriptDockLayout = READ_CONFIG(SCRIPT_DOCK_LAYOUT, {}).toByteArray();
    READ_CONFIG_STRING(m_appFontFamily, APP_FONTFAMILY, m_defaultFont.family());

    // check font
    QFont fm(m_appFontFamily);
    if (!QFontInfo(fm).exactMatch()) {
        m_appFontFamily = m_defaultFont.family();
    }
    READ_CONFIG_INT_POSITIVE(m_appfontSize, APP_FONTSIZE, defaultFontSize);
    this->setDefaultWinState(READ_CONFIG(APP_WINDOWSIZE, Qt::WindowMaximized)
                                 .value<Qt::WindowState>());

    READ_CONFIG_BOOL(m_enablePlugin, PLUGIN_ENABLE, true);
    READ_CONFIG_BOOL(m_enablePlgInRoot, PLUGIN_ENABLE_ROOT, false);

    {
        auto data = READ_CONFIG(PLUGIN_ENABLEDPLUGINS_EXT, {});
        if (data.isValid()) {
            auto rawRules = data.toByteArray();
            // automatic enable all internal plugins
            // WingAngelAPI is controlled by SCRIPT_ENABLE
            m_enabledExtPlugins = readPluginRule(rawRules, {"WingCStruct"});
        }

        data = READ_CONFIG(PLUGIN_ENABLEDPLUGINS_DEV, {});
        if (data.isValid()) {
            auto rawRules = data.toByteArray();
            m_enabledDevPlugins = readPluginRule(rawRules, {});
        }
    }

    READ_CONFIG_INT_POSITIVE(m_editorfontSize, EDITOR_FONTSIZE,
                             defaultFontSize);
    m_editorfontSize = qBound(5, m_editorfontSize, 25);

    READ_CONFIG_SAFE(m_editorPayloadMemoryMiB, EDITOR_PAYLOAD_MEMORY,
                     HexStorage::DefaultMemoryMiB, toLongLong);
    m_editorPayloadMemoryMiB =
        qBound(qint64(HexStorage::MinimumMemoryMiB), m_editorPayloadMemoryMiB,
               qint64(HexStorage::MaximumMemoryMiB));

    READ_CONFIG_INT_POSITIVE(m_editorHexLineWidth, EDITOR_HEXLINE, 16);

    const auto &hexline = Utilities::hexLineValues();
    if (std::find(hexline.begin(), hexline.end(), m_editorHexLineWidth) ==
        hexline.end()) {
        m_editorHexLineWidth = 16;
    }
    READ_CONFIG_BOOL(m_editorShowHeader, EDITOR_SHOW_ADDR, true);
    READ_CONFIG_BOOL(m_editorShowcol, EDITOR_SHOW_COL, true);
    READ_CONFIG_BOOL(m_editorShowtext, EDITOR_SHOW_TEXT, true);

    READ_CONFIG_BOOL(m_dontUseSplash, OTHER_DONT_USE_SPLASH, false);
    READ_CONFIG_BOOL(m_useNativeFileDialog, OTHER_USESYS_FILEDIALOG, true);
#ifdef WINGHEX_USE_FRAMELESS
    READ_CONFIG_BOOL(m_useNativeTitleBar, OTHER_USE_NATIVE_TITLEBAR, false);
#else
    m_useNativeTitleBar = true;
#endif

#ifdef QT_DEBUG
    m_logLevel = Logger::q4DEBUG;
#else
    READ_CONFIG_INT_POSITIVE(m_logLevel, OTHER_LOG_LEVEL,
                             Logger::defaultLevel());
    m_logLevel =
        qBound(int(Logger::LEVEL_BEGIN), m_logLevel, int(Logger::LEVEL_LAST));
#endif

    READ_CONFIG_BOOL(m_checkUpdate, OTHER_CHECK_UPDATE, false);

    READ_CONFIG_INT_POSITIVE(m_logCount, OTHER_LOG_COUNT, 20);
    m_logCount = qBound(qsizetype(20), m_logCount, qsizetype(100));

    READ_CONFIG_QSIZETYPE(m_copylimit, EDITOR_COPY_LIMIT, 100);
    m_copylimit = qBound(qsizetype(100), m_copylimit, qsizetype(1024));
    READ_CONFIG_QSIZETYPE(m_decodeStrlimit, EDITOR_DECSTRLIMIT, 100);
    m_decodeStrlimit =
        qBound(qsizetype(100), m_decodeStrlimit, qsizetype(1024));
    m_recentHexFiles =
        getDataFromVarList(READ_CONFIG(EDITOR_RECENTFILES, {}).toList());
    m_recentScriptFiles =
        getDataFromVarList(READ_CONFIG(SCRIPT_RECENTFILES, {}).toList());
    m_recentScriptProjects =
        getDataFromVarList(READ_CONFIG(SCRIPT_RECENTPROJECTS, {}).toList());

    READ_CONFIG_BOOL(m_scriptEnabled, SCRIPT_ENABLE, true);
    READ_CONFIG_BOOL(m_allowUsrScriptInRoot, SCRIPT_ALLOW_USRSCRIPT_INROOT,
                     false);
    m_usrHideCats = READ_CONFIG(SCRIPT_USRHIDECATS, {}).toStringList();
    m_sysHideCats = READ_CONFIG(SCRIPT_SYSHIDECATS, {}).toStringList();
    m_watchExpressions = READ_CONFIG(SCRIPT_WATCH_VARS, {}).toStringList();

    READ_CONFIG_BOOL(m_scriptFileEnableOverwrite, SCRIPT_ENABLE_FILE_OVERWRITE,
                     false);
    READ_CONFIG_BOOL(m_scriptFileSystemWrite, SCRIPT_ENABLE_FILESYS_WRITE,
                     false);

    m_lastUsedPath = READ_CONFIG(APP_LASTUSED_PATH, {}).toString();
    if (!m_lastUsedPath.isEmpty()) {
        QFileInfo info(m_lastUsedPath);
        if (info.exists() && info.isDir()) {
        } else {
            m_lastUsedPath.clear();
        }
    }

    m_lastUsedScriptPath = READ_CONFIG(APP_LASTUSED_SCRIPT_PATH, {}).toString();
    if (!m_lastUsedScriptPath.isEmpty()) {
        QFileInfo info(m_lastUsedScriptPath);
        if (info.exists() && info.isDir()) {
        } else {
            m_lastUsedScriptPath.clear();
        }
    }

    m_setLayout = READ_CONFIG(OTHER_SET_LAYOUT, {}).toByteArray();
    m_setScriptLayout = READ_CONFIG(OTHER_SET_SCRIPT_LAYOUT, {}).toByteArray();

    READ_CONFIG_BOOL(m_findStrDecShow, APP_FINDSTRDEC_SHOW, true);
    {
        uint tmp;
        READ_CONFIG_INT(tmp, APP_METAHEADER_SHOW, 0);
        m_metaHeaderHidden.resize(5);
        for (int i = 0; i < 5; ++i) {
            auto r = tmp & 1;
            m_metaHeaderHidden[i] = r;
            tmp >>= 1;
        }
    }

    READ_CONFIG_SAFE(m_diffFileLimit, DIFF_FILE_LIMIT,
                     WingDiff::Limits::DefaultFileSize, toULongLong);
    READ_CONFIG_SAFE(m_diffMemoryLimit, DIFF_MEMORY_LIMIT,
                     WingDiff::Limits::DefaultMemoryBudget, toULongLong);
    READ_CONFIG_SAFE(m_diffDetailLimit, DIFF_DETAIL_LIMIT,
                     WingDiff::Limits::DefaultDetailedRanges, toULongLong);
    READ_CONFIG_BOOL(m_diffPrecise, DIFF_PRECISE, false);
    READ_CONFIG_BOOL(m_diffVertical, DIFF_VERTICAL, false);
    READ_CONFIG_BOOL(m_diffSyncScroll, DIFF_SYNC_SCROLL, true);
    READ_CONFIG_BOOL(m_diffSyncCursor, DIFF_SYNC_CURSOR, true);
    m_diffFileLimit = qBound(WingDiff::Limits::MinimumFileSize, m_diffFileLimit,
                             WingDiff::Limits::MaximumFileSize);
    if (!WingDiff::Limits::isMemoryBudget(m_diffMemoryLimit)) {
        m_diffMemoryLimit = WingDiff::Limits::DefaultMemoryBudget;
    }
    m_diffDetailLimit =
        qBound(WingDiff::Limits::MinimumDetailedRanges, m_diffDetailLimit,
               WingDiff::Limits::MaximumDetailedRanges);

    Q_EMIT sigOnEditorFontSizeChanged(m_editorfontSize);
    Q_EMIT sigOnCopyLimitChanged(m_copylimit);
    Q_EMIT sigOnDecodeStrLimitChanged(m_decodeStrlimit);
    Q_EMIT sigOnDiffSettingsChanged();
}

QList<RecentFileManager::RecentInfo>
SettingManager::getDataFromVarList(const QVariantList &varlist) const {
    QList<RecentFileManager::RecentInfo> infos;
    for (const auto &var : varlist) {
        RecentFileManager::RecentInfo info;
        QByteArray data = var.toByteArray();
        QDataStream ss(&data, QIODevice::ReadOnly);
        ss >> info;
        if (info.url.isEmpty()) {
            continue;
        }
        infos.append(info);
    }
    return infos;
}

QVariantList SettingManager::getVarList(
    const QList<RecentFileManager::RecentInfo> &infos) const {
    QVariantList varlist;
    for (const auto &info : infos) {
        QByteArray data;
        QDataStream ss(&data, QIODevice::WriteOnly);
        ss << info;
        varlist.append(data);
    }
    return varlist;
}

bool SettingManager::editorCursorSync() const { return m_editorCursorSync; }

void SettingManager::setEditorCursorSync(bool newEditorCursorSync) {
    if (m_editorCursorSync != newEditorCursorSync) {
        HANDLE_CONFIG;
        WRITE_CONFIG(EDITOR_CURSOR_SYNC, newEditorCursorSync);
        m_editorCursorSync = newEditorCursorSync;
        Q_EMIT sigOnHexCursorSync(newEditorCursorSync);
    }
}

int SettingManager::editorHexLineWidth() const { return m_editorHexLineWidth; }

void SettingManager::setEditorHexLineWidth(int newEditorHexLineWidth) {
    if (m_editorHexLineWidth != newEditorHexLineWidth) {
        HANDLE_CONFIG;
        WRITE_CONFIG(EDITOR_HEXLINE, newEditorHexLineWidth);
        m_editorHexLineWidth = newEditorHexLineWidth;
    }
}

QVector<bool> SettingManager::metaHeaderHidden() const {
    return m_metaHeaderHidden;
}

void SettingManager::setMetaHeaderHidden(
    const QVector<bool> &newMetaHeaderHidden) {
    if (m_metaHeaderHidden != newMetaHeaderHidden) {
        HANDLE_CONFIG;
        int buffer = 0;
        for (int i = 0; i < 5; ++i) {
            buffer |= (newMetaHeaderHidden[i] ? (1u << i) : 0);
        }
        WRITE_CONFIG(APP_METAHEADER_SHOW, buffer);
        m_metaHeaderHidden = newMetaHeaderHidden;
    }
}

void SettingManager::setScriptFileEnableOverwrite(bool b) {
    if (m_scriptFileEnableOverwrite != b) {
        HANDLE_CONFIG;
        WRITE_CONFIG(SCRIPT_ENABLE_FILE_OVERWRITE, b);
        m_scriptFileEnableOverwrite = b;
    }
}

void SettingManager::setScriptFileSystemWrite(bool b) {
    if (m_scriptFileSystemWrite != b) {
        HANDLE_CONFIG;
        WRITE_CONFIG(SCRIPT_ENABLE_FILESYS_WRITE, b);
        m_scriptFileSystemWrite = b;
    }
}

bool SettingManager::findStrDecShow() const { return m_findStrDecShow; }

void SettingManager::setFindStrDecShow(bool newFindStrDecShow) {
    if (m_findStrDecShow != newFindStrDecShow) {
        HANDLE_CONFIG;
        WRITE_CONFIG(APP_FINDSTRDEC_SHOW, newFindStrDecShow);
        m_findStrDecShow = newFindStrDecShow;
    }
}

QStringList SettingManager::watchExpressions() const {
    return m_watchExpressions;
}

void SettingManager::setWatchExpressions(
    const QStringList &newWatchExpressions) {
    if (m_watchExpressions != newWatchExpressions) {
        HANDLE_CONFIG;
        WRITE_CONFIG(SCRIPT_WATCH_VARS, newWatchExpressions);
        m_watchExpressions = newWatchExpressions;
    }
}

QByteArray SettingManager::settingsScriptLayout() const {
    return m_setScriptLayout;
}

void SettingManager::setSettingsScriptLayout(
    const QByteArray &newSetScriptLayout) {
    if (m_setScriptLayout != newSetScriptLayout) {
        HANDLE_CONFIG;
        WRITE_CONFIG(OTHER_SET_SCRIPT_LAYOUT, newSetScriptLayout);
        m_setScriptLayout = newSetScriptLayout;
    }
}

QByteArray SettingManager::settingsLayout() const { return m_setLayout; }

void SettingManager::setSettingsLayout(const QByteArray &newSetLayout) {
    if (m_setLayout != newSetLayout) {
        HANDLE_CONFIG;
        WRITE_CONFIG(OTHER_SET_LAYOUT, newSetLayout);
        m_setLayout = newSetLayout;
    }
}

QStringList SettingManager::enabledDevPlugins() const {
    return m_enabledDevPlugins;
}

void SettingManager::setEnabledDevPlugins(
    const QStringList &newEnabledDevPlugins) {
    if (m_enabledDevPlugins != newEnabledDevPlugins) {
        HANDLE_CONFIG;
        WRITE_CONFIG(PLUGIN_ENABLEDPLUGINS_DEV,
                     savePluginRule(newEnabledDevPlugins));
        m_enabledDevPlugins = newEnabledDevPlugins;
    }
}

QStringList SettingManager::enabledExtPlugins() const {
    return m_enabledExtPlugins;
}

void SettingManager::setEnabledExtPlugins(
    const QStringList &newEnabledPlugins) {
    if (m_enabledExtPlugins != newEnabledPlugins) {
        HANDLE_CONFIG;
        WRITE_CONFIG(PLUGIN_ENABLEDPLUGINS_EXT,
                     savePluginRule(newEnabledPlugins));
        m_enabledExtPlugins = newEnabledPlugins;
    }
}

bool SettingManager::scriptFileEnableOverwrite() const {
    return m_scriptFileEnableOverwrite;
}

bool SettingManager::scriptFileSystemWrite() const {
    return m_scriptFileSystemWrite;
}

qsizetype SettingManager::logCount() const { return m_logCount; }

void SettingManager::setLogCount(qsizetype newLogCount) {
    if (m_logCount != newLogCount) {
        HANDLE_CONFIG;
        WRITE_CONFIG(OTHER_LOG_COUNT, newLogCount);
        m_logCount = newLogCount;
    }
}

void SettingManager::checkWriteableAndWarn() {
    HANDLE_CONFIG;
    if (!CONFIG.isWritable()) {
        qWarning("The program cannot save its configuration. Check the "
                 "configuration file permissions.");
    }
}

QStringList SettingManager::readPluginRule(const QByteArray &data,
                                           const QStringList &defaultValue) {
    if (!data.isEmpty()) {
        auto up = qUncompress(data);
        if (!up.isEmpty()) {
            auto rules = QString::fromUtf8(up);
            auto rlist = rules.split('|', Qt::SkipEmptyParts);
            rlist.removeIf([](const QString &str) {
                return !Utilities::isValidIdentifier(str);
            });
            return rlist;
        }
    }
    return defaultValue;
}

QByteArray SettingManager::savePluginRule(const QStringList &rules) {
    auto plgs = rules.join('|');
    auto data = qCompress(plgs.toUtf8());
    return data;
}

bool SettingManager::checkUpdate() const { return m_checkUpdate; }

void SettingManager::setCheckUpdate(bool newCheckUpdate) {
    if (m_checkUpdate != newCheckUpdate) {
        HANDLE_CONFIG;
        WRITE_CONFIG(OTHER_CHECK_UPDATE, newCheckUpdate);
        m_checkUpdate = newCheckUpdate;
    }
}

bool SettingManager::dontUseSplash() const { return m_dontUseSplash; }

void SettingManager::setDontUseSplash(bool newDontUseSplash) {
    if (m_dontUseSplash != newDontUseSplash) {
        HANDLE_CONFIG;
        WRITE_CONFIG(OTHER_DONT_USE_SPLASH, newDontUseSplash);
        m_dontUseSplash = newDontUseSplash;
    }
}

bool SettingManager::scriptEnabled() const { return m_scriptEnabled; }

void SettingManager::setScriptEnabled(bool newScriptEnabled) {
    if (m_scriptEnabled != newScriptEnabled) {
        HANDLE_CONFIG;
        WRITE_CONFIG(SCRIPT_ENABLE, newScriptEnabled);
        m_scriptEnabled = newScriptEnabled;
    }
}

bool SettingManager::allowUsrScriptInRoot() const {
    return m_allowUsrScriptInRoot;
}

void SettingManager::setAllowUsrScriptInRoot(bool newAllowUsrScriptInRoot) {
    if (m_allowUsrScriptInRoot != newAllowUsrScriptInRoot) {
        HANDLE_CONFIG;
        WRITE_CONFIG(SCRIPT_ALLOW_USRSCRIPT_INROOT, newAllowUsrScriptInRoot);
        m_allowUsrScriptInRoot = newAllowUsrScriptInRoot;
    }
}

void SettingManager::setUsrHideCats(const QStringList &newUsrHideCats) {
    if (m_usrHideCats != newUsrHideCats) {
        HANDLE_CONFIG;
        WRITE_CONFIG(SCRIPT_USRHIDECATS, newUsrHideCats);
        m_usrHideCats = newUsrHideCats;
    }
}

void SettingManager::setSysHideCats(const QStringList &newSysHideCats) {
    if (m_sysHideCats != newSysHideCats) {
        HANDLE_CONFIG;
        WRITE_CONFIG(SCRIPT_SYSHIDECATS, newSysHideCats);
        m_sysHideCats = newSysHideCats;
    }
}

int SettingManager::logLevel() const { return m_logLevel; }

void SettingManager::setLogLevel(int newLogLevel) {
    if (m_logLevel != newLogLevel) {
        HANDLE_CONFIG;
        WRITE_CONFIG(OTHER_LOG_LEVEL, newLogLevel);
        m_logLevel = newLogLevel;
    }
}

bool SettingManager::useNativeTitleBar() const { return m_useNativeTitleBar; }

void SettingManager::setUseNativeTitleBar(bool newUseNativeTitleBar) {
    if (m_useNativeTitleBar != newUseNativeTitleBar) {
        HANDLE_CONFIG;
        WRITE_CONFIG(OTHER_USE_NATIVE_TITLEBAR, newUseNativeTitleBar);
        m_useNativeTitleBar = newUseNativeTitleBar;
    }
}

bool SettingManager::useNativeFileDialog() const {
    return m_useNativeFileDialog;
}

void SettingManager::setUseNativeFileDialog(bool newUseNativeFileDialog) {
    if (m_useNativeFileDialog != newUseNativeFileDialog) {
        HANDLE_CONFIG;
        WRITE_CONFIG(OTHER_USESYS_FILEDIALOG, newUseNativeFileDialog);
        m_useNativeFileDialog = newUseNativeFileDialog;
    }
}

QByteArray SettingManager::scriptDockLayout() const {
    return m_scriptDockLayout;
}

void SettingManager::setScriptDockLayout(
    const QByteArray &newScriptDockLayout) {
    if (m_scriptDockLayout != newScriptDockLayout) {
        HANDLE_CONFIG;
        WRITE_CONFIG(SCRIPT_DOCK_LAYOUT, newScriptDockLayout);
        m_scriptDockLayout = newScriptDockLayout;
    }
}

QStringList SettingManager::sysHideCats() const { return m_sysHideCats; }

QStringList SettingManager::usrHideCats() const { return m_usrHideCats; }

QList<RecentFileManager::RecentInfo> SettingManager::recentScriptFiles() const {
    return m_recentScriptFiles;
}

QList<RecentFileManager::RecentInfo>
SettingManager::recentScriptProjects() const {
    return m_recentScriptProjects;
}

void SettingManager::setRecentScriptProjects(
    const QList<RecentFileManager::RecentInfo> &projects) {
    HANDLE_CONFIG;
    WRITE_CONFIG(SCRIPT_RECENTPROJECTS, getVarList(projects));
    m_recentScriptProjects = projects;
}

void SettingManager::setRecentScriptFiles(
    const QList<RecentFileManager::RecentInfo> &newRecentScriptFiles) {
    HANDLE_CONFIG;
    WRITE_CONFIG(SCRIPT_RECENTFILES, getVarList(newRecentScriptFiles));
    m_recentScriptFiles = newRecentScriptFiles;
}

QString SettingManager::appFontFamily() const { return m_appFontFamily; }

void SettingManager::setAppFontFamily(const QString &newAppFontFamily) {
    if (m_appFontFamily != newAppFontFamily) {
        HANDLE_CONFIG;
        WRITE_CONFIG(APP_FONTFAMILY, newAppFontFamily);
        m_appFontFamily = newAppFontFamily;
    }
}

bool SettingManager::editorShowHeader() const { return m_editorShowHeader; }

void SettingManager::setEditorShowHeader(bool newEditorShowAddr) {
    if (m_editorShowHeader != newEditorShowAddr) {
        HANDLE_CONFIG;
        WRITE_CONFIG(EDITOR_SHOW_ADDR, newEditorShowAddr);
        m_editorShowHeader = newEditorShowAddr;
    }
}

bool SettingManager::enablePlugin() const { return m_enablePlugin; }

bool SettingManager::pluginSystemEnabled() const {
    return m_enablePlugin && canConfigurePluginSystem();
}

bool SettingManager::canConfigurePluginSystem() {
    return canConfigurePlugins() || canConfigureDeviceExtensions();
}

bool SettingManager::canConfigurePlugins() {
    return !Environment::flag("WINGHEX_DISABLE_PLUGIN_SYSTEM") &&
           !Environment::flag("WINGHEX_DISABLE_PLUGIN");
}

bool SettingManager::canConfigureAdminPlugins() {
    return Utilities::isRoot() && canConfigurePlugins() &&
           !Environment::flag("WINGHEX_DISALLOW_ROOT_PLUGIN", true);
}

bool SettingManager::canConfigureDeviceExtensions() {
    return !Environment::flag("WINGHEX_DISABLE_PLUGIN_SYSTEM") &&
           !Environment::flag("WINGHEX_DISABLE_EXTDRV");
}

bool SettingManager::canConfigureAdminScripts() {
    return Utilities::isRoot() &&
           !Environment::flag("WINGHEX_DISALLOW_ROOT_SCRIPT");
}

bool SettingManager::ordinaryPluginsEnabled() const {
    return m_enablePlugin && canConfigurePlugins() &&
           (!Utilities::isRoot() ||
            (canConfigureAdminPlugins() && m_enablePlgInRoot));
}

bool SettingManager::deviceExtensionsEnabled() const {
    return m_enablePlugin && canConfigureDeviceExtensions();
}

bool SettingManager::userScriptsAllowed() const {
    return !Utilities::isRoot() ||
           (canConfigureAdminScripts() && m_allowUsrScriptInRoot);
}

bool SettingManager::isLogLevelForced() {
#ifdef QT_DEBUG
    return true;
#else
    return Environment::flag("WINGHEX_DEBUG");
#endif
}

void SettingManager::setEnablePlugin(bool newEnablePlugin) {
    if (m_enablePlugin != newEnablePlugin) {
        HANDLE_CONFIG;
        WRITE_CONFIG(PLUGIN_ENABLE, newEnablePlugin);
        m_enablePlugin = newEnablePlugin;
    }
}

QList<RecentFileManager::RecentInfo> SettingManager::recentHexFiles() const {
    return m_recentHexFiles;
}

void SettingManager::setRecentFiles(
    const QList<RecentFileManager::RecentInfo> &newRecentFiles) {
    HANDLE_CONFIG;
    WRITE_CONFIG(EDITOR_RECENTFILES, getVarList(newRecentFiles));
    m_recentHexFiles = newRecentFiles;
}

Qt::WindowState SettingManager::defaultWinState() const {
    return m_defaultWinState;
}

void SettingManager::setDefaultWinState(Qt::WindowState newDefaultWinState) {
    switch (newDefaultWinState) {
    case Qt::WindowNoState:
    case Qt::WindowMaximized:
    case Qt::WindowFullScreen:
        break;
    default:
        newDefaultWinState = Qt::WindowMaximized;
        break;
    }
    if (m_defaultWinState != newDefaultWinState) {
        HANDLE_CONFIG;
        WRITE_CONFIG(APP_WINDOWSIZE, newDefaultWinState);
        m_defaultWinState = newDefaultWinState;
    }
}

void SettingManager::reset(Settings cat) {
    __reset(cat);
    load();
}

void SettingManager::__reset(Settings cat) {
    HANDLE_CONFIG;
    if (cat.testFlag(Setting::App)) {
        WRITE_CONFIG(SKIN_THEME, 0);
        WRITE_CONFIG(APP_LANGUAGE, QString());
        WRITE_CONFIG(APP_FONTFAMILY, m_defaultFont.family());
        WRITE_CONFIG(APP_FONTSIZE, m_defaultFont.pointSize());
        WRITE_CONFIG(APP_WINDOWSIZE, Qt::WindowMaximized);
    }
    if (cat.testFlag(Setting::Plugin)) {
        if (canConfigurePluginSystem()) {
            WRITE_CONFIG(PLUGIN_ENABLE, true);
        }
        if (canConfigurePlugins()) {
            WRITE_CONFIG(PLUGIN_ENABLEDPLUGINS_EXT, {});
        }
        if (canConfigureAdminPlugins()) {
            WRITE_CONFIG(PLUGIN_ENABLE_ROOT, false);
        }
        if (canConfigureDeviceExtensions()) {
            WRITE_CONFIG(PLUGIN_ENABLEDPLUGINS_DEV, {});
        }
    }
    if (cat.testFlag(Setting::Diff)) {
        WRITE_CONFIG(DIFF_FILE_LIMIT, WingDiff::Limits::DefaultFileSize);
        WRITE_CONFIG(DIFF_MEMORY_LIMIT, WingDiff::Limits::DefaultMemoryBudget);
        WRITE_CONFIG(DIFF_DETAIL_LIMIT,
                     WingDiff::Limits::DefaultDetailedRanges);
        WRITE_CONFIG(DIFF_PRECISE, false);
        WRITE_CONFIG(DIFF_VERTICAL, false);
        WRITE_CONFIG(DIFF_SYNC_SCROLL, true);
        WRITE_CONFIG(DIFF_SYNC_CURSOR, true);
    }
    if (cat.testFlag(Setting::Editor)) {
        WRITE_CONFIG(EDITOR_FONTSIZE, m_defaultFont.pointSize());
        WRITE_CONFIG(EDITOR_HEXLINE, 16);
        WRITE_CONFIG(EDITOR_PAYLOAD_MEMORY, HexStorage::DefaultMemoryMiB);
        WRITE_CONFIG(EDITOR_SHOW_ADDR, true);
        WRITE_CONFIG(EDITOR_SHOW_COL, true);
        WRITE_CONFIG(EDITOR_SHOW_TEXT, true);
        WRITE_CONFIG(EDITOR_FIND_MAXCOUNT, 100);
        WRITE_CONFIG(EDITOR_COPY_LIMIT, 100);
        WRITE_CONFIG(EDITOR_DECSTRLIMIT, 10);
    }
    if (cat.testFlag(Setting::Script)) {
        WRITE_CONFIG(SCRIPT_ENABLE, true);
        if (canConfigureAdminScripts()) {
            WRITE_CONFIG(SCRIPT_ALLOW_USRSCRIPT_INROOT, false);
        }
        WRITE_CONFIG(SCRIPT_ENABLE_FILE_OVERWRITE, false);
        WRITE_CONFIG(SCRIPT_ENABLE_FILESYS_WRITE, false);
        WRITE_CONFIG(SCRIPT_USRHIDECATS, QStringList());
        WRITE_CONFIG(SCRIPT_SYSHIDECATS, QStringList());
    }
    if (cat.testFlag(Setting::Other)) {
        WRITE_CONFIG(OTHER_USESYS_FILEDIALOG, true);
#ifdef WINGHEX_USE_FRAMELESS
        WRITE_CONFIG(OTHER_USE_NATIVE_TITLEBAR, false);
#endif
        WRITE_CONFIG(OTHER_DONT_USE_SPLASH, false);
        WRITE_CONFIG(OTHER_CHECK_UPDATE, false);
        if (!isLogLevelForced()) {
            WRITE_CONFIG(OTHER_LOG_LEVEL, Logger::defaultLevel());
        }
        WRITE_CONFIG(OTHER_LOG_COUNT, 20);
    }
}

qsizetype SettingManager::decodeStrlimit() const { return m_decodeStrlimit; }

void SettingManager::setDecodeStrlimit(qsizetype newDecodeStrlimit) {
    newDecodeStrlimit =
        qBound(qsizetype(100), newDecodeStrlimit, qsizetype(1024));
    if (m_decodeStrlimit != newDecodeStrlimit) {
        HANDLE_CONFIG;
        WRITE_CONFIG(EDITOR_DECSTRLIMIT, newDecodeStrlimit);
        m_decodeStrlimit = newDecodeStrlimit;
        Q_EMIT sigOnDecodeStrLimitChanged(m_decodeStrlimit);
    }
}

qsizetype SettingManager::copylimit() const { return m_copylimit; }

void SettingManager::setCopylimit(qsizetype newCopylimit) {
    newCopylimit = qBound(qsizetype(100), newCopylimit, qsizetype(1024));
    if (m_copylimit != newCopylimit) {
        HANDLE_CONFIG;
        WRITE_CONFIG(EDITOR_COPY_LIMIT, newCopylimit);
        m_copylimit = newCopylimit;
        Q_EMIT sigOnCopyLimitChanged(m_copylimit);
    }
}

bool SettingManager::editorShowtext() const { return m_editorShowtext; }

void SettingManager::setEditorShowtext(bool newEditorShowtext) {
    if (m_editorShowtext != newEditorShowtext) {
        HANDLE_CONFIG;
        WRITE_CONFIG(EDITOR_SHOW_TEXT, newEditorShowtext);
        m_editorShowtext = newEditorShowtext;
    }
}

bool SettingManager::editorShowcol() const { return m_editorShowcol; }

void SettingManager::setEditorShowcol(bool newEditorShowcol) {
    if (m_editorShowcol != newEditorShowcol) {
        HANDLE_CONFIG;
        WRITE_CONFIG(EDITOR_SHOW_COL, newEditorShowcol);
        m_editorShowcol = newEditorShowcol;
    }
}

int SettingManager::editorfontSize() const { return m_editorfontSize; }

void SettingManager::setEditorfontSize(int newEditorfontSize) {
    if (m_editorfontSize != newEditorfontSize) {
        HANDLE_CONFIG;
        WRITE_CONFIG(EDITOR_FONTSIZE, newEditorfontSize);
        m_editorfontSize = newEditorfontSize;
        Q_EMIT sigOnEditorFontSizeChanged(newEditorfontSize);
    }
}

int SettingManager::appfontSize() const { return m_appfontSize; }

void SettingManager::setAppfontSize(int newAppfontSize) {
    if (m_appfontSize != newAppfontSize) {
        HANDLE_CONFIG;
        WRITE_CONFIG(APP_FONTSIZE, newAppfontSize);
        m_appfontSize = newAppfontSize;
    }
}

bool SettingManager::enablePlgInRoot() const { return m_enablePlgInRoot; }

void SettingManager::setEnablePlgInRoot(bool newEnablePlgInRoot) {
    if (m_enablePlgInRoot != newEnablePlgInRoot) {
        HANDLE_CONFIG;
        WRITE_CONFIG(PLUGIN_ENABLE_ROOT, newEnablePlgInRoot);
        m_enablePlgInRoot = newEnablePlgInRoot;
    }
}

QString SettingManager::defaultLang() const { return m_defaultLang; }

void SettingManager::setDefaultLang(const QString &newDefaultLang) {
    if (m_defaultLang != newDefaultLang) {
        HANDLE_CONFIG;
        WRITE_CONFIG(APP_LANGUAGE, newDefaultLang);
        m_defaultLang = newDefaultLang;
    }
}

SettingManager &SettingManager::instance() {
    static SettingManager ins;
    return ins;
}

SettingManager::~SettingManager() {}

QByteArray SettingManager::dockLayout() const { return m_dockLayout; }

void SettingManager::setDockLayout(const QByteArray &newDockLayout) {
    if (m_dockLayout != newDockLayout) {
        HANDLE_CONFIG;
        WRITE_CONFIG(DOCK_LAYOUT, newDockLayout);
        m_dockLayout = newDockLayout;
    }
}

int SettingManager::themeID() const { return m_themeID; }

void SettingManager::setThemeID(int newThemeID) {
    if (newThemeID < 0 || newThemeID > 2) {
        return;
    }
    if (m_themeID != newThemeID) {
        HANDLE_CONFIG;
        WRITE_CONFIG(SKIN_THEME, newThemeID);
        m_themeID = newThemeID;
        ThemeManager::instance().setTheme(ThemeManager::Theme(newThemeID));
    }
}

quint64 SettingManager::diffFileLimit() const { return m_diffFileLimit; }

void SettingManager::setDiffFileLimit(quint64 value) {
    value = qBound(WingDiff::Limits::MinimumFileSize, value,
                   WingDiff::Limits::MaximumFileSize);
    if (m_diffFileLimit != value) {
        HANDLE_CONFIG;
        WRITE_CONFIG(DIFF_FILE_LIMIT, value);
        m_diffFileLimit = value;
        Q_EMIT sigOnDiffSettingsChanged();
    }
}

quint64 SettingManager::diffMemoryLimit() const { return m_diffMemoryLimit; }

void SettingManager::setDiffMemoryLimit(quint64 value) {
    if (!WingDiff::Limits::isMemoryBudget(value)) {
        value = WingDiff::Limits::DefaultMemoryBudget;
    }
    if (m_diffMemoryLimit != value) {
        HANDLE_CONFIG;
        WRITE_CONFIG(DIFF_MEMORY_LIMIT, value);
        m_diffMemoryLimit = value;
        Q_EMIT sigOnDiffSettingsChanged();
    }
}

quint64 SettingManager::diffDetailLimit() const { return m_diffDetailLimit; }

void SettingManager::setDiffDetailLimit(quint64 value) {
    value = qBound(WingDiff::Limits::MinimumDetailedRanges, value,
                   WingDiff::Limits::MaximumDetailedRanges);
    if (m_diffDetailLimit != value) {
        HANDLE_CONFIG;
        WRITE_CONFIG(DIFF_DETAIL_LIMIT, value);
        m_diffDetailLimit = value;
        Q_EMIT sigOnDiffSettingsChanged();
    }
}

bool SettingManager::diffPrecise() const { return m_diffPrecise; }

void SettingManager::setDiffPrecise(bool value) {
    if (m_diffPrecise != value) {
        HANDLE_CONFIG;
        WRITE_CONFIG(DIFF_PRECISE, value);
        m_diffPrecise = value;
        Q_EMIT sigOnDiffSettingsChanged();
    }
}

bool SettingManager::diffVertical() const { return m_diffVertical; }

void SettingManager::setDiffVertical(bool value) {
    if (m_diffVertical != value) {
        HANDLE_CONFIG;
        WRITE_CONFIG(DIFF_VERTICAL, value);
        m_diffVertical = value;
        Q_EMIT sigOnDiffSettingsChanged();
    }
}

bool SettingManager::diffSyncScroll() const { return m_diffSyncScroll; }

void SettingManager::setDiffSyncScroll(bool value) {
    if (m_diffSyncScroll != value) {
        HANDLE_CONFIG;
        WRITE_CONFIG(DIFF_SYNC_SCROLL, value);
        m_diffSyncScroll = value;
        Q_EMIT sigOnDiffSettingsChanged();
    }
}

bool SettingManager::diffSyncCursor() const { return m_diffSyncCursor; }

void SettingManager::setDiffSyncCursor(bool value) {
    if (m_diffSyncCursor != value) {
        HANDLE_CONFIG;
        WRITE_CONFIG(DIFF_SYNC_CURSOR, value);
        m_diffSyncCursor = value;
        Q_EMIT sigOnDiffSettingsChanged();
    }
}

int SettingManager::editorPayloadMemoryMiB() const {
    return m_editorPayloadMemoryMiB;
}

void SettingManager::setEditorPayloadMemoryMiB(int value) {
    value = qBound(HexStorage::MinimumMemoryMiB, value,
                   HexStorage::MaximumMemoryMiB);
    if (m_editorPayloadMemoryMiB != value) {
        HANDLE_CONFIG;
        WRITE_CONFIG(EDITOR_PAYLOAD_MEMORY, value);
        m_editorPayloadMemoryMiB = value;
    }
}
