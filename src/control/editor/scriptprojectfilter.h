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

#ifndef SCRIPTPROJECTFILTER_H
#define SCRIPTPROJECTFILTER_H

#include <QSet>
#include <QSortFilterProxyModel>

#include "model/scriptfilesystemmodel.h"

class ScriptProjectFilter final : public QSortFilterProxyModel {
public:
    explicit ScriptProjectFilter(ScriptFileSystemModel *model, QObject *parent);

    void setInventory(const QString &root, const QSet<QString> &paths = {});

protected:
    virtual bool filterAcceptsRow(int row,
                                  const QModelIndex &parent) const override;
    virtual bool filterAcceptsColumn(int column,
                                     const QModelIndex &parent) const override;

private:
    void includePath(QString path);

private:
    ScriptFileSystemModel *m_files;
    QSet<QString> m_visible;
};

#endif // SCRIPTPROJECTFILTER_H
