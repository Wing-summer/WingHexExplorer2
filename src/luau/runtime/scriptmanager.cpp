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

#include "scriptmanager.h"

#include <QApplication>
#include <QDebug>
#include <QDir>
#include <QMenu>
#include <QPixmap>

#include "class/settings/languagemanager.h"
#include "class/settings/settingmanager.h"
#include "control/common/compositeiconengine.h"
#include "dbghelper.h"
#include "dialog/common/wingmessagebox.h"
#include "dialog/scriptprojectdialog.h"
#include "scriptchunk.h"
#include "utilities.h"

ScriptManager &ScriptManager::instance() {
    static ScriptManager ins;
    return ins;
}

QString ScriptManager::userScriptPath() const { return m_usrScriptsPath; }

QString ScriptManager::systemScriptPath() const { return m_sysScriptsPath; }

ScriptManager::ScriptManager() {
    ASSERT_SINGLETON;

    // init script directory
    m_sysScriptsPath = qApp->applicationDirPath() + QDir::separator() +
                       QStringLiteral("scripts");
    m_usrScriptsPath = Utilities::getAppDataPath() + QDir::separator() +
                       QStringLiteral("scripts");

    refreshSysScriptsDbCats();
    refreshUsrScriptsDbCats();
}

ScriptManager::~ScriptManager() {}

QMenu *ScriptManager::buildUpScriptDirMenu(QWidget *parent,
                                           const ScriptDirMeta &meta,
                                           bool isSys) {
    auto menu = new QMenu(parent);
    menu->setContextMenuPolicy(Qt::CustomContextMenu);
    QObject::connect(
        menu, &QMenu::customContextMenuRequested, menu,
        [menu, parent](const QPoint &position) {
            const auto action = menu->actionAt(position);
            if (action && ScriptFiles::isBundle(action->data().toString())) {
                ScriptProjectDialog::showBundle(action->data().toString(),
                                                parent);
            }
        });
    for (const auto &entry : meta.entries) {
        const auto file = entry.path;
        const auto name = entry.name;
        auto icon = ThemeManager::instance().standardIcon(
            ThemeManager::StandardIcon::Script);
        if (!entry.iconData.isEmpty()) {
            QPixmap pixmap;
            if (pixmap.loadFromData(entry.iconData)) {
                icon = QIcon(pixmap);
            }
        }

        auto action = menu->addAction(icon, name, parent, [=] {
            if (Utilities::isRoot() && !isSys &&
                !SettingManager::instance().allowUsrScriptInRoot()) {
                WingMessageBox::critical(
                    parent, tr("Run script"),
                    tr("User scripts cannot run as root under the current "
                       "security policy."));
                return;
            }
            ScriptManager::instance().runScript(file);
        });
        action->setData(file);
    }
    return menu;
}

void ScriptManager::setBackgroundRunner(
    std::function<void(const QString &)> runner) {
    m_backgroundRunner = std::move(runner);
}

bool ScriptManager::isScriptFile(const QString &file) {
    QFileInfo info(file);
    const auto type = ScriptFiles::kind(file);
    return info.isFile() && ((type == ScriptFiles::Kind::Source &&
                              Utilities::isTextFile(info)) ||
                             type == ScriptFiles::Kind::ScriptBundle);
}

bool ScriptManager::isScriptFileSuffix(const QString &suffix) {
    const auto type = ScriptFiles::kind(QStringLiteral("script.") + suffix);
    return type == ScriptFiles::Kind::Source ||
           type == ScriptFiles::Kind::ScriptBundle;
}

QStringList ScriptManager::sysScriptsDbCats() const {
    return m_sysScriptsDbCats;
}

QStringList ScriptManager::getUsrScriptFileNames(const QString &cat) const {
    QStringList files;
    for (const auto &entry : m_usrDirMetas.value(cat).entries) {
        files.append(entry.path);
    }
    return files;
}

QStringList ScriptManager::getSysScriptFileNames(const QString &cat) const {
    QStringList files;
    for (const auto &entry : m_sysDirMetas.value(cat).entries) {
        files.append(entry.path);
    }
    return files;
}

