/*==============================================================================
** Copyright (C) 2024-2027 WingSummer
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

#include "recentfilemanager.h"

#include <QMenu>

#include "class/settings/thememanager.h"
#include "control/toast.h"
#include "dialog/historydeldialog.h"

RecentFileManager::RecentFileManager(QMenu *menu, Validator exists,
                                     Formatter format, QWidget *parent)
    : QObject(parent), m_menu(menu), m_parent(parent),
      m_exists(std::move(exists)), m_format(std::move(format)) {
    Q_ASSERT(menu);
    Q_ASSERT(m_exists);
    Q_ASSERT(m_format);
    menu->setToolTipsVisible(true);
}

void RecentFileManager::apply(const QList<RecentInfo> &files) {
    auto &skin = ThemeManager::instance();

    QAction *a;
    a = new QAction(m_menu);
    a->setText(tr("Clear history"));
    a->setIcon(skin.standardIcon(ThemeManager::StandardIcon::ClearHistory));
    connect(a, &QAction::triggered, this, &RecentFileManager::clearFile);
    m_menu->addAction(a);

    a = new QAction(m_menu);
    a->setText(tr("Remove item"));
    a->setIcon(skin.standardIcon(ThemeManager::StandardIcon::Delete));
    connect(a, &QAction::triggered, this, [this] {
        auto &skin = ThemeManager::instance();
        if (m_hitems.count() == 0) {
            Toast::toast(
                m_parent,
                skin.standardPixmap(ThemeManager::StandardIcon::ClearHistory),
                tr("No history entries to remove"));
            return;
        }

        HistoryDelDialog hisdlg(m_hitems, m_recents, m_parent);
        if (hisdlg.exec()) {
            auto idxs = hisdlg.getResult();

            if (idxs.isEmpty()) {
                Toast::toast(m_parent,
                             skin.standardPixmap(
                                 ThemeManager::StandardIcon::ClearHistory),
                             tr("No history entries to remove"));
            } else {
                // indices are already ordered
                for (auto pidx = idxs.rbegin(); pidx != idxs.rend(); ++pidx) {
                    removeAt(*pidx);
                }
                Toast::toast(m_parent,
                             skin.standardPixmap(
                                 ThemeManager::StandardIcon::ClearHistory),
                             tr("History entries removed"));
            }
        }
    });
    m_menu->addAction(a);
    m_menu->addSeparator();
    for (auto item = files.crbegin(); item != files.crend(); ++item) {
        addRecentFile(*item);
    }
    m_dirty = m_recents != files;
}

const QList<RecentFileManager::RecentInfo> &
RecentFileManager::saveRecent() const {
    return m_recents;
}

bool RecentFileManager::isDirtyInfo(const RecentInfo &old,
                                    const RecentInfo &info) {
    return old.cursorRow != info.cursorRow || old.cursorCol != info.cursorCol ||
           old.scroll != info.scroll || old.view != info.view ||
           old.lineWidth != info.lineWidth ||
           old.lastUseEncoding != info.lastUseEncoding;
}

bool RecentFileManager::isDirty() const { return m_dirty; }

void RecentFileManager::removeAt(qsizetype index) {
    auto *action = m_hitems.takeAt(index);
    m_menu->removeAction(action);
    action->deleteLater();
    m_recents.removeAt(index);
    m_dirty = true;
}

void RecentFileManager::addRecentFile(const RecentInfo &info) {
    if (!m_exists(info) || m_recents.contains(info)) {
        return;
    }
    constexpr qsizetype historyLimit = 10;
    if (m_recents.size() >= historyLimit) {
        removeAt(m_recents.size() - 1);
    }
    auto *action = new QAction(m_menu);
    m_format(action, info);
    if (info.isWorkSpace && info.url.isLocalFile()) {
        auto font = action->font();
        font.setUnderline(true);
        action->setFont(font);
    }
    connect(action, &QAction::triggered, this, [this, action] {
        const auto index = m_hitems.indexOf(action);
        if (index < 0) {
            return;
        }
        const auto entry = m_recents.at(index);
        if (m_exists(entry)) {
            Q_EMIT sigOnRecentFileTriggered(entry);
            return;
        }
        removeAt(index);
        Toast::toast(
            m_parent,
            ThemeManager::instance().standardPixmap(
                ThemeManager::StandardIcon::ClearHistory),
            tr("The file does not exist; this entry has been removed"));
    });
    m_menu->insertAction(m_hitems.value(0), action);
    m_recents.prepend(info);
    m_hitems.prepend(action);
    m_dirty = true;
}

void RecentFileManager::updateRecentFile(const RecentInfo &info) {
    int o = m_recents.indexOf(info);
    if (o < 0) {
        return;
    }
    auto &ninfo = m_recents[o];
    if (isDirtyInfo(ninfo, info)) {
        ninfo = info;
        m_dirty = true;
    }
}

void RecentFileManager::clearFile() {
    if (m_hitems.count() == 0) {
        Toast::toast(m_parent,
                     ThemeManager::instance().standardPixmap(
                         ThemeManager::StandardIcon::ClearHistory),
                     tr("No history entries to remove"));
        return;
    }
    for (const auto &item : std::as_const(m_hitems)) {
        m_menu->removeAction(item);
        delete item;
    }
    m_recents.clear();
    m_hitems.clear();
    m_dirty = true;
    Toast::toast(m_parent,
                 ThemeManager::instance().standardPixmap(
                     ThemeManager::StandardIcon::ClearHistory),
                 tr("History cleared"));
}
