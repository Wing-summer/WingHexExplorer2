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

#ifndef RECENTFILEMANAGER_H
#define RECENTFILEMANAGER_H

#include <functional>

#include <QAction>
#include <QIcon>
#include <QList>
#include <QMenu>
#include <QObject>
#include <QUrl>

class RecentFileManager : public QObject {
    Q_OBJECT
public:
    struct RecentInfo {
        QUrl url;
        bool isWorkSpace = false;
        qsizetype cursorRow = -1;
        qsizetype cursorCol = -1;
        QPoint scroll;
        QString view;
        uint lineWidth = 0;
        uint lastUseEncoding = QStringConverter::Encoding::Latin1;

        inline bool operator==(const RecentInfo &info) const {
            return this->url == info.url &&
                   this->isWorkSpace == info.isWorkSpace;
        }

        inline bool operator!=(const RecentInfo &info) const {
            return this->url != info.url ||
                   this->isWorkSpace != info.isWorkSpace;
        }

        friend inline QDataStream &operator<<(QDataStream &arch,
                                              const RecentInfo &object) {
            QVariantHash data;
            data["url"] = object.url;
            data["ws"] = object.isWorkSpace;
            data["enc"] = object.lastUseEncoding;
            data["sbar"] = object.scroll;
            data["curR"] = object.cursorRow;
            data["curC"] = object.cursorCol;
            data["view"] = object.view;
            data["lwidth"] = object.lineWidth;
            arch << data;
            return arch;
        }

        friend inline QDataStream &operator>>(QDataStream &arch,
                                              RecentInfo &object) {
            QVariantHash data;
            arch >> data;
            object.url = data["url"].toUrl();
            object.isWorkSpace = data["ws"].toBool();
            object.lastUseEncoding = data["enc"].toUInt();
            object.scroll = data["sbar"].toPoint();
            object.cursorRow = data["curR"].toLongLong();
            object.cursorCol = data["curC"].toLongLong();
            object.view = data["view"].toString();
            object.lineWidth = data["lwidth"].toUInt();
            return arch;
        }
    };

public:
    using Validator = std::function<bool(const RecentInfo &)>;
    using Formatter = std::function<void(QAction *, const RecentInfo &)>;

public:
    explicit RecentFileManager(QMenu *menu, Validator exists, Formatter format,
                               QWidget *parent);
    void addRecentFile(const RecentInfo &info);
    void updateRecentFile(const RecentInfo &info);
    void clearFile();
    void apply(const QList<RecentInfo> &files);

    const QList<RecentInfo> &saveRecent() const;

    bool isDirty() const;

signals:
    void sigOnRecentFileTriggered(const RecentFileManager::RecentInfo &rinfo);

private:
    void removeAt(qsizetype index);
    static bool isDirtyInfo(const RecentInfo &old, const RecentInfo &info);

private:
    QMenu *m_menu;
    QWidget *m_parent;
    QList<RecentInfo> m_recents;
    QList<QAction *> m_hitems;

    Validator m_exists;
    Formatter m_format;
    bool m_dirty = false;
};

#endif // RECENTFILEMANAGER_H
