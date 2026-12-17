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

#include "renamesymboldialog.h"
#include "ui_renamesymboldialog.h"

#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QHeaderView>
#include <QLineEdit>
#include <QPushButton>
#include <QTreeWidget>

#include "class/file/fileutilities.h"
#include "class/settings/thememanager.h"

RenameSymbolDialog::RenameSymbolDialog(const QString &symbolName,
                                       const QString &projectRoot,
                                       const QList<FileEntry> &files,
                                       QWidget *parent)
    : QDialog(parent), ui(new Ui::RenameSymbolDialog) {
    ui->setupUi(this);
    setWindowIcon(ThemeManager::instance().standardIcon(
        ThemeManager::StandardIcon::Luau));

    ui->name->setText(symbolName);

    auto *fileList = ui->files;
    fileList->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    fileList->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    for (const auto &file : files) {
        const auto relative =
            projectRoot.isEmpty()
                ? QFileInfo(file.path).fileName()
                : FileUtilities::relativeFilePath(projectRoot, file.path);
        auto *item =
            new QTreeWidgetItem(fileList, {QDir::toNativeSeparators(relative),
                                           QString::number(file.occurrences)});
        item->setToolTip(0, QDir::toNativeSeparators(file.path));
        item->setTextAlignment(1, Qt::AlignRight | Qt::AlignVCenter);
    }

    auto *rename = ui->buttons->button(QDialogButtonBox::Ok);
    rename->setText(tr("Rename"));
    rename->setEnabled(false);
    connect(ui->name, &QLineEdit::textChanged, rename,
            [rename, symbolName](const QString &name) {
                rename->setEnabled(!name.isEmpty() && name != symbolName);
            });
    connect(ui->buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(ui->buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    resize(460, files.size() > 1 ? 280 : 210);
    ui->name->setFocus();
    ui->name->selectAll();
}

RenameSymbolDialog::~RenameSymbolDialog() { delete ui; }

QString RenameSymbolDialog::newName() const { return ui->name->text(); }
