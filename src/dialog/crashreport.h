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

#ifndef CRASHREPORT_H
#define CRASHREPORT_H

#include <QAbstractButton>
#include <QDialog>
#include <QWidget>

namespace Ui {
class CrashReport;
}

class CrashReport : public QDialog {
    Q_OBJECT

public:
    explicit CrashReport(QWidget *parent = nullptr);
    ~CrashReport();

public slots:
    void setInfomation(const QString &info);

private slots:
    void handleButtonClick(QAbstractButton *button);

private:
    Ui::CrashReport *ui;
};

#endif // CRASHREPORT_H
