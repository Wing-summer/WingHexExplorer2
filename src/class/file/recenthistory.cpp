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

#include "recenthistory.h"

#include <QFileInfo>
#include <QMimeDatabase>

#include "WingPlugin/iwingdevice.h"

#include "class/file/fileutilities.h"
#include "class/plugin/pluginsystem.h"
#include "class/settings/thememanager.h"
#include "luau/runtime/scriptfile.h"
#include "utilities.h"

RecentFileManager *RecentHistory::createHexHistory(QMenu *menu,
                                                   QWidget *parent) {
    return new RecentFileManager(
        menu,
        [](const RecentInfo &info) {
            const auto &url = info.url;
            if (url.isLocalFile()) {
                return FileUtilities::isFile(url.toLocalFile());
            }
            return WingHex::IWingDevice::isDeviceUrl(url) &&
                   PluginSystem::instance().ext2Device(url.authority());
        },
        [](QAction *action, const RecentInfo &info) {
            action->setText(getDisplayFileName(info, false));
            action->setToolTip(getDisplayTooltip(info, false));
            action->setIcon(getDisplayIcon(info, false));
        },
        parent);
}

RecentFileManager *RecentHistory::createScriptHistory(QMenu *menu,
                                                      bool projects,
                                                      QWidget *parent) {
    return new RecentFileManager(
        menu,
        [projects](const RecentInfo &info) {
            const auto path = info.url.toLocalFile();
            return ScriptFiles::isDocument(path) &&
                   ScriptFiles::isProject(path) == projects &&
                   FileUtilities::isFile(path);
        },
        [](QAction *action, const RecentInfo &info) {
            action->setText(getDisplayFileName(info, true));
            action->setToolTip(getDisplayTooltip(info, true));
            action->setIcon(getDisplayIcon(info, true));
        },
        parent);
}

QString RecentHistory::getDisplayFileName(const RecentInfo &info,
                                          bool isScriptFile) {
    auto url = info.url;
    QString displayName;

    if (isScriptFile || url.isLocalFile()) {
        QFileInfo finfo(url.toLocalFile());
        displayName = finfo.fileName();
        if (!isScriptFile && !info.isWorkSpace) {
            QMimeDatabase db;
            const auto mime = db.mimeTypeForFile(finfo);
            displayName +=
                QStringLiteral(" (") + mime.name() + QStringLiteral(")");
        }
    } else {
        auto ext = url.authority();
        auto file = url.path();
        if (file.startsWith(QLatin1Char('/'))) {
            file.removeFirst();
        }
        displayName = QStringLiteral("[") + ext + QStringLiteral("] ") + file;
    }

    return displayName;
}

QIcon RecentHistory::getDisplayIcon(const RecentInfo &info, bool isScriptFile) {
    auto &theme = ThemeManager::instance();
    const auto &url = info.url;
    if (url.isLocalFile()) {
        if (info.isWorkSpace) {
            return theme.standardIcon(
                isScriptFile ? ThemeManager::StandardIcon::ScriptProjectFolder
                             : ThemeManager::StandardIcon::Project);
        } else {
            if (isScriptFile) {
                return theme.standardIcon(ThemeManager::StandardIcon::Luau);
            }
        }
        return Utilities::getIconFromFile(qApp->style(), url.toLocalFile());
    }
    auto device = PluginSystem::instance().ext2Device(url.authority());
    return device ? device->supportedFileIcon()
                  : theme.standardIcon(ThemeManager::StandardIcon::Device);
}

QString RecentHistory::getDisplayTooltip(const RecentInfo &info,
                                         bool isScriptFile) {
    QString tt;
    if (isScriptFile) {
        tt = QStringLiteral("<qt>%1</qt>")
                 .arg(info.url.toLocalFile().toHtmlEscaped());
    } else {
        tt = QStringLiteral("<p>") + tr("[File]") +
             info.url.toDisplayString().toHtmlEscaped() +
             QStringLiteral("</p>");

        tt += QStringLiteral("<p>") + tr("[Workspace]") +
              (info.isWorkSpace ? tr("True") : tr("False")) +
              QStringLiteral("</p>");
    }
    return tt;
}
