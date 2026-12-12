/*==============================================================================
** Copyright (C) 2024-2027 WingSummer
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

#ifndef SCRIPTSETTINGDIALOG_H
#define SCRIPTSETTINGDIALOG_H

#include <QListWidgetItem>
#include <QString>
#include <QWidget>

#include "WingPlugin/settingpage.h"

namespace Ui {
class ScriptSettingDialog;
}

class ScriptSettingDialog : public WingHex::SettingPage {
    Q_OBJECT

public:
    static constexpr QLatin1StringView PageId{"Script"};

    explicit ScriptSettingDialog(QWidget *parent = nullptr);
    virtual ~ScriptSettingDialog() override;

Q_SIGNALS:
    void sigOnUserRepositoryChanged();

private:
    Ui::ScriptSettingDialog *ui;

    void loadData();
    void updateOptionAvailability();
    void saveCategories();
    void clearConsoleHistory();
    void updateCategoryDetails(QListWidgetItem *item);
    void updateSaveButton();
    void editSelectedProperties();
    void createCategoryMenu();

    // SettingPage interface
public:
    virtual QIcon categoryIcon() const override;
    virtual QString name() const override;
    virtual QString id() const override;

    virtual bool containUnsavedChanges() const override;
    virtual void restore() override;
    virtual void discard() override;
};

#endif // SCRIPTSETTINGDIALOG_H
