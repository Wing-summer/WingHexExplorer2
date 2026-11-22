// Copyright (C) 2026 WingSummer
// SPDX-License-Identifier: AGPL-3.0-or-later
// Keep this translation unit independent of wingluaurequire.h and Lua headers.
#include <limits>

#include <QDir>
#include <QFile>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>

#include "class/file/fileutilities.h"
#include "class/settings/localizedmetadata.h"
#include "luau/luauconfigfiles.h"
#include "luau/luaumoduleresolver.h"
#include "luau/runtime/scriptfile.h"

#ifdef WING_LUAU_REQUIRE_H
#error The module query API must not expose the runtime adapter
#endif

namespace {
void writeQueryFile(const QString &path, const QByteArray &contents) {
    QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(contents), contents.size());
}
} // namespace

void verifyModuleQueryApi() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto root = directory.filePath("scripts/repository");
    const auto context = QDir(root).filePath("main.luau");
    const auto module = QDir(root).filePath("module.luau");
    writeQueryFile(context, "return true");
    writeQueryFile(module, "error('module queries must not execute code')");
    writeQueryFile(QDir(root).filePath(".luaurc"),
                   R"({"aliases":{"project":"./module"}})");
    LuauModuleResolver::Options options;
    options.scriptStoreRoots = {directory.filePath("scripts")};
    LuauModuleResolver resolver(options, {QStringLiteral("core")});
    QCOMPARE(resolver.resolve(context, "@project").path, module);
    resolver.setConfigurationRoot({});
    QCOMPARE(resolver.resolve(context, "@project").kind,
             LuauModuleResolver::Result::Kind::NotFound);
    QCOMPARE(resolver.resolve(context, "@b/core").kind,
             LuauModuleResolver::Result::Kind::Builtin);
    resolver.setConfigurationRoot(directory.filePath("other"));
    QCOMPARE(resolver.resolve(context, "@project").kind,
             LuauModuleResolver::Result::Kind::NotFound);
    resolver.setConfigurationRoot(root);
    QCOMPARE(resolver.resolve(context, "@project").path, module);
    QCOMPARE(resolver.resolve(context, "./module").path, module);
    QVERIFY(LuauConfigFiles::allowsDirectory(
        root, {directory.filePath("other")}, options.scriptStoreRoots));
    QVERIFY(!LuauConfigFiles::allowsDirectory(directory.path(), {root},
                                              options.scriptStoreRoots));
    const auto files = LuauConfigFiles::find(root, root);
    QCOMPARE(files.jsonPath, QDir(root).filePath(".luaurc"));
    QVERIFY(files.luauPath.isEmpty());
    QVERIFY(!files.isAmbiguous());
    QVERIFY(LuauConfigFiles::find(directory.path(), root).jsonPath.isEmpty());
    QVERIFY(LuauConfigFiles::find(root, {}, directory.filePath("other"))
                .jsonPath.isEmpty());
    writeQueryFile(QDir(root).filePath(".config.luau"), "return {}");
    QVERIFY(LuauConfigFiles::find(root, root).isAmbiguous());
    QCOMPARE(resolver.resolve(context, "@project").kind,
             LuauModuleResolver::Result::Kind::Ambiguous);
}

void verifySharedFileUtilities() {
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto root = directory.filePath("repository");
    const auto file = QDir(root).filePath("file.luau");
    writeQueryFile(file, QByteArray("a\0b", 3));
    writeQueryFile(directory.filePath("repository-other/file.luau"), "outside");
    QVERIFY(FileUtilities::containsPath(root, root));
    QVERIFY(FileUtilities::containsPath(root, file));
    QVERIFY(!FileUtilities::containsPath(
        root, directory.filePath("repository-other/file.luau")));
    QVERIFY(!FileUtilities::containsPath({}, file));
    QCOMPARE(FileUtilities::normalizedPath(
                 QDir(root).filePath("missing/../file.luau")),
             file);
    QCOMPARE(FileUtilities::pathIdentity(file),
             FileUtilities::pathIdentity(QDir(root).filePath("./file.luau")));
    QCOMPARE(FileUtilities::readableFile(root, "file.luau"), file);
    QVERIFY(FileUtilities::readableFile(root, file).isEmpty());
    QVERIFY(FileUtilities::readableFile(root, "../repository-other/file.luau")
                .isEmpty());
    QCOMPARE(FileUtilities::readData(file, 3).bytes, QByteArray("a\0b", 3));
    QCOMPARE(FileUtilities::readData(file, -1).bytes, QByteArray("a\0b", 3));
    QCOMPARE(
        FileUtilities::readData(file, std::numeric_limits<qsizetype>::max())
            .bytes,
        QByteArray("a\0b", 3));
    QCOMPARE(FileUtilities::readData(file, 2).error,
             FileUtilities::ReadError::Size);
    QCOMPARE(FileUtilities::readData(file, 0).error,
             FileUtilities::ReadError::Size);
    QCOMPARE(FileUtilities::readData(file + ".missing", 3).error,
             FileUtilities::ReadError::Read);
#ifdef Q_OS_UNIX
    const auto alias = directory.filePath("alias");
    QVERIFY(QFile::link(root, alias));
    QCOMPARE(
        FileUtilities::normalizedPath(QDir(alias).filePath("unsaved/new.luau")),
        QDir(root).filePath("unsaved/new.luau"));
    QVERIFY(QFile::link(directory.filePath("repository-other/file.luau"),
                        QDir(root).filePath("escape.luau")));
    QVERIFY(FileUtilities::readableFile(root, "escape.luau").isEmpty());
#endif
    for (const auto &path :
         {QStringLiteral("main.luau"), QStringLiteral("main.lua"),
          QStringLiteral("main.luauc"), QStringLiteral("main.luac"),
          QStringLiteral("main.LUAU")}) {
        QVERIFY(isScriptEntryPath(path));
    }
    QVERIFY(!isScriptEntryPath(".config.luau"));
    QVERIFY(!isScriptEntryPath("types.d.luau"));
    QVERIFY(!isScriptEntryPath("file.txt"));
    QVERIFY(LocalizedMetadata::isString(QJsonValue(QJsonValue::Undefined)));
    QVERIFY(!LocalizedMetadata::isString(QJsonValue(QJsonValue::Null)));
    QVERIFY(LocalizedMetadata::isString(QJsonObject{{"en_US", "Name"}}));
    QVERIFY(!LocalizedMetadata::isString(QJsonObject{{"en_US", true}}));
    QVERIFY(!LocalizedMetadata::isString(false));
}
