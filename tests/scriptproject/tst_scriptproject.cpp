// Copyright (C) 2026 WingSummer
// SPDX-License-Identifier: AGPL-3.0-only
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QtTest>

#include "luau/plugin/scriptpluginpackage.h"
#include "luau/runtime/scriptrepository.h"
#include "luau/scriptbuild.h"

namespace {
bool writeFile(const QString &path, const QByteArray &bytes) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

QJsonObject metadata() {
    return {{"id", "Example"},
            {"name", "Example"},
            {"kind", "script"},
            {"resources", QJsonArray{"assets"}},
            {"scripts", QJsonArray{"lib/dynamic.luau"}}};
}
} // namespace

class ScriptProjectTest final : public QObject {
    Q_OBJECT
private slots:

    void initTestCase() { qputenv("WINGHEX_CERT_SKIP", "1"); }

    void fileKinds() {
        QCOMPARE(ScriptFiles::kind(QStringLiteral("MAIN.LUAU")),
                 ScriptFiles::Kind::Source);
        QCOMPARE(ScriptFiles::kind(QStringLiteral("Example.WSCR")),
                 ScriptFiles::Kind::ScriptBundle);
        QVERIFY(ScriptFiles::isProject(QStringLiteral("Example.WLUAPROJ")));
        QVERIFY(ScriptFiles::isBundle(QStringLiteral("Example.WINGDRV")));
        QVERIFY(!ScriptFiles::isRunnable(QStringLiteral("Example.luauc")));
        QVERIFY(!ScriptFiles::isRunnable(QStringLiteral(".config.luau")));
        QVERIFY(ScriptFiles::isEditableSource(QStringLiteral("types.d.luau")));
        QVERIFY(!ScriptFiles::isEditableSource(QStringLiteral(".luaurc")));
        QVERIFY(!ScriptFiles::isEditableSource(QStringLiteral("README.md")));
    }

    void collectionAndPackages() {
        QTemporaryDir source;
        QTemporaryDir output;
        const auto projectFile = source.filePath("test.wluaproj");
        auto meta = metadata();
        meta.insert("build",
                    QJsonObject{{"packageBytecode", true}, {"debugLevel", 2}});
        meta.insert("author", "");
        meta.insert("editorOnly", true);
        QVERIFY(writeFile(projectFile, QJsonDocument(meta).toJson()));
        QVERIFY(writeFile(source.filePath("MAIN.LUAU"),
                          "local m = require('@code/value')\nreturn m"));
        QVERIFY(writeFile(source.filePath("lib/value.luau"), "return {}"));
        QVERIFY(writeFile(source.filePath("lib/dynamic.luau"), "return {}"));
        QVERIFY(writeFile(source.filePath("unused.luau"),
                          "this is not valid source"));
        QVERIFY(writeFile(source.filePath(".luaurc"),
                          R"({"aliases":{"code":"./lib"}})"));
        QVERIFY(writeFile(source.filePath("assets/data.bin"),
                          QByteArray("A\0B", 3)));
        QVERIFY(writeFile(source.filePath("assets/README.md"), "# Example"));
        QVERIFY(writeFile(source.filePath("assets/template.luau"),
                          "a source resource"));
        QVERIFY(writeFile(source.filePath("assets/.git/data.bin"),
                          "declared resource"));
        const auto opened = ScriptBuild::openProject(projectFile);
        QVERIFY2(opened, qPrintable(opened.message));
        QCOMPARE(opened.project.entry, QStringLiteral("MAIN.LUAU"));
        const auto files = ScriptBuild::collect(opened.project);
        QVERIFY2(files, qPrintable(files.message));
        QCOMPARE(files.modules.size(), 3);
        QCOMPARE(files.resources.size(), 4);
        QVERIFY(files.configurations.contains(".luaurc"));
        QVERIFY(!files.files.contains("unused.luau"));
        QCOMPARE(files.metadata.value("readme").toString(),
                 QStringLiteral("assets/README.md"));
        ScriptPluginPackage development;
        const auto snapshot = development.loadProject(opened.project);
        QVERIFY2(snapshot, qPrintable(snapshot.message));
        QCOMPARE(development.sourceRoot(), opened.project.root);
        QVERIFY(development.isModule(QStringLiteral("lib/value.luau")));
        QVERIFY(!development.isModule(QStringLiteral("assets/template.luau")));
        QCOMPARE(*development.readResource(QStringLiteral("assets/data.bin")),
                 QByteArray("A\0B", 3));
        for (bool bytecode : {false, true}) {
            const auto path =
                output.filePath(bytecode ? "binary.wscr" : "source.wscr");
            const auto built =
                ScriptBuild::build(projectFile, path, true, {}, {bytecode});
            QVERIFY2(built, qPrintable(built.message));
            ScriptPluginPackage package;
            const auto loaded = package.load(path);
            QVERIFY2(loaded, qPrintable(loaded.message));
            QCOMPARE(package.kind(), ScriptPluginPackage::Kind::Script);
            const auto manifest = package.metadata();
            for (const auto *key :
                 {"formatVersion", "editorOnly", "author", "scripts"}) {
                QVERIFY(!manifest.contains(QLatin1String(key)));
            }
            if (bytecode) {
                QVERIFY(!manifest.contains("build"));
            } else {
                const QJsonObject build{{"debugLevel", 2}};
                QCOMPARE(manifest.value("build").toObject(), build);
            }
            QVERIFY(package.isModule(bytecode ? "MAIN.luauc" : "MAIN.LUAU"));
            QVERIFY(!package.isModule("assets/template.luau"));
            QCOMPARE(*package.readResource("assets/data.bin"),
                     QByteArray("A\0B", 3));
        }
    }

