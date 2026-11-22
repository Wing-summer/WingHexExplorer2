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

#ifndef RECENTHISTORY_H
#define RECENTHISTORY_H

#include <QCoreApplication>

#include "recentfilemanager.h"

class RecentHistory {
    Q_DECLARE_TR_FUNCTIONS(RecentFileManager)
    using RecentInfo = RecentFileManager::RecentInfo;

public:
    static RecentFileManager *createHexHistory(QMenu *menu, QWidget *parent);
    static RecentFileManager *createScriptHistory(QMenu *menu, bool projects,
                                                  QWidget *parent);
    static QString getDisplayFileName(const RecentInfo &info,
                                      bool isScriptFile);
    static QIcon getDisplayIcon(const RecentInfo &info, bool isScriptFile);
    static QString getDisplayTooltip(const RecentInfo &info, bool isScriptFile);
};

#endif // RECENTHISTORY_H
