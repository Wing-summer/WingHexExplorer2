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

#include <optional>

#include <QByteArray>
#include <QJsonValue>
#include <QList>
#include <QString>
#include <QStringList>

class ScriptRepository {
public:
    enum class Error { None, Read, Json, Metadata, Image, Write };

    struct Entry {
        QString path;
        QString name;
        QByteArray iconData;
    };

    struct Repository {
        QString rawName;
        QString name;
        QJsonValue manifestName{QJsonValue::Undefined};
        QString icon;
        QString author;
        QString version;
        QString license;
        QString homepage;
        QString comment;
        bool hexmenu = false;
        QList<Entry> entries;
    };

    struct Properties {
        // An undefined value removes the name. An absent value keeps it.
        std::optional<QJsonValue> name;
        // Select an absolute path inside the repository. An empty value resets
        // the icon and an absent value keeps it.
        std::optional<QString> iconSource;
        bool hexmenu = false;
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
    static QString iconRelativePath(const QString &root, const QString &path);
    static Result writeProperties(const QString &root, const QString &locale,
                                  const Properties &properties);
};

#endif // SCRIPTREPOSITORY_H
