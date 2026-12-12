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

#include "scriptbuild.h"

#include <utility>

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QTemporaryDir>
#include <qmicroz.h>

#include "Luau/Ast.h"
#include "Luau/Parser.h"

#include "class/file/fileutilities.h"
#include "class/security/wingcert.h"
#include "luaumoduleresolver.h"
#include "plugin/scriptpluginpackage.h"
#include "runtime/scriptfile.h"

namespace {
constexpr qsizetype MaxProjectFiles = 4095;
constexpr qsizetype MaxResourceSize = 16 * 1024 * 1024;
constexpr qint64 MaxExpandedSize = 64 * 1024 * 1024;

ScriptProjectFiles collectionFailure(ScriptProjectFiles result,
                                     const QString &message) {
    result.error = ScriptBuildError::Project;
    result.message = message;
    return result;
}

ScriptBuildResult writeArtifact(const QString &path, const QByteArray &bytes) {
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() ||
        !file.commit()) {
        return {ScriptBuildError::Write, file.errorString()};
    }
    return {};
}

ScriptBuildResult writeBundle(const QString &output, const BufList &files,
                              const QJsonObject &metadata,
                              const QString &privateKey) {
    QTemporaryDir staging;
    const auto path =
        FileUtilities::filePath(staging.path(), QStringLiteral("bundle.zip"));
    if (!staging.isValid() || !QMicroz::compress(files, path)) {
        return {ScriptBuildError::Write,
                ScriptBuild::tr("Could not write bundle.")};
    }
    auto staged =
        FileUtilities::readData(path, ScriptPluginPackage::MaxArchiveSize);
    if (staged.error == FileUtilities::ReadError::Size) {
        return {ScriptBuildError::Package,
                ScriptBuild::tr("Project exceeds bundle size limits.")};
    }
    if (!staged) {
        return {ScriptBuildError::Write,
                ScriptBuild::tr("Could not write bundle.")};
    }
    auto &archive = staged.bytes;
    {
        const QMicroz written(archive);
        if (!written || written.count() != files.size()) {
            return {ScriptBuildError::Write,
                    ScriptBuild::tr("Could not write bundle.")};
        }
    }
    if (!privateKey.isEmpty()) {
        auto signedData =
            WingCert::sign(archive, privateKey,
                           metadata.value(QStringLiteral("certificate"))
                               .toString()
                               .toLatin1());
        if (!signedData) {
            return {ScriptBuildError::Signature, signedData.message};
        }
        archive = std::move(signedData.bytes);
    }
    if (archive.size() > ScriptPluginPackage::MaxArchiveSize) {
        return {ScriptBuildError::Package,
                ScriptBuild::tr("Project exceeds bundle size limits.")};
    }
    return writeArtifact(output, archive);
}

ScriptBuildResult publishDirectory(const QString &output,
                                   QMap<QString, QByteArray> files,
                                   const QString &projectPath) {
    const QFileInfo destination(output);
    const auto marker = QStringLiteral(".wingluau-build");
    const auto owner = projectPath.toUtf8();
    const bool existed = destination.exists();
    if (existed) {
        if (!destination.isDir() || destination.isSymLink()) {
            return {ScriptBuildError::Write,
                    ScriptBuild::tr(
                        "Output is not a previous build of this project.")};
        }
        const auto previous =
            readScriptData(FileUtilities::filePath(output, marker),
                           ScriptBuild::MaxProjectFileSize);
        if (!previous || previous.bytes != owner) {
            return {ScriptBuildError::Write,
                    ScriptBuild::tr(
                        "Output is not a previous build of this project.")};
        }
    }
    files.insert(marker, owner);
    const auto outputParent = destination.absolutePath();
    QTemporaryDir staging(FileUtilities::filePath(
        outputParent, QStringLiteral(".wingluau-XXXXXX")));
    if (!staging.isValid()) {
        return {ScriptBuildError::Write,
                ScriptBuild::tr("Cannot stage build output.")};
    }
    const auto stagingPath = staging.path();
    for (auto it = files.cbegin(); it != files.cend(); ++it) {
        const auto path = FileUtilities::filePath(stagingPath, it.key());
        const auto directory = FileUtilities::absoluteParentPath(path);
        if (!FileUtilities::ensureDirectory(directory)) {
            return {ScriptBuildError::Write,
                    ScriptBuild::tr("Cannot create output directory.")};
        }
        const auto written = writeArtifact(path, it.value());
        if (!written) {
            return written;
        }
    }
    QTemporaryDir backup(FileUtilities::filePath(
        outputParent, QStringLiteral(".wingluau-backup-XXXXXX")));
    const auto backupPath = backup.path();
    if (!backup.isValid() || !FileUtilities::removeEmptyDirectory(backupPath)) {
        return {ScriptBuildError::Write,
                ScriptBuild::tr("Cannot stage previous output.")};
    }
    if (existed && !FileUtilities::renamePath(output, backupPath)) {
        return {ScriptBuildError::Write,
                ScriptBuild::tr("Cannot stage previous output.")};
    }
    if (!FileUtilities::renamePath(stagingPath, output)) {
        if (existed && !FileUtilities::renamePath(backupPath, output)) {
            backup.setAutoRemove(false);
            return {ScriptBuildError::Write,
                    ScriptBuild::tr("Cannot restore previous output at %1")
                        .arg(backupPath)};
        }
        return {ScriptBuildError::Write,
                ScriptBuild::tr("Cannot publish build output.")};
    }
    staging.setAutoRemove(false);
    return {};
}

