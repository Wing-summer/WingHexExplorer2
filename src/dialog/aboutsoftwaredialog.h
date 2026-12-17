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

#ifndef ABOUTSOFTWAREDIALOG_H
#define ABOUTSOFTWAREDIALOG_H

#include <QDialog>

namespace Ui {
class AboutSoftwareDialog;
}

class AboutSoftwareDialog : public QDialog {
    Q_OBJECT

public:
    explicit AboutSoftwareDialog(QWidget *parent = nullptr);
    ~AboutSoftwareDialog();

private:
    QString readContent(const QString &path);

private:
    Ui::AboutSoftwareDialog *ui;
};

#endif // ABOUTSOFTWAREDIALOG_H
