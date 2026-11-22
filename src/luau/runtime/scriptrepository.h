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

#ifndef SCRIPTREPOSITORY_H
#define SCRIPTREPOSITORY_H

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

class ScriptRepository {
public:
    enum class Error { None, Read, Json, Metadata };

    struct Entry {
        QString path;
        QString name;
        QByteArray iconData;
    };

    struct Repository {
        QString rawName;
        QString name;
        QString icon;
        QString author;
        QString license;
        QString homepage;
        QString comment;
        bool hexmenu = false;
        QList<Entry> entries;
    };

    struct Result {
        Error error = Error::None;
        QString message;
        Repository repository;

        inline explicit operator bool() const { return error == Error::None; }
    };

    struct ScanResult {
        QList<Repository> repositories;
        QStringList errors;
    };

public:
    static ScanResult scan(const QString &storeRoot, const QString &locale);
    // Store roots contain repository directories, not modules or entry files.
    static QString rootForPath(const QString &path,
                               const QStringList &storeRoots);
    static Result read(const QString &root, const QString &locale);
};

#endif // SCRIPTREPOSITORY_H
