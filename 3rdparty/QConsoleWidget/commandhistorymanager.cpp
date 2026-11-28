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

#include "commandhistorymanager.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>

#include "class/file/fileutilities.h"
#include "utilities.h"

constexpr auto CommandFileSizeLimit = 4 * 1024 * 1024;

QStringList CommandHistoryManager::load() {
    const auto path = getHistoryPath();
    if (path.isEmpty()) {
        return {};
    }
    const auto data = FileUtilities::readData(path, CommandFileSizeLimit);
    if (!data) {
        return {};
    }
    const auto document = QJsonDocument::fromJson(data.bytes);
    if (!document.isArray()) {
        return {};
    }
    QStringList entries;
    for (auto &&entry : document.array()) {
        if (!entry.isString()) {
            return {};
        }
        entries.append(entry.toString());
    }
    return entries;
}

QFileDevice::FileError CommandHistoryManager::save(const QStringList &strings) {
    const auto path = getHistoryPath();
    if (path.isEmpty() || !FileUtilities::ensureDirectory(
                              FileUtilities::absoluteParentPath(path))) {
        return QFileDevice::OpenError;
    }
    QFile file(path);
    if (!file.open(QFile::WriteOnly | QFile::Truncate)) {
        return file.error();
    }
    if (strings.isEmpty()) {
        return QFileDevice::NoError;
    }

    QJsonArray entries;
    // Startup prepends each entry, so write the oldest entry first.
    for (auto it = strings.crbegin(); it != strings.crend(); ++it) {
        entries.append(*it);
    }
    const auto contents = QJsonDocument(entries).toJson();
    if (file.write(contents) != contents.size() || !file.flush()) {
        return file.error() == QFileDevice::NoError ? QFileDevice::WriteError
                                                    : file.error();
    }
    return QFileDevice::NoError;
}

QString CommandHistoryManager::getHistoryPath() {
    const auto directory = Utilities::getAppDataPath();
    if (directory.isEmpty()) {
        return {};
    }
    return FileUtilities::filePath(directory,
                                   QStringLiteral(".command_history.lst"));
}
