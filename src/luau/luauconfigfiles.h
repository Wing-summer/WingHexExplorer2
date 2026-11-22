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

#ifndef LUAUCONFIGFILES_H
#define LUAUCONFIGFILES_H

#include <QString>
#include <QStringList>

class LuauConfigFiles {
public:
    struct Selection {
        QString jsonPath;
        QString luauPath;

        inline bool isAmbiguous() const {
            return !jsonPath.isEmpty() && !luauPath.isEmpty();
        }
    };

public:
    // Configuration discovery is shared; callers retain their own parsing,
    // inheritance, diagnostics and execution/cancellation policies.
    static Selection find(const QString &directory,
                          const QString &repositoryRoot = {},
                          const QString &readRoot = {});
    static bool allowsDirectory(const QString &directory,
                                const QStringList &allowedRoots,
                                const QStringList &scriptStoreRoots);
};

#endif // LUAUCONFIGFILES_H