bool normalizeProjectIdentity(QJsonObject &metadata) {
    const auto id = metadata.value(QStringLiteral("id")).toString().trimmed();
    const auto name =
        metadata.value(QStringLiteral("name")).toString().trimmed();
    if (id.isEmpty() || name.isEmpty()) {
        return false;
    }
    metadata.insert(QStringLiteral("id"), id);
    metadata.insert(QStringLiteral("name"), name);
    return true;
}

bool isProjectKind(const QString &kind) {
    return kind == QStringLiteral("script") ||
           kind == QStringLiteral("plugin") || kind == QStringLiteral("device");
}

struct RequireVisitor : Luau::AstVisitor {
    QStringList imports;
    QList<int> dynamicLines;

    inline virtual bool visit(Luau::AstExprCall *call) override {
        auto global = call->func->as<Luau::AstExprGlobal>();
        if (!global || QString::fromUtf8(global->name.value) !=
                           QStringLiteral("require")) {
            return true;
        }
        if (call->args.size == 1) {
            if (auto value =
                    call->args.data[0]->as<Luau::AstExprConstantString>()) {
                imports.append(QString::fromUtf8(value->value.data,
                                                 qsizetype(value->value.size)));
                return true;
            }
        }
        dynamicLines.append(int(call->location.begin.line) + 1);
        return true;
    }
};

} // namespace

QString ScriptBuild::packageSuffix(const QString &kind) {
    if (kind == QStringLiteral("plugin")) {
        return ScriptFiles::suffix(ScriptFiles::Kind::PluginBundle);
    }
    if (kind == QStringLiteral("device")) {
        return ScriptFiles::suffix(ScriptFiles::Kind::DeviceBundle);
    }
    return ScriptFiles::suffix(ScriptFiles::Kind::ScriptBundle);
}

