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

#ifndef SCRIPTREPOSITORYPROPERTIESDIALOG_H
#define SCRIPTREPOSITORYPROPERTIESDIALOG_H

#include <QDialog>
#include <QEvent>
#include <QIcon>
#include <QJsonValue>
#include <QTableWidgetItem>

#include "luau/runtime/scriptmanager.h"

namespace Ui {
class ScriptRepositoryPropertiesDialog;
}

class ScriptRepositoryPropertiesDialog : public QDialog {
    Q_OBJECT

public:
    explicit ScriptRepositoryPropertiesDialog(
        const ScriptManager::ScriptDirMeta &metadata,
        QWidget *parent = nullptr);
    virtual ~ScriptRepositoryPropertiesDialog() override;

protected:
    virtual bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void addLanguage();
    void changeLanguage(int row, int column);
    QString selectLanguage(int row = -1);
    static void setLanguage(QTableWidgetItem &item, const QString &locale);
    void removeLanguage();
    QTableWidgetItem *appendLanguage(const QString &locale,
                                     const QString &name);
    void updateNameMode(bool localized);
    QJsonValue editedName() const;
    void chooseIcon();
    void resetIcon();
    void showIcon(const QIcon &icon);
    void applyProperties();

private:
    Ui::ScriptRepositoryPropertiesDialog *ui;
    QString m_id;
    QString m_repositoryPath;
    QJsonValue m_originalName;
    ScriptRepository::Properties m_properties;
};

#endif // SCRIPTREPOSITORYPROPERTIESDIALOG_H
