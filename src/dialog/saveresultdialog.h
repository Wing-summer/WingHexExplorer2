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

#ifndef SAVERESULTDIALOG_H
#define SAVERESULTDIALOG_H

#include <QDialog>
#include <QIcon>
#include <QList>
#include <QString>

#include "control/editor/editorsaveresult.h"

namespace Ui {
class SaveResultDialog;
}

class SaveResultDialog : public QDialog {
    Q_OBJECT

public:
    struct Entry {
        QIcon icon;
        QString name;
        QString path;
        QString tooltip;
        EditorSaveResult result;
    };

    struct Batch {
        int saved = 0;
        QList<Entry> pending;

        void add(Entry entry);
    };

    explicit SaveResultDialog(const Batch &batch, QWidget *parent = nullptr);
    virtual ~SaveResultDialog() override;
    static void report(const Batch &batch, QWidget *parent,
                       bool showSuccess = true);

private:
    void showDetails(int row);
    void copyResults();
    static QString describe(const Entry &entry);
    static QString statusText(EditorSaveResult::Status status);

    Ui::SaveResultDialog *ui;
    QList<Entry> m_entries;
};

#endif // SAVERESULTDIALOG_H