ScriptProjectResult ScriptBuild::openProject(const QString &path) {
    const QFileInfo info(path);
    if (!info.isFile() || !ScriptFiles::isProject(path)) {
        return {{ScriptBuildError::Project,
                 tr("Open a .wluaproj project file: %1").arg(path)},
                {}};
    }
    const auto data = readScriptData(path, MaxProjectFileSize);
    const auto document =
        data ? QJsonDocument::fromJson(data.bytes) : QJsonDocument();
    if (!document.isObject()) {
        return {{ScriptBuildError::Project,
                 tr("Invalid project JSON: %1").arg(path)},
                {}};
    }
    ScriptProject project;
    project.path = info.canonicalFilePath();
    project.root = info.canonicalPath();
    project.metadata = document.object();
    auto &meta = project.metadata;
    for (const auto &key : {"id", "name", "author", "version", "kind", "entry",
                            "icon", "readme", "license", "certificate"}) {
        const auto value = meta.value(QLatin1String(key));
        if (!value.isUndefined() && !value.isString()) {
            return {{ScriptBuildError::Project,
                     tr("Expected a string: %1").arg(QLatin1String(key))},
                    {}};
        }
    }
    if (!normalizeProjectIdentity(meta)) {
        return {{ScriptBuildError::Project,
                 tr("Project ID and name are required.")},
                {}};
    }
    project.kind =
        meta.value(QStringLiteral("kind")).toString(QStringLiteral("script"));
    if (!isProjectKind(project.kind)) {
        return {{ScriptBuildError::Project, tr("Invalid project type.")}, {}};
    }
    project.entry = meta.value(QStringLiteral("entry")).toString();
    if (project.entry.isEmpty()) {
        const auto entries =
            FileUtilities::directoryEntries(project.root, QDir::Files);
        for (const auto &file : entries) {
            const auto entry = file.fileName();
            if (entry.compare(QStringLiteral("main.luau"),
                              Qt::CaseInsensitive) == 0) {
                if (!project.entry.isEmpty()) {
                    return {{ScriptBuildError::Project,
                             tr("Ambiguous default entry.")},
                            {}};
                }
                project.entry = entry;
            }
        }
        if (project.entry.isEmpty()) {
            project.entry = QStringLiteral("main.luau");
        }
    }
    const auto entry = FileUtilities::cleanRelativePath(project.entry);
    if (ScriptFiles::kind(entry) != ScriptFiles::Kind::Source) {
        return {{ScriptBuildError::Project,
                 tr("Invalid source entry: %1").arg(project.entry)},
                {}};
    }
    project.entry = entry;
    for (const auto &[key, paths] :
         {qMakePair(QLatin1String("resources"), &project.resources),
          qMakePair(QLatin1String("scripts"), &project.scripts)}) {
        const auto value = meta.value(key);
        if (!value.isUndefined() && !value.isArray()) {
            return {{ScriptBuildError::Project,
                     tr("Expected an array: %1").arg(key)},
                    {}};
        }
        for (auto &&item : value.toArray()) {
            const auto path = FileUtilities::cleanRelativePath(item.toString());
            if (path.isEmpty()) {
                return {{ScriptBuildError::Project,
                         tr("Invalid path in %1").arg(key)},
                        {}};
            }
            paths->append(path);
        }
    }
    const auto build = meta.value(QStringLiteral("build"));
    if (!build.isUndefined() && !build.isObject()) {
        return {{ScriptBuildError::Project, tr("Invalid build options.")}, {}};
    }
    const auto options = build.toObject();
    for (const auto &key : {"optimizationLevel", "debugLevel"}) {
        const auto value = options.value(QLatin1String(key));
        if (!value.isUndefined() &&
            (!value.isDouble() || value.toDouble() != value.toInt(-1) ||
             value.toInt(-1) < 0 || value.toInt(-1) > 2)) {
            return {{ScriptBuildError::Project,
                     tr("Compiler levels must be between 0 and 2.")},
                    {}};
        }
    }
    const auto bytecode = options.value(QStringLiteral("packageBytecode"));
    if (!bytecode.isUndefined() && !bytecode.isBool()) {
        return {{ScriptBuildError::Project, tr("Invalid build options.")}, {}};
    }
    project.packageBytecode = bytecode.toBool();
    project.options.optimizationLevel =
        options.value(QStringLiteral("optimizationLevel")).toInt(1);
    project.options.debugLevel =
        options.value(QStringLiteral("debugLevel")).toInt(1);
    project.metadata.insert(QStringLiteral("entry"), project.entry);
    project.metadata.insert(QStringLiteral("kind"), project.kind);
    return {{}, project};
}

ScriptProjectResult ScriptBuild::normalizeProject(ScriptProject project) {
    project.entry = FileUtilities::cleanRelativePath(project.entry);
    if (ScriptFiles::kind(project.entry) != ScriptFiles::Kind::Source ||
        !isProjectKind(project.kind)) {
        return {
            {ScriptBuildError::Project, tr("Invalid project entry or type.")},
            {}};
    }
    if (!normalizeProjectIdentity(project.metadata)) {
        return {{ScriptBuildError::Project,
                 tr("Project ID and name are required.")},
                {}};
    }
    for (auto *paths : {&project.resources, &project.scripts}) {
        for (auto &path : *paths) {
            const auto clean = FileUtilities::cleanRelativePath(path);
            if (clean.isEmpty()) {
                return {{ScriptBuildError::Project,
                         tr("Invalid project path: %1").arg(path)},
                        {}};
            }
            path = clean;
        }
    }
    return {{}, std::move(project)};
}

