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

#ifndef FILEUTILITIES_H
#define FILEUTILITIES_H

#include <QByteArray>
#include <QDir>
#include <QFileInfoList>
#include <QString>
#include <QStringList>

class FileUtilities {
public:
    enum class ReadError { None, Read, Size };

    struct DataResult {
        ReadError error = ReadError::None;
        QString message;
        QByteArray bytes;

        inline explicit operator bool() const {
            return error == ReadError::None;
        }
    };

public:
    static QString fileName(const QString &path);
    static QString suffix(const QString &path);
    static QString absoluteParentPath(const QString &path);
    // Returns an empty path if the file or directory does not exist.
    static QString canonicalFilePath(const QString &path);
    static bool isFile(const QString &path);

    // Resolves relative paths against directory. Absolute paths pass through.
    static QString filePath(const QString &directory, const QString &path);
    static QString relativeFilePath(const QString &directory,
                                    const QString &path);
    // List matching directory entries in name order.
    static QFileInfoList directoryEntries(const QString &directory,
                                          QDir::Filters filters,
                                          const QStringList &nameFilters = {});
    static bool ensureDirectory(const QString &directory);
    static bool removeEmptyDirectory(const QString &directory);
    static bool renamePath(const QString &source, const QString &destination);

    // Returns an empty string for invalid paths. "." names the root.
    static QString cleanRelativePath(const QString &path);

    // Resolve symlinks in existing components, including parents of unsaved
    // files.
    static QString normalizedPath(const QString &path);
    static QString pathIdentity(const QString &path);
    // Includes the root itself; respects component boundaries and platform
    // casing.
    static bool containsPath(const QString &root, const QString &path);
    // Relative, readable regular file whose canonical path stays inside root.
    static QString readableFile(const QString &root, const QString &relative);
    static DataResult readData(const QString &path, qsizetype sizeLimit);
};

#endif // FILEUTILITIES_H
