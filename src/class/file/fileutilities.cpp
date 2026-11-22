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

#include "fileutilities.h"

#include <limits>
#include <utility>

#include <QDir>
#include <QFile>
#include <QFileInfo>

QString FileUtilities::fileName(const QString &path) {
    return QFileInfo(path).fileName();
}

QString FileUtilities::suffix(const QString &path) {
    return QFileInfo(path).suffix();
}

QString FileUtilities::absoluteParentPath(const QString &path) {
    return QFileInfo(path).absolutePath();
}

QString FileUtilities::canonicalFilePath(const QString &path) {
    return QFileInfo(path).canonicalFilePath();
}

bool FileUtilities::isFile(const QString &path) {
    return QFileInfo(path).isFile();
}

QString FileUtilities::filePath(const QString &directory, const QString &path) {
    return QDir(directory).filePath(path);
}

QString FileUtilities::relativeFilePath(const QString &directory,
                                        const QString &path) {
    return QDir(directory).relativeFilePath(path);
}

QFileInfoList FileUtilities::directoryEntries(const QString &directory,
                                              QDir::Filters filters,
                                              const QStringList &nameFilters) {
    return QDir(directory).entryInfoList(nameFilters, filters, QDir::Name);
}

bool FileUtilities::ensureDirectory(const QString &directory) {
    return QDir().mkpath(directory);
}

bool FileUtilities::removeEmptyDirectory(const QString &directory) {
    return QDir().rmdir(directory);
}

bool FileUtilities::renamePath(const QString &source,
                               const QString &destination) {
    return QDir().rename(source, destination);
}

QString FileUtilities::cleanRelativePath(const QString &path) {
    if (path.isEmpty() || QDir::isAbsolutePath(path) || path.contains('\\') ||
        path.contains(':') || path.contains(QChar(0))) {
        return {};
    }
    const auto clean = QDir::cleanPath(path);
    if (clean == QStringLiteral("..") ||
        clean.startsWith(QStringLiteral("../"))) {
        return {};
    }
    return clean;
}

QString FileUtilities::normalizedPath(const QString &path) {
    if (path.isEmpty()) {
        return {};
    }
    const QFileInfo info(path);
    const auto canonical = info.canonicalFilePath();
    if (!canonical.isEmpty()) {
        return QDir::cleanPath(canonical);
    }
    const auto absolute = info.absoluteFilePath();
    const auto parent = info.absolutePath();
    if (parent == absolute) {
        return QDir::cleanPath(absolute);
    }
    return QDir::cleanPath(filePath(normalizedPath(parent), info.fileName()));
}

bool FileUtilities::containsPath(const QString &root, const QString &path) {
    const auto normalizedRoot = normalizedPath(root);
    const auto normalized = normalizedPath(path);
    if (normalizedRoot.isEmpty() || normalized.isEmpty()) {
        return false;
    }
#ifdef Q_OS_WIN
    constexpr auto sensitivity = Qt::CaseInsensitive;
#else
    constexpr auto sensitivity = Qt::CaseSensitive;
#endif
    const auto prefix =
        normalizedRoot.endsWith('/') ? normalizedRoot : normalizedRoot + '/';
    return normalized.compare(normalizedRoot, sensitivity) == 0 ||
           normalized.startsWith(prefix, sensitivity);
}

QString FileUtilities::readableFile(const QString &root,
                                    const QString &relative) {
    if (relative.isEmpty() || QDir::isAbsolutePath(relative)) {
        return {};
    }
    const QFileInfo file(filePath(root, relative));
    if (!file.isFile() || !file.isReadable() ||
        !containsPath(root, file.absoluteFilePath())) {
        return {};
    }
    return file.canonicalFilePath();
}

QString FileUtilities::pathIdentity(const QString &path) {
    const auto normalized = normalizedPath(path);
#ifdef Q_OS_WIN
    return normalized.toCaseFolded();
#else
    return normalized;
#endif
}

FileUtilities::DataResult FileUtilities::readData(const QString &path,
                                                  qsizetype sizeLimit) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {ReadError::Read, file.errorString(), {}};
    }
    if (sizeLimit >= 0 && file.size() > sizeLimit) {
        return {ReadError::Size, QStringLiteral("File exceeds size limit"), {}};
    }
    const bool bounded =
        sizeLimit >= 0 && sizeLimit < std::numeric_limits<qsizetype>::max();
    auto bytes = bounded ? file.read(sizeLimit + 1) : file.readAll();
    if (file.error() != QFile::NoError) {
        return {ReadError::Read, file.errorString(), {}};
    }
    if (sizeLimit >= 0 && bytes.size() > sizeLimit) {
        return {ReadError::Size, QStringLiteral("File exceeds size limit"), {}};
    }
    return {ReadError::None, {}, std::move(bytes)};
}