ScriptBuildResult ScriptBuild::saveProject(const ScriptProject &input) {
    const auto normalized = normalizeProject(input);
    if (!normalized) {
        return normalized;
    }
    const auto &project = normalized.project;
    auto meta = project.metadata;
    meta.insert(QStringLiteral("entry"), project.entry);
    meta.insert(QStringLiteral("kind"), project.kind);
    meta.insert(QStringLiteral("resources"),
                QJsonArray::fromStringList(project.resources));
    meta.insert(QStringLiteral("scripts"),
                QJsonArray::fromStringList(project.scripts));
    auto build = meta.value(QStringLiteral("build")).toObject();
    build.insert(QStringLiteral("optimizationLevel"),
                 project.options.optimizationLevel);
    build.insert(QStringLiteral("debugLevel"), project.options.debugLevel);
    build.insert(QStringLiteral("packageBytecode"), project.packageBytecode);
    meta.insert(QStringLiteral("build"), build);
    return writeArtifact(project.path, QJsonDocument(meta).toJson());
}

ScriptProjectFiles
ScriptBuild::collect(const ScriptProject &project,
                     const QMap<QString, QByteArray> &sources) {
    ScriptProjectFiles result;
    result.metadata = project.metadata;
    const auto &projectRoot = project.root;
    auto resourceDirectories = project.resources;
    resourceDirectories.removeDuplicates();
    for (const auto &directory : std::as_const(resourceDirectories)) {
        const auto root = FileUtilities::filePath(projectRoot, directory);
        const QFileInfo rootInfo(root);
        if (!rootInfo.isDir() || rootInfo.isSymLink() ||
            !FileUtilities::containsPath(projectRoot, root)) {
            return collectionFailure(
                std::move(result),
                tr("Invalid resource directory: %1").arg(directory));
        }
        QDirIterator iterator(root,
                              QDir::Files | QDir::Dirs | QDir::Hidden |
                                  QDir::System | QDir::NoDotAndDotDot,
                              QDirIterator::Subdirectories);
        while (iterator.hasNext()) {
            const auto info = iterator.nextFileInfo();
            if (info.isSymLink()) {
                return collectionFailure(
                    std::move(result),
                    tr("Symbolic links are not resources: %1")
                        .arg(info.filePath()));
            }
            if (!info.isFile()) {
                continue;
            }
            const auto relative =
                FileUtilities::relativeFilePath(projectRoot, info.filePath());
            if (relative.isEmpty() ||
                FileUtilities::cleanRelativePath(relative) != relative ||
                relative == QStringLiteral("bundle.json") ||
                ScriptFiles::isProject(relative)) {
                return collectionFailure(
                    std::move(result),
                    tr("Reserved resource path: %1").arg(relative));
            }
            const auto name = info.fileName();
            if (name == QStringLiteral(".gitignore") ||
                name == QStringLiteral(".wingignore")) {
                continue;
            }
            result.resources.insert(relative);
            if (result.resources.size() > MaxProjectFiles) {
                return collectionFailure(
                    std::move(result),
                    tr("Project exceeds bundle size limits."));
            }
        }
    }
    LuauModuleResolver::Options options;
    options.readRoot = projectRoot;
    LuauModuleResolver resolver(options, {QStringLiteral("winghex")},
                                {projectRoot});
    QStringList pending = project.scripts;
    pending.prepend(project.entry);
    QSet<QString> visitedConfigDirectories;
    while (!pending.isEmpty()) {
        const auto relative = pending.takeLast();
        if (result.modules.contains(relative)) {
            continue;
        }
        const auto path = FileUtilities::readableFile(projectRoot, relative);
        if (path.isEmpty() ||
            ScriptFiles::kind(relative) != ScriptFiles::Kind::Source) {
            return collectionFailure(
                std::move(result),
                tr("Invalid source module: %1").arg(relative));
        }
        result.modules.insert(relative);
        if (result.resources.contains(relative)) {
            return collectionFailure(
                std::move(result),
                tr("File is both a resource and an executable script: %1")
                    .arg(relative));
        }
        QByteArray source;
        const auto snapshot = sources.constFind(relative);
        if (snapshot != sources.cend()) {
            if (!scriptChunkFormat(path)) {
                return collectionFailure(
                    std::move(result),
                    relative +
                        QStringLiteral(": Unsupported script extension"));
            }
            if (snapshot->size() > DefaultScriptFileSizeLimit) {
                return collectionFailure(
                    std::move(result),
                    relative +
                        QStringLiteral(": Script file exceeds size limit"));
            }
            source = snapshot.value();
        } else {
            auto data = readScriptFile(path);
            if (!data) {
                return collectionFailure(std::move(result),
                                         relative + QStringLiteral(": ") +
                                             data.message);
            }
            source = std::move(data.bytes);
        }
        result.files.insert(relative, source);
        if (result.modules.size() + result.resources.size() > MaxProjectFiles) {
            return collectionFailure(std::move(result),
                                     tr("Project exceeds bundle size limits."));
        }
        Luau::Allocator allocator;
        Luau::AstNameTable names(allocator);
        const auto parsed = Luau::Parser::parse(
            source.constData(), size_t(source.size()), names, allocator);
        if (!parsed.errors.empty()) {
            return collectionFailure(
                std::move(result), tr("Cannot parse module: %1").arg(relative));
        }
        RequireVisitor visitor;
        parsed.root->visit(&visitor);
        for (const auto line : std::as_const(visitor.dynamicLines)) {
            result.warnings.append(tr("%1:%2: Dynamic require needs an "
                                      "explicit scripts declaration.")
                                       .arg(relative)
                                       .arg(line));
        }
        for (const auto &requested : std::as_const(visitor.imports)) {
            if (requested.startsWith(QStringLiteral("@b/")) ||
                requested == QStringLiteral("winghex")) {
                continue;
            }
            const auto resolved = resolver.resolve(path, requested);
            if (resolved.kind == LuauModuleResolver::Result::Kind::Builtin) {
                continue;
            }
            // Native configuration aliases take precedence over library
            // namespaces.
            if (resolved.kind == LuauModuleResolver::Result::Kind::NotFound &&
                (requested.startsWith(QStringLiteral("@s/")) ||
                 requested.startsWith(QStringLiteral("@u/")))) {
                continue;
            }
            if (resolved.kind != LuauModuleResolver::Result::Kind::File ||
                !FileUtilities::containsPath(projectRoot, resolved.path)) {
                return collectionFailure(
                    std::move(result),
                    tr("%1: Cannot resolve project dependency %2")
                        .arg(relative, requested));
            }
            pending.append(
                FileUtilities::relativeFilePath(projectRoot, resolved.path));
        }
        auto directory = FileUtilities::absoluteParentPath(path);
        while (!visitedConfigDirectories.contains(directory) &&
               FileUtilities::containsPath(projectRoot, directory)) {
            visitedConfigDirectories.insert(directory);
            for (const auto &config :
                 {QStringLiteral(".luaurc"), QStringLiteral(".config.luau")}) {
                const auto configPath =
                    FileUtilities::filePath(directory, config);
                if (QFileInfo::exists(configPath)) {
                    result.configurations.insert(
                        FileUtilities::relativeFilePath(projectRoot,
                                                        configPath));
                }
            }
            if (directory == projectRoot) {
                break;
            }
            directory = FileUtilities::absoluteParentPath(directory);
        }
        const QString declaration =
            stripScriptFileSuffix(relative) + QStringLiteral(".d.luau");
        if (!FileUtilities::readableFile(projectRoot, declaration).isEmpty()) {
            result.configurations.insert(declaration);
        }
    }
    QSet<QString> paths = result.resources;
    paths.unite(result.modules);
    paths.unite(result.configurations);
    if (paths.size() > MaxProjectFiles) {
        return collectionFailure(std::move(result),
                                 tr("Project exceeds bundle size limits."));
    }
    QSet<QString> folded;
    qint64 total = 0;
    for (const auto &relative : std::as_const(paths)) {
        const auto foldedPath = relative.toCaseFolded();
        if (folded.contains(foldedPath)) {
            return collectionFailure(std::move(result),
                                     tr("Conflicting path: %1").arg(relative));
        }
        folded.insert(foldedPath);
        if (FileUtilities::suffix(relative).compare(QStringLiteral("pem"),
                                                    Qt::CaseInsensitive) == 0) {
            result.warnings.append(
                tr("PEM file will be included in the build: %1").arg(relative));
        }
        const auto file = result.files.constFind(relative);
        const bool alreadyLoaded = file != result.files.cend();
        QByteArray bytes;
        if (alreadyLoaded) {
            bytes = file.value();
        } else {
            const auto path =
                FileUtilities::readableFile(projectRoot, relative);
            auto data = readScriptData(path, MaxResourceSize);
            if (!data) {
                return collectionFailure(std::move(result),
                                         relative + QStringLiteral(": ") +
                                             data.message);
            }
            bytes = std::move(data.bytes);
        }
        total += bytes.size();
        if (total > MaxExpandedSize) {
            return collectionFailure(std::move(result),
                                     tr("Project exceeds bundle size limits."));
        }
        if (!alreadyLoaded) {
            result.files.insert(relative, std::move(bytes));
        }
    }
    for (const auto *key : {"icon", "readme", "license"}) {
        const QLatin1String field(key);
        auto path = result.metadata.value(field).toString();
        if (path.isEmpty()) {
            for (const auto &resource : std::as_const(result.resources)) {
                const QFileInfo info(resource);
                const auto suffix = info.suffix().toLower();
                const bool matches =
                    info.fileName().compare(field, Qt::CaseInsensitive) == 0 ||
                    (info.completeBaseName().compare(
                         field, Qt::CaseInsensitive) == 0 &&
                     (field == QLatin1String("icon") ||
                      suffix == QLatin1String("md") ||
                      suffix == QLatin1String("txt")));
                if (!matches) {
                    continue;
                }
                if (!path.isEmpty()) {
                    return collectionFailure(
                        std::move(result),
                        tr("Ambiguous %1 resource; select an explicit path.")
                            .arg(field));
                }
                path = resource;
            }
            if (!path.isEmpty()) {
                result.metadata.insert(field, path);
            }
        }
        if (!path.isEmpty() && !result.resources.contains(path)) {
            return collectionFailure(
                std::move(result),
                tr("%1 must refer to a declared resource: %2")
                    .arg(field, path));
        }
    }
    return result;
}

