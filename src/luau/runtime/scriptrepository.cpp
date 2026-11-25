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

#include <QBuffer>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

#include "class/file/fileutilities.h"
#include "class/settings/localizedmetadata.h"
#include "luau/plugin/scriptpluginpackage.h"
#include "scriptfile.h"

namespace {
constexpr qint64 MaxManifestBytes = 1024 * 1024;
constexpr qsizetype MaxIconBytes = 8 * 1024 * 1024;
constexpr auto ManifestName = QLatin1StringView(".wingscripts.json");

ScriptRepository::Result manifestFailure(const QString &manifest,
                                         ScriptRepository::Error error,
                                         const QString &reason) {
    return {error, manifest + QStringLiteral(": ") + reason, {}};
}

struct ManifestResult {
    ScriptRepository::Result result;
    QJsonObject object;
};

ManifestResult readManifest(const QString &manifest, const QString &root) {
    using Error = ScriptRepository::Error;
    if (!QFileInfo::exists(manifest)) {
        return {};
    }
    if (!FileUtilities::containsPath(root, manifest)) {
        return {manifestFailure(manifest, Error::Read,
                                QStringLiteral("Manifest outside repository")),
                {}};
    }

    const auto data = FileUtilities::readData(manifest, MaxManifestBytes);
    const auto document = QJsonDocument::fromJson(data.bytes);
    if (!data || !document.isObject()) {
        return {manifestFailure(manifest, Error::Json,
                                QStringLiteral("Invalid repository JSON")),
                {}};
    }

    const auto object = document.object();
    const auto hexmenu = object.value(QStringLiteral("hexmenu"));
    const auto icon = object.value(QStringLiteral("icon"));
    if ((!hexmenu.isUndefined() && !hexmenu.isBool()) ||
        (!icon.isUndefined() && !icon.isString())) {
        return {
            manifestFailure(manifest, Error::Metadata,
                            QStringLiteral("Invalid category icon or hexmenu")),
            {}};
    }
    for (const auto &key :
         {"name", "author", "license", "homepage", "comment"}) {
        if (!LocalizedMetadata::isString(object.value(QLatin1String(key)))) {
            return {manifestFailure(manifest, Error::Metadata,
                                    QStringLiteral("Invalid display metadata")),
                    {}};
        }
    }
    return {{}, object};
}

QString writeFile(const QString &path, const QByteArray &data) {
    QSaveFile output(path);
    if (!output.open(QIODevice::WriteOnly) ||
        output.write(data) != data.size() || !output.commit()) {
        return output.errorString();
    }
    return {};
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
    const auto manifest = FileUtilities::filePath(root, QString(ManifestName));
    const auto loaded = readManifest(manifest, root);
    if (!loaded.result) {
        return loaded.result;
    }
    const auto &object = loaded.object;
    const auto repositoryRoot = FileUtilities::normalizedPath(root);
    Repository repository;
    repository.rawName = FileUtilities::fileName(QDir::cleanPath(root));
    repository.manifestName = object.value(QStringLiteral("name"));
    repository.name =
        LocalizedMetadata::string(repository.manifestName, locale);
    if (repository.name.trimmed().isEmpty()) {
        repository.name = repository.rawName;
    }
    repository.version = object.value(QStringLiteral("version")).toString();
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

QString ScriptRepository::iconRelativePath(const QString &root,
                                           const QString &path) {
    if (!QDir::isAbsolutePath(path)) {
        return {};
    }
    const auto canonicalRoot = FileUtilities::normalizedPath(root);
    for (const auto &directory : {root, canonicalRoot}) {
        const auto relative = FileUtilities::cleanRelativePath(
            FileUtilities::relativeFilePath(directory, path));
        if (!FileUtilities::readableFile(root, relative).isEmpty()) {
            return relative;
        }
    }
    return {};
}

ScriptRepository::Result
ScriptRepository::writeProperties(const QString &root, const QString &locale,
                                  const Properties &properties) {
    const auto manifest = FileUtilities::filePath(root, QString(ManifestName));
    if (!QFileInfo(root).isDir() || QFileInfo(manifest).isSymLink()) {
        return manifestFailure(
            manifest, Error::Write,
            QStringLiteral("Invalid repository manifest path"));
    }
    auto loaded = readManifest(manifest, root);
    if (!loaded.result) {
        return loaded.result;
    }

    const auto original = loaded.object;
    auto &object = loaded.object;
    if (properties.name) {
        if (!LocalizedMetadata::isString(*properties.name)) {
            return manifestFailure(manifest, Error::Metadata,
                                   QStringLiteral("Invalid repository name"));
        }
        object.insert(QStringLiteral("name"), *properties.name);
    }
    if (properties.hexmenu !=
        object.value(QStringLiteral("hexmenu")).toBool()) {
        object.insert(QStringLiteral("hexmenu"), properties.hexmenu);
    }

    if (properties.iconSource) {
        if (properties.iconSource->isEmpty()) {
            object.remove(QStringLiteral("icon"));
        } else {
            const auto relative =
                iconRelativePath(root, *properties.iconSource);
            if (relative.isEmpty()) {
                return manifestFailure(
                    *properties.iconSource, Error::Image,
                    QStringLiteral("Icon must be inside the repository"));
            }
            const auto path = FileUtilities::readableFile(root, relative);
            const auto input = FileUtilities::readData(path, MaxIconBytes);
            if (!input) {
                return manifestFailure(path, Error::Image, input.message);
            }
            QBuffer buffer;
            buffer.setData(input.bytes);
            buffer.open(QIODevice::ReadOnly);
            QImageReader reader(&buffer);
            if (reader.read().isNull()) {
                return manifestFailure(path, Error::Image,
                                       reader.errorString());
            }
            object.insert(QStringLiteral("icon"), relative);
        }
    }
    const auto icon = object.value(QStringLiteral("icon")).toString();
    if (!icon.isEmpty() && FileUtilities::readableFile(root, icon).isEmpty()) {
        return manifestFailure(manifest, Error::Metadata,
                               QStringLiteral("Invalid icon: %1").arg(icon));
    }
    if (object != original) {
        const auto bytes = QJsonDocument(object).toJson();
        if (bytes.size() > MaxManifestBytes) {
            return manifestFailure(
                manifest, Error::Write,
                QStringLiteral("Repository manifest exceeds the size limit"));
        }
        const auto error = writeFile(manifest, bytes);
        if (!error.isEmpty()) {
            return manifestFailure(manifest, Error::Write, error);
        }
    }
    return read(root, locale);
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
