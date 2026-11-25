// Copyright (C) 2026 WingSummer
// SPDX-License-Identifier: AGPL-3.0-or-later
#include <memory>

#include <QDir>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>

#include "lualib.h"

#include "luau/runtime/scriptchunk.h"
#include "luau/runtime/scriptrepository.h"
#include "luau/wingluaurequire.h"

namespace {
void writeFile(const QString &path, const QByteArray &bytes) {
    QVERIFY(QDir().mkpath(QFileInfo(path).absolutePath()));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(bytes), bytes.size());
}

void manifest(const QString &root, const QJsonArray &entries) {
    writeFile(QDir(root).filePath(".wingscripts.json"),
              QJsonDocument(QJsonObject{{"version", 1}, {"entries", entries}})
                  .toJson());
}

QByteArray bytecode(const QByteArray &source) {
    return compileScriptData(source).bytes;
}
} // namespace

void verifyModuleQueryApi();
void verifySharedFileUtilities();

class ScriptRepositoryTests : public QObject {
    Q_OBJECT
private slots:

    void moduleQueryApi() { verifyModuleQueryApi(); }

    void sharedFileUtilities() { verifySharedFileUtilities(); }

    void manifestAndDiscovery() {
        QTemporaryDir directory;
        const auto root = directory.filePath("scripts/example");
        writeFile(QDir(root).filePath("nested/module.luau"), "return 17");
        writeFile(QDir(root).filePath("a.lua"), "return 23");
        writeFile(QDir(root).filePath("module.luau"), "return 42");
        writeFile(QDir(root).filePath("binary.luauc"), bytecode("return 42"));
        writeFile(
            QDir(root).filePath(".wingscripts.json"),
            R"({"name":{"zh_CN":"示例","en_US":"Example"},"hexmenu":true})");
        const auto loaded = ScriptRepository::read(root, "zh_CN");
        QVERIFY2(loaded, qPrintable(loaded.message));
        QCOMPARE(loaded.repository.name, QStringLiteral("示例"));
        QVERIFY(loaded.repository.hexmenu);
        QCOMPARE(loaded.repository.entries.size(), 2);
        QCOMPARE(loaded.repository.entries[0].name, QStringLiteral("a"));
        QCOMPARE(loaded.repository.entries[1].name, QStringLiteral("module"));
        QVERIFY(QFile::remove(QDir(root).filePath(".wingscripts.json")));
        const auto fallback = ScriptRepository::read(root, "en_US");
        QVERIFY(fallback);
        QCOMPARE(fallback.repository.name, QStringLiteral("example"));
        QCOMPARE(ScriptRepository::scan(directory.filePath("scripts"), "en_US")
                     .repositories.size(),
                 1);
    }

