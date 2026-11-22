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
#include <QWidget>

#include "dialog/framelessdialogbase.h"

namespace Ui {
class CrashReport;
}

class CrashReport : public QWidget {
    Q_OBJECT

public:
    explicit CrashReport(QWidget *parent = nullptr);
    ~CrashReport();

public slots:
    void setInfomation(const QString &info);
    int exec();

private slots:
    void handleButtonClick(QAbstractButton *button);

private:
    Ui::CrashReport *ui;

    FramelessDialogBase *m_dialog = nullptr;
};

#endif // CRASHREPORT_H
