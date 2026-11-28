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

#include "saveresultdialog.h"
#include "ui_saveresultdialog.h"

#include <algorithm>
#include <utility>

#include <QApplication>
#include <QClipboard>
#include <QListWidgetItem>
#include <QPushButton>
#include <QScrollBar>
#include <QTextCursor>

#include "class/settings/thememanager.h"
#include "control/toast.h"

void SaveResultDialog::Batch::add(Entry entry) {
    if (entry.result) {
        ++saved;
    } else {
        pending.append(std::move(entry));
    }
}

SaveResultDialog::SaveResultDialog(const Batch &batch, QWidget *parent)
    : QDialog(parent), ui(new Ui::SaveResultDialog), m_entries(batch.pending) {
    ui->setupUi(this);
    ui->files->setAccessibleName(tr("Files with unsuccessful saves"));
    ui->details->setAccessibleName(tr("Save result details"));
    const auto cancelled = std::count_if(
        m_entries.cbegin(), m_entries.cend(), [](const Entry &entry) {
            return entry.result.status == EditorSaveResult::Status::Cancelled;
        });
    ui->summary->setText(tr("Saved: %1   Failed: %2   Cancelled: %3")
                             .arg(batch.saved)
                             .arg(m_entries.size() - cancelled)
                             .arg(cancelled));
    const auto &theme = ThemeManager::instance();
    ui->copyButton->setIcon(
        theme.standardIcon(ThemeManager::StandardIcon::Copy));
    const auto fileIcon = theme.standardIcon(ThemeManager::StandardIcon::File);
    for (const auto &entry : std::as_const(m_entries)) {
        auto *item = new QListWidgetItem(
            entry.icon.isNull() ? fileIcon : entry.icon, entry.name, ui->files);
        item->setToolTip(entry.tooltip);
    }
    connect(ui->files, &QListWidget::currentRowChanged, this,
            &SaveResultDialog::showDetails);
    connect(ui->copyButton, &QPushButton::clicked, this,
            &SaveResultDialog::copyResults);
    ui->splitter->setSizes({150, 230});
    ui->files->setCurrentRow(0);
}

SaveResultDialog::~SaveResultDialog() { delete ui; }

void SaveResultDialog::report(const Batch &batch, QWidget *parent,
                              bool showSuccess) {
    if (!batch.pending.isEmpty()) {
        SaveResultDialog dialog(batch, parent);
        dialog.exec();
    } else if (showSuccess && batch.saved > 0) {
        Toast::toast(parent,
                     ThemeManager::instance().standardPixmap(
                         ThemeManager::StandardIcon::SaveAll),
                     tr("All changes saved"));
    }
}

QString SaveResultDialog::describe(const Entry &entry) {
    return QStringLiteral("%1\n%2\n%3")
        .arg(entry.path, statusText(entry.result.status), entry.result.reason);
}

QString SaveResultDialog::statusText(EditorSaveResult::Status status) {
    return status == EditorSaveResult::Status::Cancelled ? tr("Cancelled")
                                                         : tr("Failed");
}

void SaveResultDialog::showDetails(int row) {
    if (row < 0 || row >= m_entries.size()) {
        ui->details->clear();
        return;
    }

    const auto &entry = m_entries.at(row);
    auto reason = entry.result.reason.toHtmlEscaped();
    reason.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    reason.replace(QLatin1Char('\n'), QStringLiteral("<br>"));
    ui->details->setHtml(
        QStringLiteral(
            "<table cellspacing='4'>"
            "<tr><td valign='top'><b>%1</b></td><td>%2</td></tr>"
            "<tr><td><b>%3</b></td><td>%4</td></tr>"
            "</table>"
            "<p style='margin-top:8px;margin-bottom:2px'><b>%5</b></p>"
            "<p style='margin-top:0px'>%6</p>")
            .arg(tr("Path").toHtmlEscaped(), entry.path.toHtmlEscaped(),
                 tr("Status").toHtmlEscaped(),
                 statusText(entry.result.status).toHtmlEscaped(),
                 tr("Reason").toHtmlEscaped(), reason));
    ui->details->moveCursor(QTextCursor::Start);
    ui->details->verticalScrollBar()->setValue(0);
}

void SaveResultDialog::copyResults() {
    QStringList results{ui->summary->text()};
    for (const auto &entry : std::as_const(m_entries)) {
        results.append(describe(entry));
    }
    QApplication::clipboard()->setText(results.join(QStringLiteral("\n\n")));
}