    void overlappingResourcesFailAtomically() {
        QTemporaryDir source, output;
        auto meta = metadata();
        meta.insert("entry", "assets/main.luau");
        meta.remove("scripts");
        const auto projectFile = source.filePath("test.wluaproj");
        QVERIFY(writeFile(projectFile, QJsonDocument(meta).toJson()));
        QVERIFY(writeFile(source.filePath("assets/main.luau"), "return {}"));
        const auto destination = output.filePath("test.wscr");
        QVERIFY(writeFile(destination, "previous"));
        const auto built = ScriptBuild::build(projectFile, destination, true);
        QVERIFY(!built);
        QVERIFY(built.message.contains("both a resource"));
        QFile previous(destination);
        QVERIFY(previous.open(QIODevice::ReadOnly));
        QCOMPARE(previous.readAll(), QByteArray("previous"));
    }

    void dynamicImportsAndRepository() {
        QTemporaryDir root;
        auto meta = metadata();
        meta.remove("scripts");
        const auto projectFile = root.filePath("p.wluaproj");
        QVERIFY(writeFile(projectFile, QJsonDocument(meta).toJson()));
        QVERIFY(writeFile(root.filePath("main.luau"),
                          "local name = './other'\nreturn require(name)"));
        QVERIFY(writeFile(root.filePath("assets/x.txt"), "data"));
        QVERIFY(writeFile(root.filePath("other.luau"), "return {}"));
        const auto opened = ScriptBuild::openProject(projectFile);
        QVERIFY(opened);
        const auto files = ScriptBuild::collect(opened.project);
        QVERIFY(files);
        QCOMPARE(files.warnings.size(), 1);
        QCOMPARE(files.modules.size(), 1);
        QVERIFY(writeFile(root.filePath("junk.luauc"), "binary"));
        QVERIFY(
            writeFile(root.filePath("nested/not-an-entry.luau"), "return {}"));
        const auto repo = ScriptRepository::read(root.path(), "en_US");
        QVERIFY(repo);
        QCOMPARE(repo.repository.entries.size(), 2);
    }

    void editorSourcesReplaceDiskReads() {
        QTemporaryDir root;
        const auto entry = QStringLiteral("main.luau");
        const auto sources = QMap<QString, QByteArray>{{entry, "return {}"}};
        const QByteArray oversized(DefaultScriptFileSizeLimit + 1, ' ');
        QVERIFY(writeFile(root.filePath(entry), oversized));

        ScriptProject project;
        project.root = root.path();
        project.entry = entry;
        QVERIFY(!ScriptBuild::collect(project));

        const auto collected = ScriptBuild::collect(project, sources);
        QVERIFY2(collected, qPrintable(collected.message));
        QCOMPARE(collected.files.value(entry), sources.value(entry));
        QVERIFY(!ScriptBuild::collect(project, {{entry, oversized}}));
    }