QJsonObject ScriptBuild::bundleMetadata(const ScriptProject &project,
                                        const ScriptProjectFiles &collected,
                                        const QStringList &modules,
                                        const QString &entry, bool bytecode) {
    QJsonObject meta;
    for (const auto *key :
         {"id", "name", "author", "version", "description", "homepage", "icon",
          "readme", "license", "certificate"}) {
        const QLatin1String field(key);
        const auto value = collected.metadata.value(field);
        if (value.isString() && !value.toString().isEmpty()) {
            meta.insert(field, value);
        }
    }
    if (project.kind != QStringLiteral("script")) {
        for (const auto *key : {"Vendor", "License", "Url"}) {
            const QLatin1String field(key);
            const auto value = collected.metadata.value(field);
            if (value.isString() && !value.toString().isEmpty()) {
                meta.insert(field, value);
            }
        }
        const auto key = QStringLiteral("Dependencies");
        const auto dependencies = collected.metadata.value(key);
        if (dependencies.isArray()) {
            meta.insert(key, dependencies);
        }
    }
    if (!bytecode) {
        QJsonObject build;
        if (project.options.optimizationLevel != 1) {
            build.insert(QStringLiteral("optimizationLevel"),
                         project.options.optimizationLevel);
        }
        if (project.options.debugLevel != 1) {
            build.insert(QStringLiteral("debugLevel"),
                         project.options.debugLevel);
        }
        if (!build.isEmpty()) {
            meta.insert(QStringLiteral("build"), build);
        }
    }
    meta.insert(QStringLiteral("kind"), project.kind);
    meta.insert(QStringLiteral("entry"), entry);
    meta.insert(QStringLiteral("mode"), bytecode ? QStringLiteral("bytecode")
                                                 : QStringLiteral("source"));
    meta.insert(QStringLiteral("modules"), QJsonArray::fromStringList(modules));
    auto resources = collected.resources.values();
    resources.sort();
    meta.insert(QStringLiteral("resources"),
                QJsonArray::fromStringList(resources));
    return meta;
}

