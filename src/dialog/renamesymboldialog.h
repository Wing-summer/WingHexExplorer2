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

#ifndef RENAMESYMBOLDIALOG_H
#define RENAMESYMBOLDIALOG_H

#include <QDialog>
#include <QList>
#include <QString>

namespace Ui {
class RenameSymbolDialog;
}

class RenameSymbolDialog final : public QDialog {
    Q_OBJECT

public:
    struct FileEntry {
        QString path;
        qsizetype occurrences;
    };

    explicit RenameSymbolDialog(const QString &symbolName,
                                const QString &projectRoot,
                                const QList<FileEntry> &files,
                                QWidget *parent = nullptr);

    ~RenameSymbolDialog() override;

    QString newName() const;

private:
    Ui::RenameSymbolDialog *ui;
};

#endif // RENAMESYMBOLDIALOG_H
