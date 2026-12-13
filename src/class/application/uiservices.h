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

#ifndef UISERVICES_H
#define UISERVICES_H

#include <QFileDialog>
#include <QWidget>

#include "dialog/settingdialog.h"

void addScriptEditorSettingsPages(SettingDialog *dialog);
SettingDialog *createScriptSettingsDialog(QWidget *parent);
void initializeUiServices(bool scripting);
QFileDialog::Options fileDialogOptions(QFileDialog::Options options = {});

#endif // UISERVICES_H