ScriptBuildResult
ScriptBuild::build(const QString &input, const QString &output, bool package,
                   const Luau::CompileOptions &options,
                   const ScriptPackageOptions &packageOptions) {
    if (options.optimizationLevel < 0 || options.optimizationLevel > 2 ||
        options.debugLevel < 0 || options.debugLevel > 2) {
        return {ScriptBuildError::Compile,
                tr("Compiler levels must be between 0 and 2.")};
    }
    const QFileInfo source(input);
    const bool sourceFile =
        scriptChunkFormat(input) == ScriptChunkFormat::Source;
    if (sourceFile && !package) {
        const QFileInfo outputInfo(output);
        if (outputInfo.absoluteFilePath() == source.absoluteFilePath() ||
            (outputInfo.exists() &&
             outputInfo.canonicalFilePath() == source.canonicalFilePath()) ||
            (scriptChunkFormat(output) != ScriptChunkFormat::Bytecode)) {
            return {ScriptBuildError::Write,
                    tr("Choose a separate bytecode output file.")};
        }
        const auto data = readScriptData(input, DefaultScriptFileSizeLimit);
        if (!data) {
            return {ScriptBuildError::Read, data.message};
        }
        const auto compiled = compileScriptData(data.bytes, options);
        if (!compiled) {
            return {ScriptBuildError::Compile, compiled.message};
        }
        return writeArtifact(output, compiled.bytes);
    }
    ScriptProject project;
    if (sourceFile) {
        project.root = source.canonicalPath();
        project.entry = source.fileName();
        project.kind = QStringLiteral("script");
        project.options = options;
        project.metadata = {
            {QStringLiteral("id"), source.completeBaseName()},
            {QStringLiteral("name"), source.completeBaseName()},
            {QStringLiteral("version"), QStringLiteral("1.0.0")}};
    } else {
        const auto opened = openProject(input);
        if (!opened) {
            return {opened.error, opened.message};
        }
        project = opened.project;
        if (packageOptions.optimizationSpecified) {
            project.options.optimizationLevel = options.optimizationLevel;
        }
        if (packageOptions.debugSpecified) {
            project.options.debugLevel = options.debugLevel;
        }
    }
    if (!project.path.isEmpty() &&
        FileUtilities::containsPath(project.root,
                                    QFileInfo(output).absoluteFilePath())) {
        return {ScriptBuildError::Write,
                tr("Choose an output outside the project.")};
    }
    if (package &&
        !output.endsWith(packageSuffix(project.kind), Qt::CaseInsensitive)) {
        return {ScriptBuildError::Package,
                tr("Output suffix does not match the project type.")};
    }
    auto collected = collect(project);
    if (!collected) {
        return {collected.error, collected.message};
    }
    for (const auto &warning : collected.warnings) {
        qWarning().noquote() << warning;
    }
    const bool emitBytecode =
        !package || packageOptions.bytecode.value_or(project.packageBytecode);
    auto files = std::move(collected.files);
    auto modules = collected.modules.values();
    auto entry = project.entry;
    if (emitBytecode) {
        for (auto &module : modules) {
            const auto compiled =
                compileScriptData(files.take(module), project.options);
            if (!compiled) {
                return {ScriptBuildError::Compile,
                        module + QStringLiteral(": ") + compiled.message};
            }
            const auto emitted =
                stripScriptFileSuffix(module) +
                ScriptFiles::suffix(ScriptFiles::Kind::Bytecode);
            if (files.contains(emitted)) {
                return {ScriptBuildError::Package,
                        tr("Conflicting compiled path: %1").arg(emitted)};
            }
            files.insert(emitted, compiled.bytes);
            if (module == project.entry) {
                entry = emitted;
            }
            module = emitted;
        }
    }
    modules.sort();
    const auto meta =
        bundleMetadata(project, collected, modules, entry, emitBytecode);
    files.insert(QStringLiteral("bundle.json"), QJsonDocument(meta).toJson());
    return package ? writeBundle(output, files, meta, packageOptions.privateKey)
                   : publishDirectory(output, std::move(files), project.path);
}

QByteArray ScriptBuild::newEntrySource(const QString &kind) {
    if (kind == QStringLiteral("plugin")) {
        return QByteArrayLiteral(
            "--!strict\nlocal plugin = require(\"@b/plugin\")\nlocal Plugin = "
            "assert(plugin.Plugin):extend()\nfunction "
            "Plugin:plugin_name() return plugin.info.name or plugin.info.Id "
            "end\nfunction "
            "Plugin:plugin_comment() return plugin.info.description or '' "
            "end\nreturn Plugin:new()\n");
    }
    if (kind == QStringLiteral("device")) {
        return QByteArrayLiteral(
            "--!strict\nlocal plugin = require(\"@b/plugin\")\nlocal Device = "
            "assert(plugin.DevicePlugin):extend()\nfunction "
            "Device:plugin_name() return plugin.info.name or plugin.info.Id "
            "end\nfunction "
            "Device:plugin_comment() return plugin.info.description or '' "
            "end\nfunction Device:supported_file_ext_display_name() return "
            "plugin.info.name or plugin.info.Id end\nreturn Device:new()\n");
    }
    return QByteArrayLiteral("--!strict\n");
}
