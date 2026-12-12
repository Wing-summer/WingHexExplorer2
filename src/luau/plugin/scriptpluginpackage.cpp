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

#include "scriptpluginpackage.h"

#include <exception>
#include <utility>

#include <QBuffer>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>
#include <qmicroz.h>

#include "class/file/fileutilities.h"
#include "class/security/wingcert.h"
#include "luau/runtime/scriptchunk.h"
#include "luau/runtime/scriptfile.h"
#include "luau/scriptbuild.h"

namespace {
using Kind = ScriptPluginPackage::Kind;
constexpr int MaxArchiveEntries = 4096;
constexpr qint64 MaxEntrySize = 16 * 1024 * 1024;
constexpr qint64 MaxExpandedSize = 64 * 1024 * 1024;

ScriptPluginResult packageFailure(const QString &message,
                                  const QString &path = {}) {
    return {ScriptPluginError::Package, message, path};
}

std::optional<Kind> kindForArchive(const QString &path) {
    switch (ScriptFiles::kind(path)) {
    case ScriptFiles::Kind::PluginBundle:
        return Kind::Plugin;
    case ScriptFiles::Kind::DeviceBundle:
        return Kind::Device;
    case ScriptFiles::Kind::ScriptBundle:
        return Kind::Script;
    default:
        return std::nullopt;
    }
}

std::optional<Kind> bundleKind(const QJsonObject &metadata) {
    const auto kind = metadata.value(QStringLiteral("kind")).toString();
    if (kind == QStringLiteral("plugin")) {
        return Kind::Plugin;
    }
    if (kind == QStringLiteral("device")) {
        return Kind::Device;
    }
    if (kind == QStringLiteral("script")) {
        return Kind::Script;
    }
    return std::nullopt;
}

ScriptPluginResult readArchive(QByteArrayView bytes,
                               QHash<QString, QByteArray> &files) {
    const QMicroz archive(QByteArray::fromRawData(bytes.data(), bytes.size()));
    if (!archive) {
        return packageFailure(QStringLiteral("Invalid plugin archive"));
    }
    const auto count = archive.count();
    if (count <= 0 || count > MaxArchiveEntries) {
        return packageFailure(QStringLiteral("Invalid plugin archive"));
    }

    qint64 total = 0;
    QSet<QString> names;
    for (int index = 0; index < count; ++index) {
        auto name = archive.name(index);
        const bool directory = name.endsWith('/');
        if (directory) {
            name.chop(1);
        }
        const auto size = archive.sizeUncompressed(index);
        const auto folded = name.toCaseFolded();
        if (name.isEmpty() || FileUtilities::cleanRelativePath(name) != name ||
            names.contains(folded) || size < 0 || size > MaxEntrySize) {
            return packageFailure(
                QStringLiteral("Invalid or duplicate archive path: %1")
                    .arg(name));
        }
        names.insert(folded);
        if (size > MaxExpandedSize - total) {
            return packageFailure(
                QStringLiteral("Plugin archive exceeds size limit"));
        }
        total += size;
        if (directory) {
            continue;
        }
        auto data = archive.extractData(index);
        if (data.isNull() || data.size() != size) {
            return packageFailure(
                QStringLiteral("Cannot read archive entry: %1").arg(name));
        }
        files.insert(name, std::move(data));
    }
    return {};
}
} // namespace

bool ScriptPluginPackage::hasZipSignature(QByteArrayView header) {
    // Routing only: load() validates the complete archive.
    return QMicroz::isArchive(
        QByteArray::fromRawData(header.data(), header.size()));
}

ScriptPluginResult ScriptPluginPackage::load(const QString &path) {
    if (m_files) {
        return packageFailure(QStringLiteral("Package is already loaded"));
    }
    const auto kind = kindForArchive(path);
    if (!kind) {
        return packageFailure(QStringLiteral("Unsupported bundle extension"),
                              path);
    }
    const QFileInfo package(path);
    if (!package.isFile()) {
        return packageFailure(QStringLiteral("Invalid plugin package size"),
                              path);
    }
    auto archive = FileUtilities::readData(path, MaxArchiveSize);
    if (archive.error == FileUtilities::ReadError::Size ||
        (archive && archive.bytes.isEmpty())) {
        return packageFailure(QStringLiteral("Invalid plugin package size"),
                              path);
    }
    if (!archive) {
        return packageFailure(archive.message, path);
    }
    auto &bytes = archive.bytes;
    if (!hasZipSignature(bytes)) {
        return packageFailure(
            QStringLiteral("Missing ZIP signature in plugin package"), path);
    }

    QHash<QString, QByteArray> files;
    const auto payload = WingCert::contentWithoutSignature(bytes);
    const auto unpacked = readArchive(payload, files);
    if (!unpacked) {
        return unpacked;
    }
    Index index;
    const auto indexed = readIndex(files, *kind, path, index);
    if (!indexed) {
        return indexed;
    }

    const auto fingerprint =
        QByteArray::fromHex(index.metadata.value(QStringLiteral("certificate"))
                                .toString()
                                .toLatin1());
    if (payload.size() != bytes.size() || !fingerprint.isEmpty() ||
        WingCert::requiresCertificate(package)) {
        QBuffer signedContent(&bytes);
        signedContent.open(QIODevice::ReadOnly);
        if (!WingCert::instance().verify(signedContent, fingerprint)) {
            return packageFailure(
                QStringLiteral("Bundle certificate verification failed"), path);
        }
    }
    return install(std::move(files), std::move(index), path);
}

