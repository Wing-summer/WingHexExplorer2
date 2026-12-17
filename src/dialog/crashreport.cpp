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

#include "crashreport.h"
#include "ui_crashreport.h"

#include <QClipboard>
#include <QPushButton>

#include "class/settings/thememanager.h"
#include "control/toast.h"
#include "utilities.h"

CrashReport::CrashReport(QWidget *parent)
    : QDialog(parent), ui(new Ui::CrashReport) {
    ui->setupUi(this);
    connect(ui->buttonBox, &QDialogButtonBox::clicked, this,
            &CrashReport::handleButtonClick);
    setWindowIcon(ThemeManager::instance().standardIcon(
        ThemeManager::StandardIcon::Crash));

    setMinimumSize(600, 500);

    Utilities::moveToCenter(this);
}

CrashReport::~CrashReport() { delete ui; }

void CrashReport::setInfomation(const QString &info) {
    ui->textBrowser->setText(info);
}

void CrashReport::handleButtonClick(QAbstractButton *button) {
    if (button == ui->buttonBox->button(QDialogButtonBox::Save)) {
        auto clipboard = qApp->clipboard();
        clipboard->setText(ui->textBrowser->toPlainText());
        Toast::toast(this,
                     ThemeManager::instance().standardPixmap(
                         ThemeManager::StandardIcon::Copy),
                     tr("Copy to clipboard"));
    } else {
        accept();
    }
}
