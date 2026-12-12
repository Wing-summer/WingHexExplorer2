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

#ifndef EDITORSETTINGDIALOG_H
#define EDITORSETTINGDIALOG_H

#include <QString>
#include <QWidget>

#include "WingPlugin/settingpage.h"

namespace Ui {
class EditorSettingDialog;
}

class EditorSettingDialog : public WingHex::SettingPage {
    Q_OBJECT

public:
    static constexpr QLatin1StringView PageId{"Editor"};

    static QString pageTitle();

    explicit EditorSettingDialog(QWidget *parent = nullptr);
    ~EditorSettingDialog();

private:
    Ui::EditorSettingDialog *ui;

    void reload();

    // SettingPage interface
public:
    virtual QIcon categoryIcon() const override;
    virtual QString name() const override;
    virtual QString id() const override;

    virtual void restore() override;
};

#endif // EDITORSETTINGDIALOG_H