    void privateKeyExtensionProducesWarning() {
        QTemporaryDir root;
        ScriptProject project;
        project.root = root.path();
        project.entry = QStringLiteral("main.luau");
        project.resources = {QStringLiteral("assets")};
        QVERIFY(writeFile(root.filePath(project.entry), "return {}"));
        QVERIFY(writeFile(root.filePath("assets/example.txt"),
                          "-----BEGIN PRIVATE KEY-----"));
        QVERIFY(ScriptBuild::collect(project));

        QVERIFY(writeFile(root.filePath("assets/key.PEM"), "placeholder"));
        const auto collected = ScriptBuild::collect(project);
        QVERIFY2(collected, qPrintable(collected.message));
        QCOMPARE(collected.warnings.size(), 1);
        QVERIFY(collected.warnings.first().contains(
            QStringLiteral("assets/key.PEM")));
        QCOMPARE(collected.files.value(QStringLiteral("assets/key.PEM")),
                 QByteArray("placeholder"));
    }

    void invalidProjects() {
        QTemporaryDir root;
        QVERIFY(!ScriptBuild::openProject(root.path()));
        auto meta = metadata();
        meta.insert("entry", "../escape.luau");
        const auto path = root.filePath("p.wluaproj");
        QVERIFY(writeFile(path, QJsonDocument(meta).toJson()));
        QVERIFY(!ScriptBuild::openProject(path));
        meta.insert("entry", "main.luau");
        QVERIFY(writeFile(path, QJsonDocument(meta).toJson()));
        const auto opened = ScriptBuild::openProject(path);
        QVERIFY(opened);
        auto project = opened.project;
        for (const auto &invalid : {QStringLiteral("C:/outside.luau"),
                                    QStringLiteral("/outside.luau"),
                                    QStringLiteral("nested\\file.luau"),
                                    QStringLiteral("nested/../../outside.luau"),
                                    QStringLiteral("bad\0name.luau")}) {
            meta.insert("scripts", QJsonArray{invalid});
            QVERIFY(writeFile(path, QJsonDocument(meta).toJson()));
            QVERIFY(!ScriptBuild::openProject(path));
            project.scripts = {invalid};
            QVERIFY(!ScriptBuild::saveProject(project));
        }
        meta.insert("scripts", QJsonArray{17});
        QVERIFY(writeFile(path, QJsonDocument(meta).toJson()));
        QVERIFY(!ScriptBuild::openProject(path));

        meta.insert("entry", "./main.luau");
        meta.insert("scripts", QJsonArray{"./lib//nested/../module.luau"});
        meta.insert("resources", QJsonArray{"./assets/", "."});
        QVERIFY(writeFile(path, QJsonDocument(meta).toJson()));
        const auto normalized = ScriptBuild::openProject(path);
        QVERIFY(normalized);
        QCOMPARE(normalized.project.entry, QStringLiteral("main.luau"));
        QCOMPARE(normalized.project.scripts, QStringList{"lib/module.luau"});
        QCOMPARE(normalized.project.resources, (QStringList{"assets", "."}));

        project.entry = QStringLiteral("./main.luau");
        project.scripts = {QStringLiteral("./lib//nested/../module.luau")};
        project.resources = {QStringLiteral("./assets/"), QStringLiteral(".")};
        QVERIFY(ScriptBuild::saveProject(project));
        QFile saved(path);
        QVERIFY(saved.open(QIODevice::ReadOnly));
        const auto stored = QJsonDocument::fromJson(saved.readAll()).object();
        saved.close();
        QCOMPARE(stored.value("entry").toString(), normalized.project.entry);
        QCOMPARE(stored.value("scripts").toArray(),
                 QJsonArray::fromStringList(normalized.project.scripts));
        QCOMPARE(stored.value("resources").toArray(),
                 QJsonArray::fromStringList(normalized.project.resources));

        meta.insert("build", QJsonObject{{"optimizationLevel", 1.5}});
        QVERIFY(writeFile(path, QJsonDocument(meta).toJson()));
        QVERIFY(!ScriptBuild::openProject(path));
    }
};
QTEST_GUILESS_MAIN(ScriptProjectTest)
#include "tst_scriptproject.moc"