void ScriptManager::refreshUsrScriptsDbCats() {
    refreshRepositories(m_usrScriptsPath, false, m_usrScriptsDbCats,
                        m_usrDirMetas);
}

void ScriptManager::refreshSysScriptsDbCats() {
    refreshRepositories(m_sysScriptsPath, true, m_sysScriptsDbCats,
                        m_sysDirMetas);
}

void ScriptManager::refreshRepositories(
    const QString &root, bool isSys, QStringList &categories,
    QHash<QString, ScriptDirMeta> &metadata) {
    categories.clear();
    metadata.clear();
    const auto locale = LanguageManager::instance().defaultLocale().name();
    const auto result = ScriptRepository::scan(root, locale);
    for (const auto &error : result.errors) {
        qWarning().noquote() << error;
    }
    for (const auto &repository : result.repositories) {
        ScriptDirMeta meta;
        meta.rawName = repository.rawName;
        meta.name = repository.name;
        meta.icon = QIcon(repository.icon);
        meta.author = repository.author;
        meta.license = repository.license;
        meta.homepage = repository.homepage;
        meta.comment = repository.comment;
        meta.isContextMenu = repository.hexmenu;
        meta.isEmptyDir = repository.entries.isEmpty();
        meta.isSys = isSys;
        meta.entries = repository.entries;
        categories.append(meta.rawName);
        metadata.insert(meta.rawName, meta);
    }
}

ScriptManager::ScriptDirMeta
ScriptManager::usrDirMeta(const QString &cat) const {
    return m_usrDirMetas.value(cat);
}

ScriptManager::ScriptDirMeta
ScriptManager::sysDirMeta(const QString &cat) const {
    return m_sysDirMetas.value(cat);
}

QList<QMenu *>
ScriptManager::buildUpScriptRunnerContext(RibbonButtonGroup *group,
                                          QWidget *parent) {
    QList<QMenu *> maps;

    auto &sm = ScriptManager::instance();
    auto &stm = SettingManager::instance();
    auto &theme = ThemeManager::instance();

    auto hideCats = stm.sysHideCats();
    auto folder = theme.standardIcon(ThemeManager::StandardIcon::ScriptFolder);
    const auto sysdb = sm.sysScriptsDbCats();
    for (const auto &cat : sysdb) {
        if (hideCats.contains(cat)) {
            continue;
        }

        auto meta = sm.sysDirMeta(cat);
        if (!meta.entries.isEmpty()) {
            auto icon = meta.icon;
            if (icon.isNull()) {
                icon = folder;
            } else {
                icon = QIcon(new CompositeIconEngine(icon, folder));
            }
            addPannelAction(group, icon, meta.name,
                            buildUpScriptDirMenu(group, meta, true));
            if (meta.isContextMenu) {
                auto m = buildUpScriptDirMenu(parent, meta, meta.isSys);
                m->setTitle(meta.name);
                m->setIcon(icon);
                maps << m;
            }
        }
    }

    hideCats = stm.usrHideCats();
    folder = theme.standardIcon(ThemeManager::StandardIcon::UserScriptFolder);
    const auto usrdb = sm.usrScriptsDbCats();
    for (const auto &cat : usrdb) {
        if (hideCats.contains(cat)) {
            continue;
        }

        auto meta = sm.usrDirMeta(cat);
        if (!meta.entries.isEmpty()) {
            auto icon = meta.icon;
            if (icon.isNull()) {
                icon = folder;
            } else {
                icon = QIcon(new CompositeIconEngine(icon, folder));
            }
            addPannelAction(group, icon, meta.name,
                            buildUpScriptDirMenu(group, meta, false));

            if (meta.isContextMenu) {
                auto m = buildUpScriptDirMenu(parent, meta, meta.isSys);
                m->setTitle(meta.name);
                m->setIcon(icon);
                maps << m;
            }
        }
    }

    return maps;
}

void ScriptManager::runScript(const QString &filename) {
    if (m_backgroundRunner) {
        m_backgroundRunner(filename);
    }
}

QStringList ScriptManager::usrScriptsDbCats() const {
    return m_usrScriptsDbCats;
}
