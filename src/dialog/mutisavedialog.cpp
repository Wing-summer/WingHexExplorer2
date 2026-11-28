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

#include "mutisavedialog.h"
#include "ui_mutisavedialog.h"

#include <utility>

#include <QKeyEvent>
#include <QMenu>
#include <QPushButton>
#include <QScopeGuard>

#include "class/settings/thememanager.h"
#include "control/delegate/mutisavebuttondelegate.h"
#include "utilities.h"

MutiSaveDialog::MutiSaveDialog(QList<Entry> entries, QWidget *parent)
    : QWidget(parent), ui(new Ui::MutiSaveDialog),
      m_entries(std::move(entries)) {
    ui->setupUi(this);
    setWindowIcon(ThemeManager::instance().standardIcon(
        ThemeManager::StandardIcon::Unsaved));

    m_dialog = new FramelessDialogBase(parent);
    m_dialog->buildUpContent(this);
    m_dialog->setWindowTitle(windowTitle());
    m_dialog->setMinimumSize(400, 350);
    connect(ui->buttonBox, &QDialogButtonBox::rejected, m_dialog,
            &QDialog::reject);
    connect(ui->buttonBox->button(QDialogButtonBox::Discard),
            &QPushButton::clicked, this, &MutiSaveDialog::discardAll);
    connect(ui->buttonBox->button(QDialogButtonBox::SaveAll),
            &QPushButton::clicked, this, &MutiSaveDialog::saveAll);

    auto delegate = new MutiSaveButtonDelegate(this);
    connect(delegate, &MutiSaveButtonDelegate::sigOnButtonClicked, this,
            &MutiSaveDialog::onClickFileButton);
    ui->listWidget->setItemDelegate(delegate);
    ui->listWidget->setAccessibleName(tr("Files with unsaved changes"));
    ui->listWidget->setAccessibleDescription(
        tr("Press Shift+F10 for save and discard actions"));
    ui->listWidget->installEventFilter(this);

    for (const auto &entry : std::as_const(m_entries)) {
        const auto details = entry.details();
        auto *item =
            new QListWidgetItem(entry.icon, details.name, ui->listWidget);
        item->setToolTip(details.tooltip);
    }

    ui->listWidget->setCurrentRow(0);
    Utilities::moveToCenter(m_dialog);
}

MutiSaveDialog::~MutiSaveDialog() {
    setParent(nullptr);
    delete m_dialog;
    delete ui;
}

int MutiSaveDialog::exec() { return m_dialog->exec(); }

bool MutiSaveDialog::eventFilter(QObject *watched, QEvent *event) {
    if (watched == ui->listWidget && event->type() == QEvent::KeyPress) {
        const auto *key = static_cast<QKeyEvent *>(event);
        const auto modifiers = key->modifiers();
        if ((key->key() == Qt::Key_Menu && modifiers == Qt::NoModifier) ||
            (key->key() == Qt::Key_F10 && modifiers == Qt::ShiftModifier)) {
            if (!key->isAutoRepeat()) {
                onClickFileButton(ui->listWidget->currentIndex());
            }
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void MutiSaveDialog::onClickFileButton(const QModelIndex &index) {
    if (!index.isValid()) {
        return;
    }
    ui->listWidget->scrollTo(index);
    QMenu menu(this);
    auto &theme = ThemeManager::instance();
    auto *save = menu.addAction(
        theme.standardIcon(ThemeManager::StandardIcon::Saved), tr("Save"));
    auto *discard = menu.addAction(
        theme.standardIcon(ThemeManager::StandardIcon::Unsaved), tr("Discard"));
    const auto row = index.row();
    const auto position = ui->listWidget->visualRect(index).bottomLeft();
    const auto *selected =
        menu.exec(ui->listWidget->viewport()->mapToGlobal(position));
    if (selected == save) {
        saveRow(row);
    } else if (selected == discard) {
        discardRow(row);
    }
}

bool MutiSaveDialog::saveRow(int row) {
    const auto &entry = m_entries.at(row);
    const auto details = entry.details();
    const auto prompt = ui->label->text();
    ui->label->setText(tr("Saving..."));
    const auto restorePrompt =
        qScopeGuard([this, &prompt] { ui->label->setText(prompt); });
    const auto result = entry.save();
    if (result) {
        removeRow(row);
        return true;
    }
    auto *item = ui->listWidget->item(row);
    item->setText(QStringLiteral("%1 — %2").arg(details.name,
                                                result.reason.simplified()));
    item->setToolTip(QStringLiteral("<p>%1</p>%2")
                         .arg(result.reason.toHtmlEscaped(), details.tooltip));
    return false;
}

void MutiSaveDialog::removeRow(int row) {
    m_entries.removeAt(row);
    delete ui->listWidget->takeItem(row);
    if (m_entries.isEmpty()) {
        m_dialog->accept();
    }
}

void MutiSaveDialog::saveAll() {
    for (int row = 0; row < m_entries.size();) {
        if (!saveRow(row)) {
            ++row;
        }
    }
}

void MutiSaveDialog::discardAll() {
    while (!m_entries.isEmpty()) {
        discardRow(0);
    }
}

void MutiSaveDialog::discardRow(int row) {
    m_entries.at(row).discard();
    removeRow(row);
}