ScriptPluginResult
ScriptPluginPackage::readIndex(const QHash<QString, QByteArray> &files,
                               Kind kind, const QString &path, Index &index) {
    const auto indexName = QStringLiteral("bundle.json");
    const auto document = QJsonDocument::fromJson(files.value(indexName));
    if (!document.isObject()) {
        return packageFailure(
            QStringLiteral(
                "Invalid bundle.json; rebuild legacy script packages"),
            path);
    }

    index.metadata = document.object();
    const auto &metadata = index.metadata;
    const auto modules = metadata.value(QStringLiteral("modules"));
    const auto resources = metadata.value(QStringLiteral("resources"));
    if (bundleKind(metadata) != kind || !modules.isArray() ||
        !resources.isArray()) {
        return packageFailure(
            QStringLiteral("Invalid bundle metadata or package type"), path);
    }
    const auto mode = metadata.value(QStringLiteral("mode")).toString();
    const bool bytecode = mode == QStringLiteral("bytecode");
    if (!bytecode && mode != QStringLiteral("source")) {
        return packageFailure(QStringLiteral("Invalid bundle mode"), path);
    }
    const auto moduleKind =
        bytecode ? ScriptFiles::Kind::Bytecode : ScriptFiles::Kind::Source;
    for (auto &&value : modules.toArray()) {
        const auto name = value.toString();
        const auto file = files.constFind(name);
        if (file == files.cend() || index.modules.contains(name) ||
            ScriptFiles::kind(name) != moduleKind) {
            return packageFailure(
                QStringLiteral("Invalid executable module list"), path);
        }
        if (file->size() > DefaultScriptFileSizeLimit) {
            return packageFailure(
                QStringLiteral("Executable module exceeds size limit"), path);
        }
        if (bytecode && !decodeScriptBytecode(file.value())) {
            return packageFailure(QStringLiteral("Invalid bundle bytecode"),
                                  path);
        }
        index.modules.insert(name);
    }

    for (auto &&value : resources.toArray()) {
        const auto name = value.toString();
        if (!files.contains(name) || index.resources.contains(name) ||
            index.modules.contains(name) || name == indexName) {
            return packageFailure(
                QStringLiteral("Invalid or overlapping resource list"), path);
        }
        index.resources.insert(name);
    }
    if (!index.modules.contains(
            metadata.value(QStringLiteral("entry")).toString())) {
        return packageFailure(
            QStringLiteral("Entry is not an executable module"), path);
    }
    for (const auto *key : {"icon", "readme", "license"}) {
        const auto resource = metadata.value(QLatin1String(key)).toString();
        if (!resource.isEmpty() && !index.resources.contains(resource)) {
            return packageFailure(
                QStringLiteral("Metadata refers to an undeclared resource"),
                path);
        }
    }
    return {};
}

ScriptPluginResult
ScriptPluginPackage::loadProject(const ScriptProject &project) {
    if (m_files) {
        return packageFailure(QStringLiteral("Package is already loaded"),
                              project.path);
    }
    auto collected = ScriptBuild::collect(project);
    if (!collected) {
        return packageFailure(collected.message, project.path);
    }
    auto modules = collected.modules.values();
    modules.sort();
    Index index{ScriptBuild::bundleMetadata(project, collected, modules,
                                            project.entry, false),
                std::move(collected.modules), std::move(collected.resources)};
    QHash<QString, QByteArray> files;
    files.reserve(collected.files.size());
    for (auto it = collected.files.begin(); it != collected.files.end(); ++it) {
        files.insert(it.key(), std::move(it.value()));
    }
    const auto installed =
        install(std::move(files), std::move(index), project.path);
    if (installed) {
        m_sourceRoot = project.root;
    }
    return installed;
}

ScriptPluginResult
ScriptPluginPackage::install(QHash<QString, QByteArray> files, Index index,
                             const QString &path) {
    for (const auto &key : {QStringLiteral("id"), QStringLiteral("name")}) {
        const auto value = index.metadata.value(key).toString().trimmed();
        if (value.isEmpty()) {
            return packageFailure(QStringLiteral("Invalid bundle identity"),
                                  path);
        }
        index.metadata.insert(key, value);
    }
    try {
        m_files = std::make_unique<MemoryFileSystem>(std::move(files));
    } catch (const std::exception &exception) {
        return packageFailure(QString::fromUtf8(exception.what()), path);
    }
    m_index = std::move(index);
    return {};
}

ScriptPluginPackage::Kind ScriptPluginPackage::kind() const {
    return bundleKind(m_index.metadata).value_or(Kind::Plugin);
}

QJsonObject ScriptPluginPackage::manifest() const {
    auto metadata = m_index.metadata;
    for (const auto &[key, field] :
         {qMakePair("Id", "id"), qMakePair("Version", "version"),
          qMakePair("Author", "author"), qMakePair("CertID", "certificate")}) {
        metadata.insert(QLatin1String(key),
                        metadata.value(QLatin1String(field)));
    }
    return metadata;
}

QString ScriptPluginPackage::entryPath() const {
    const auto entry =
        m_index.metadata.value(QStringLiteral("entry")).toString();
    return FileUtilities::filePath(rootPath(), entry);
}

std::optional<QByteArray>
ScriptPluginPackage::readResource(const QString &relative) const {
    return m_files ? m_files->read(relative) : std::nullopt;
}

ScriptPluginResult
ScriptPluginPackage::resourcePath(const QString &relative) const {
    const auto path = m_files ? m_files->filePath(relative) : QString();
    if (path.isEmpty()) {
        return {ScriptPluginError::Resource,
                QStringLiteral("Package resource not found"),
                {}};
    }
    return {ScriptPluginError::None, {}, path};
}
