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

#include "historydeldialog.h"
#include "ui_historydeldialog.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QListWidgetItem>
#include <QLocale>
#include <QMimeDatabase>
#include <QScrollBar>
#include <QTextCursor>

#include "class/settings/thememanager.h"
#include "luau/runtime/scriptfile.h"
#include "luau/scriptbuild.h"
#include "utilities.h"

namespace {
QString detailField(const QString &label, const QString &value) {
    if (value.isEmpty()) {
        return {};
    }
    return QStringLiteral("<tr><td valign='top'><b>%1</b></td><td>%2</td></tr>")
        .arg(label.toHtmlEscaped(), value.toHtmlEscaped());
}
} // namespace

HistoryDelDialog::HistoryDelDialog(
    const QList<QAction *> &entries,
    const QList<RecentFileManager::RecentInfo> &history, QWidget *parent)
    : QWidget(parent), ui(new Ui::HistoryDelDialog), m_history(history) {
    ui->setupUi(this);
    connect(ui->lwHistory, &QListWidget::currentRowChanged, this,
            &HistoryDelDialog::showHistoryDetails);

    auto &theme = ThemeManager::instance();
    for (const auto &entry : entries) {
        auto *lw = new QListWidgetItem(entry->icon(), entry->text());
        lw->setFont(entry->font());
        lw->setToolTip(entry->toolTip());
        lw->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable |
                     Qt::ItemIsSelectable);
        lw->setCheckState(Qt::Unchecked);
        ui->lwHistory->addItem(lw);
    }

    m_dialog = new FramelessDialogBase(parent);
    connect(ui->buttonBox, &QDialogButtonBox::accepted, m_dialog,
            &QDialog::accept);
    connect(ui->buttonBox, &QDialogButtonBox::rejected, m_dialog,
            &QDialog::reject);
    m_dialog->buildUpContent(this);
    m_dialog->setWindowIcon(
        theme.standardIcon(ThemeManager::StandardIcon::ClearHistory));
    m_dialog->setWindowTitle(this->windowTitle());
    m_dialog->setMinimumSize(600, 400);
    ui->splitter->setStretchFactor(1, 2);
    ui->splitter->setSizes({220, 380});
    ui->lwHistory->setCurrentRow(0);
    Utilities::moveToCenter(m_dialog);
}

HistoryDelDialog::~HistoryDelDialog() {
    setParent(nullptr);
    delete m_dialog;
    delete ui;
}

QVector<int> HistoryDelDialog::getResult() const {
    QVector<int> ret;
    auto total = ui->lwHistory->count();
    for (int i = 0; i < total; ++i) {
        auto cs = ui->lwHistory->item(i)->checkState();
        if (cs == Qt::Checked) {
            ret.append(i);
        }
    }
    return ret;
}

int HistoryDelDialog::exec() { return m_dialog->exec(); }

void HistoryDelDialog::showHistoryDetails(int currentRow) {
    if (currentRow < 0 || currentRow >= m_history.size()) {
        ui->tbInfo->clear();
        return;
    }
    const auto &entry = m_history.at(currentRow);
    QString details;
    if (entry.url.isLocalFile()) {
        const auto path = entry.url.toLocalFile();
        const QFileInfo file(path);
        const bool scriptProject = ScriptFiles::isProject(path);
        details += detailField(tr("File path"), QDir::toNativeSeparators(path));
        if (file.isFile()) {
            const QLocale locale;
            if (scriptProject) {
                details += detailField(tr("Type"), tr("Script project"));
            } else if (entry.isWorkSpace) {
                details += detailField(tr("Type"), tr("Workspace"));
            } else if (ScriptFiles::isEditableSource(path)) {
                details += detailField(tr("Type"), tr("Script"));
            } else {
                details += detailField(
                    tr("Type"),
                    QMimeDatabase()
                        .mimeTypeForFile(file, QMimeDatabase::MatchExtension)
                        .comment());
            }
            details += detailField(tr("File size"),
                                   locale.formattedDataSize(file.size()));
            details += detailField(
                tr("Last modified"),
                locale.toString(file.lastModified(), QLocale::ShortFormat));
            if (scriptProject) {
                const auto project = ScriptBuild::openProject(path);
                if (project) {
                    const auto &data = project.project;
                    details += detailField(
                        tr("Project name"),
                        data.metadata.value(QStringLiteral("name")).toString());
                    details += detailField(tr("Entry script"), data.entry);
                    details += detailField(
                        tr("Version"),
                        data.metadata.value(QStringLiteral("version"))
                            .toString());
                }
            }
        } else {
            details += detailField(tr("Status"), tr("File is missing"));
        }
    } else {
        details += detailField(tr("Type"), tr("Device"));
        details +=
            detailField(tr("Device address"), entry.url.toDisplayString());
    }
    if (entry.cursorRow >= 0 && entry.cursorCol >= 0) {
        details += detailField(tr("Saved cursor position"),
                               tr("Line %1, column %2")
                                   .arg(entry.cursorRow + 1)
                                   .arg(entry.cursorCol + 1));
    }
    ui->tbInfo->setHtml(
        QStringLiteral("<table cellspacing='5'>%1</table>").arg(details));
    ui->tbInfo->moveCursor(QTextCursor::Start);
    ui->tbInfo->verticalScrollBar()->setValue(0);
}
