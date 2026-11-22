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

#include "scriptrepository.h"

#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>

#include "class/file/fileutilities.h"
#include "class/settings/localizedmetadata.h"
#include "luau/plugin/scriptpluginpackage.h"
#include "scriptfile.h"

namespace {
constexpr qint64 MaxManifestBytes = 1024 * 1024;

ScriptRepository::Result manifestFailure(const QString &manifest,
                                         ScriptRepository::Error error,
                                         const QString &reason) {
    return {error, manifest + QStringLiteral(": ") + reason, {}};
}

} // namespace

QString ScriptRepository::rootForPath(const QString &path,
                                      const QStringList &storeRoots) {
    const auto normalized = FileUtilities::normalizedPath(path);
    for (const auto &store : storeRoots) {
        const auto root = FileUtilities::normalizedPath(store);
        if (!FileUtilities::containsPath(root, normalized) ||
            normalized == root) {
            continue;
        }
        const auto relative = FileUtilities::relativeFilePath(root, normalized);
        const auto directory =
            FileUtilities::filePath(root, relative.section('/', 0, 0));
        if (QFileInfo(directory).isDir()) {
            return FileUtilities::normalizedPath(directory);
        }
    }
    return {};
}

ScriptRepository::Result ScriptRepository::read(const QString &root,
                                                const QString &locale) {
    const auto manifest =
        FileUtilities::filePath(root, QStringLiteral(".wingscripts.json"));
    QJsonObject object;
    if (QFileInfo::exists(manifest)) {
        if (!FileUtilities::containsPath(root, manifest)) {
            return manifestFailure(
                manifest, Error::Read,
                QStringLiteral("Manifest outside repository"));
        }
        const auto data = FileUtilities::readData(manifest, MaxManifestBytes);
        QJsonParseError error;
        const auto document = QJsonDocument::fromJson(data.bytes, &error);
        if (!data || error.error != QJsonParseError::NoError ||
            !document.isObject()) {
            return manifestFailure(manifest, Error::Json,
                                   QStringLiteral("Invalid repository JSON"));
        }
        object = document.object();
        if ((!object.value(QStringLiteral("hexmenu")).isUndefined() &&
             !object.value(QStringLiteral("hexmenu")).isBool()) ||
            (!object.value(QStringLiteral("icon")).isUndefined() &&
             !object.value(QStringLiteral("icon")).isString())) {
            return manifestFailure(
                manifest, Error::Metadata,
                QStringLiteral("Invalid category icon or hexmenu"));
        }
        for (const auto &key :
             {"name", "author", "license", "homepage", "comment"}) {
            if (!LocalizedMetadata::isString(
                    object.value(QLatin1String(key)))) {
                return manifestFailure(
                    manifest, Error::Metadata,
                    QStringLiteral("Invalid display metadata"));
            }
        }
    }
    const auto repositoryRoot = FileUtilities::normalizedPath(root);
    Repository repository;
    repository.rawName = FileUtilities::fileName(QDir::cleanPath(root));
    repository.name =
        LocalizedMetadata::string(object.value(QStringLiteral("name")), locale);
    if (repository.name.trimmed().isEmpty()) {
        repository.name = repository.rawName;
    }
    repository.author = LocalizedMetadata::string(
        object.value(QStringLiteral("author")), locale);
    repository.license = LocalizedMetadata::string(
        object.value(QStringLiteral("license")), locale);
    repository.homepage = LocalizedMetadata::string(
        object.value(QStringLiteral("homepage")), locale);
    repository.comment = LocalizedMetadata::string(
        object.value(QStringLiteral("comment")), locale);
    repository.hexmenu = object.value(QStringLiteral("hexmenu")).toBool();
    const auto icon = object.value(QStringLiteral("icon")).toString();
    if (!icon.isEmpty()) {
        repository.icon = FileUtilities::readableFile(repositoryRoot, icon);
        if (repository.icon.isEmpty()) {
            return manifestFailure(
                manifest, Error::Metadata,
                QStringLiteral("Invalid icon: %1").arg(icon));
        }
    }
    const auto files = FileUtilities::directoryEntries(root, QDir::Files);
    for (const auto &file : files) {
        const auto path =
            FileUtilities::readableFile(repositoryRoot, file.fileName());
        if (path.isEmpty()) {
            continue;
        }
        Entry entry;
        entry.path = path;
        entry.name = file.completeBaseName();
        if (ScriptFiles::kind(path) == ScriptFiles::Kind::ScriptBundle) {
            ScriptPluginPackage package;
            const auto loaded = package.load(path);
            if (!loaded) {
                qWarning().noquote() << path << loaded.message;
                continue;
            }
            const auto metadata = package.metadata();
            entry.name =
                metadata.value(QStringLiteral("name")).toString(entry.name);
            const auto image = package.readResource(
                metadata.value(QStringLiteral("icon")).toString());
            if (image) {
                entry.iconData = *image;
            }
        } else if (!isScriptEntryPath(path) ||
                   scriptChunkFormat(path) != ScriptChunkFormat::Source) {
            continue;
        }
        repository.entries.append(entry);
    }
    return {Error::None, {}, repository};
}

ScriptRepository::ScanResult ScriptRepository::scan(const QString &storeRoot,
                                                    const QString &locale) {
    ScanResult scanResult;
    const auto directories = FileUtilities::directoryEntries(
        storeRoot, QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot);
    for (const auto &directory : directories) {
        const auto path = directory.absoluteFilePath();
        if (!FileUtilities::containsPath(storeRoot, path)) {
            scanResult.errors.append(
                path + QStringLiteral(": Repository outside store"));
            continue;
        }
        const auto result = read(path, locale);
        if (result) {
            scanResult.repositories.append(result.repository);
        } else {
            scanResult.errors.append(result.message);
        }
    }
    return scanResult;
}
