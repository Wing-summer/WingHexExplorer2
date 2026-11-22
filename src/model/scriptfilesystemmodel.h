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

#ifndef SCRIPTFILESYSTEMMODEL_H
#define SCRIPTFILESYSTEMMODEL_H

#include <QFileSystemModel>

#include "class/settings/thememanager.h"
#include "luau/scriptbuild.h"

class ScriptFileSystemModel : public QFileSystemModel {
    Q_OBJECT

public:
    enum Column { Name, BuildStatus };

    explicit ScriptFileSystemModel(QObject *parent = nullptr);

public:
    virtual QVariant data(const QModelIndex &index,
                          int role = Qt::DisplayRole) const override;
    virtual QVariant headerData(int section, Qt::Orientation orientation,
                                int role = Qt::DisplayRole) const override;
    void setEntryPath(const QString &path);
    void setProjectFiles(const QString &root, const ScriptProject &project,
                         const ScriptProjectFiles &files);

    static ThemeManager::StandardIcon fileIcon(const QFileInfo &info);

private:
    QString m_entryPath;
    QHash<QString, QString> m_reasons;
};
#endif // SCRIPTFILESYSTEMMODEL_H