    void editRepositoryProperties() {
        QTemporaryDir directory;
        const auto root = directory.filePath(QStringLiteral("repository"));
        const auto path =
            QDir(root).filePath(QStringLiteral(".wingscripts.json"));
        writeFile(
            path,
            R"({"name":{"en_US":"Example","zh_CN":"示例"},"version":"1.2","other":42})");
        QImage icon(16, 16, QImage::Format_ARGB32);
        icon.fill(Qt::red);
        const auto outside = directory.filePath(QStringLiteral("source.png"));
        const auto source =
            QDir(root).filePath(QStringLiteral("icons/source.png"));
        QVERIFY(QDir().mkpath(QFileInfo(source).absolutePath()));
        QVERIFY(icon.save(outside));
        QVERIFY(icon.save(source));

        const QJsonObject names{
            {QStringLiteral("en_US"), QStringLiteral("Example")},
            {QStringLiteral("zh_CN"), QStringLiteral("新名称")},
            {QStringLiteral("zh_TW"), QStringLiteral("範例")}};
        const ScriptRepository::Properties properties{QJsonValue(names), source,
                                                      true};
        const auto rejected = ScriptRepository::writeProperties(
            root, QStringLiteral("zh_CN"), {QJsonValue(names), outside, true});
        QCOMPARE(rejected.error, ScriptRepository::Error::Image);
        QVERIFY(!ScriptRepository::read(root, QStringLiteral("zh_CN"))
                     .repository.hexmenu);
#ifdef Q_OS_UNIX
        const auto escape =
            QDir(root).filePath(QStringLiteral("icons/escape.png"));
        QVERIFY(QFile::link(outside, escape));
        const auto rejectedLink = ScriptRepository::writeProperties(
            root, QStringLiteral("zh_CN"), {QJsonValue(names), escape, true});
        QCOMPARE(rejectedLink.error, ScriptRepository::Error::Image);
#endif
        const auto saved = ScriptRepository::writeProperties(
            root, QStringLiteral("zh_CN"), properties);
        QVERIFY2(saved, qPrintable(saved.message));
        QCOMPARE(saved.repository.name, QStringLiteral("新名称"));
        QCOMPARE(saved.repository.version, QStringLiteral("1.2"));
        QVERIFY(saved.repository.hexmenu);
        QCOMPARE(saved.repository.icon, QFileInfo(source).canonicalFilePath());
        QVERIFY(QImage(saved.repository.icon) == icon);
        const auto english =
            ScriptRepository::read(root, QStringLiteral("en_US"));
        QVERIFY(english);
        QCOMPARE(english.repository.name, QStringLiteral("Example"));

        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const auto bytes = file.readAll();
        file.close();
        QCOMPARE(QJsonDocument::fromJson(bytes)
                     .object()
                     .value(QStringLiteral("other"))
                     .toInt(),
                 42);
        QCOMPARE(QJsonDocument::fromJson(bytes)
                     .object()
                     .value(QStringLiteral("icon"))
                     .toString(),
                 QStringLiteral("icons/source.png"));
        QCOMPARE(
            ScriptRepository::writeProperties(root, QStringLiteral("zh_CN"),
                                              {std::nullopt, outside, false})
                .error,
            ScriptRepository::Error::Image);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), bytes);
        file.close();
        const auto reset = ScriptRepository::writeProperties(
            root, QStringLiteral("en_US"), {std::nullopt, QString(), false});
        QVERIFY(reset);
        QVERIFY(reset.repository.icon.isEmpty());
        QVERIFY(QFileInfo::exists(source));
        QVERIFY(!reset.repository.hexmenu);
        QCOMPARE(reset.repository.manifestName.toObject(), names);
        const auto traditional =
            ScriptRepository::read(root, QStringLiteral("zh_TW"));
        QVERIFY(traditional);
        QCOMPARE(traditional.repository.name, QStringLiteral("範例"));

        const auto common = ScriptRepository::writeProperties(
            root, QStringLiteral("zh_CN"),
            {QJsonValue(QStringLiteral("Common name")), std::nullopt, false});
        QVERIFY(common);
        QVERIFY(common.repository.manifestName.isString());
        QCOMPARE(common.repository.name, QStringLiteral("Common name"));

        const auto invalid = ScriptRepository::writeProperties(
            root, QStringLiteral("zh_CN"),
            {QJsonValue(QJsonArray{QStringLiteral("Invalid")}), std::nullopt,
             false});
        QCOMPARE(invalid.error, ScriptRepository::Error::Metadata);
        QCOMPARE(ScriptRepository::read(root, QStringLiteral("zh_CN"))
                     .repository.manifestName,
                 common.repository.manifestName);

        const auto removed = ScriptRepository::writeProperties(
            root, QStringLiteral("zh_CN"),
            {QJsonValue(QJsonValue::Undefined), std::nullopt, false});
        QVERIFY(removed);
        QVERIFY(removed.repository.manifestName.isUndefined());
        QCOMPARE(removed.repository.name, QStringLiteral("repository"));
    }

    void invalidManifests() {
        QTemporaryDir directory;
        const auto root = directory.path();
        writeFile(QDir(root).filePath(".wingscripts.json"), "not json");
        QCOMPARE(ScriptRepository::read(root, "en_US").error,
                 ScriptRepository::Error::Json);
        writeFile(QDir(root).filePath(".wingscripts.json"),
                  R"({"name":false})");
        QCOMPARE(ScriptRepository::read(root, "en_US").error,
                 ScriptRepository::Error::Metadata);
        writeFile(QDir(root).filePath(".wingscripts.json"),
                  R"({"icon":"../missing.png"})");
        QCOMPARE(ScriptRepository::read(root, "en_US").error,
                 ScriptRepository::Error::Metadata);
    }

    void configurationAndBytecode() {
        QTemporaryDir directory;
        const auto store = directory.filePath("scripts");
        WingLuauRequire::Options options;
        options.scriptStoreRoots = {store};
        options.userRoot = directory.filePath("user");
        options.systemRoot = directory.filePath("system");
        writeFile(QDir(options.userRoot).filePath("public.luau"), "return 5");
        writeFile(QDir(options.systemRoot).filePath("public.luau"), "return 7");
        writeFile(directory.filePath("outer.luau"), "return 999");
        writeFile(directory.filePath(".luaurc"),
                  R"({"aliases":{"outer":"./outer"}})");
        const auto first = QDir(store).filePath("first");
        const auto second = QDir(store).filePath("second");
        for (const auto &root : {first, second}) {
            writeFile(QDir(root).filePath("value.luauc"),
                      bytecode(root == first ? "return 11" : "return 22"));
            writeFile(QDir(root).filePath(".luaurc"),
                      R"({"aliases":{"local":"./value"}})");
            writeFile(QDir(root).filePath("nested/.config.luau"),
                      "return { luau = { aliases = { child = '../value' } } }");
            writeFile(QDir(root).filePath("nested/main.luauc"),
                      bytecode("return true"));
            manifest(root, {QJsonObject{{"path", "nested/main.luauc"}}});
        }
        QCOMPARE(ScriptRepository::rootForPath(
                     QDir(first).filePath("nested/new.luau"), {store}),
                 first);
        QVERIFY(ScriptRepository::rootForPath(store, {store}).isEmpty());
        QVERIFY(ScriptRepository::rootForPath(
                    directory.filePath("scripts-other/main.luau"), {store})
                    .isEmpty());
        std::unique_ptr<lua_State, decltype(&lua_close)> state(luaL_newstate(),
                                                               lua_close);
        luaL_openlibs(state.get());
        WingLuauRequire resolver;
        QVERIFY(resolver.initRequire(state.get(), options));
        resolver.installRequire();
        // Interleave repositories on the same VM, including returning to the
        // first repository after another context has used different aliases.
        for (const auto &root : {first, second, first}) {
            const auto value = root == first ? 11 : 22;
            const auto source =
                QByteArray("assert(require('@local') == ") +
                QByteArray::number(value) +
                "); assert(require('@child') == " + QByteArray::number(value) +
                "); assert(not pcall(require, '@outer')); "
                "assert(require('@s/public') == 7); "
                "assert(require('@u/public') == 5); return true";
            const auto loaded =
                loadScriptChunk(state.get(), bytecode(source),
                                '@' + QDir(root).filePath("nested/main.luauc"),
                                ScriptChunkFormat::Bytecode);
            QVERIFY2(loaded, qPrintable(loaded.message));
            QVERIFY2(lua_pcall(state.get(), 0, 1, 0) == LUA_OK,
                     lua_tostring(state.get(), -1));
            lua_settop(state.get(), 0);
        }
        WingLuauRequire::ResolutionSession session(
            options, {}, {options.userRoot, options.systemRoot});
        const auto context = QDir(first).filePath("nested/main.luauc");
        QCOMPARE(session.resolve(context, "@local").path,
                 QDir(first).filePath("value.luauc"));
        QCOMPARE(session.resolve(context, "@child").path,
                 QDir(first).filePath("value.luauc"));
        QCOMPARE(session.resolve(context, "@outer").kind,
                 WingLuauRequire::FileModuleResolution::Kind::NotFound);
        writeFile(QDir(first).filePath(".config.luau"), "return {}");
        QCOMPARE(session.resolve(context, "@local").kind,
                 WingLuauRequire::FileModuleResolution::Kind::Ambiguous);
        const auto collision =
            loadScriptChunk(state.get(), "return require('@local')",
                            '@' + context, ScriptChunkFormat::Source);
        QVERIFY(collision);
        QVERIFY(lua_pcall(state.get(), 0, 1, 0) != LUA_OK);
        lua_settop(state.get(), 0);
        writeFile(directory.filePath("main.luau"), "return true");
        const auto outside = loadScriptChunk(
            state.get(), "assert(require('@outer') == 999)",
            '@' + directory.filePath("main.luau"), ScriptChunkFormat::Source);
        QVERIFY(outside);
        QVERIFY2(lua_pcall(state.get(), 0, 1, 0) == LUA_OK,
                 lua_tostring(state.get(), -1));
#ifdef Q_OS_UNIX
        const auto linked = QDir(store).filePath("linked");
        writeFile(QDir(linked).filePath("main.luau"), "return true");
        QVERIFY(QFile::link(directory.filePath(".luaurc"),
                            QDir(linked).filePath(".luaurc")));
        QCOMPARE(
            session.resolve(QDir(linked).filePath("main.luau"), "@outer").kind,
            WingLuauRequire::FileModuleResolution::Kind::NotFound);
#endif
        QVERIFY(!loadScriptChunk(state.get(), QByteArray(1, char(255)), "bad",
                                 ScriptChunkFormat::Bytecode));
        QVERIFY(!loadScriptChunk(state.get(), bytecode("return 1").left(2),
                                 "truncated", ScriptChunkFormat::Bytecode));
    }
};
QTEST_GUILESS_MAIN(ScriptRepositoryTests)
#include "tst_scriptrepository.moc"
