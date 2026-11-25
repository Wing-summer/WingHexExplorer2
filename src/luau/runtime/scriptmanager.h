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

#ifndef SCRIPTMANAGER_H
#define SCRIPTMANAGER_H

#include <functional>

#include <QCoreApplication>
#include <QHash>
#include <QJsonValue>

#include "QWingRibbon/ribbonbuttongroup.h"

#include "class/settings/thememanager.h"
#include "scriptrepository.h"

class ScriptManager {
    Q_DECLARE_TR_FUNCTIONS(ScriptManager)

public:
    struct ScriptDirMeta {
        QString rawName; // a flag
        QString name;
        QJsonValue manifestName{QJsonValue::Undefined};
        QIcon icon;
        QString author;
        QString version;
        QString license;
        QString homepage;
        QString comment;
        bool isEmptyDir = false;
        bool isContextMenu = false;

        // === these following are internals
        bool isSys = false; // a flag
        QList<ScriptRepository::Entry> entries;
    };

public:
    static ScriptManager &instance();

    QString userScriptPath() const;

    QString systemScriptPath() const;

    QStringList usrScriptsDbCats() const;

    QStringList sysScriptsDbCats() const;

    QStringList getUsrScriptFileNames(const QString &cat) const;

    QStringList getSysScriptFileNames(const QString &cat) const;

    ScriptDirMeta usrDirMeta(const QString &cat) const;
    ScriptDirMeta sysDirMeta(const QString &cat) const;
    ScriptRepository::Result
    updateUserRepository(const QString &id,
                         const ScriptRepository::Properties &properties);

    static QList<QMenu *> buildUpScriptRunnerContext(RibbonButtonGroup *group,
                                                     QWidget *parent);

private:
    void refreshUsrScriptsDbCats();
    void refreshSysScriptsDbCats();

private:
    inline static QToolButton *addPannelAction(RibbonButtonGroup *pannel,
                                               ThemeManager::StandardIcon icon,
                                               const QString &title,
                                               QMenu *menu = nullptr) {
        return addPannelAction(
            pannel, ThemeManager::instance().standardIcon(icon), title, menu);
    }

    inline static QToolButton *addPannelAction(RibbonButtonGroup *pannel,
                                               const QIcon &icon,
                                               const QString &title,
                                               QMenu *menu = nullptr) {
        Q_ASSERT(pannel);
        auto a = new QToolButton(pannel);
#if QT_VERSION <= QT_VERSION_CHECK(6, 6, 0)
        if (menu) {
            a->setText(title + QStringLiteral(" ▼"));
        } else
#endif
        {
            a->setText(title);
        }

        a->setIcon(icon);
        a->setMenu(menu);
        if (menu) {
#if QT_VERSION > QT_VERSION_CHECK(6, 6, 0)
            a->setArrowType(Qt::DownArrow);
#endif
            a->setPopupMode(QToolButton::InstantPopup);
        }
        pannel->addButton(a);
        return a;
    }

public:
    void runScript(const QString &filename);

    void setBackgroundRunner(std::function<void(const QString &)> runner);

    static bool isScriptFile(const QString &file);

    static bool isScriptFileSuffix(const QString &suffix);

private:
    explicit ScriptManager();
    virtual ~ScriptManager();

    Q_DISABLE_COPY(ScriptManager)

    void refreshRepositories(const QString &root, bool isSys,
                             QStringList &categories,
                             QHash<QString, ScriptDirMeta> &metadata);

    static ScriptDirMeta
    directoryMetadata(const ScriptRepository::Repository &repository,
                      bool isSystem);

    static QList<QMenu *>
    buildRepositoryMenus(RibbonButtonGroup *group, QWidget *parent,
                         const QStringList &categories,
                         const QHash<QString, ScriptDirMeta> &metadata,
                         const QStringList &hidden, const QIcon &folder);
    static QMenu *buildUpScriptDirMenu(QWidget *parent,
                                       const ScriptDirMeta &meta, bool isSys);

private:
    std::function<void(const QString &)> m_backgroundRunner;

    QString m_sysScriptsPath;
    QString m_usrScriptsPath;
    QStringList m_usrScriptsDbCats;
    QStringList m_sysScriptsDbCats;

    QHash<QString, ScriptDirMeta> m_usrDirMetas;
    QHash<QString, ScriptDirMeta> m_sysDirMetas;
};

Q_DECLARE_METATYPE(ScriptManager::ScriptDirMeta)

#endif // SCRIPTMANAGER_H
