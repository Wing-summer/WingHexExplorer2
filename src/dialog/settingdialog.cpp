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

#include "settingdialog.h"
#include "ui_settingdialog.h"

#include <QApplication>
#include <QBuffer>
#include <QCloseEvent>
#include <QDataStream>
#include <QMenu>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTimer>

#include "class/settings/thememanager.h"
#include "control/toast.h"
#include "dialog/common/wingmessagebox.h"
#include "utilities.h"

SettingDialog::SettingDialog(const QIcon &icon, const QString &title,
                             QWidget *parent)
    : QWidget(parent), ui(new Ui::SettingDialog) {
    ui->setupUi(this);

    connect(ui->listWidget, &QListWidget::currentItemChanged, this,
            [this](QListWidgetItem *current, QListWidgetItem *previous) {
                if (previous) {
                    auto page = m_pages.at(
                        ui->listWidget->indexFromItem(previous).row());
                    if (page->containUnsavedChanges()) {
                        auto ret = WingMessageBox::question(
                            this, tr("Unsaved changes"),
                            tr("Discard unsaved changes and close?"));
                        if (ret == QMessageBox::Yes) {
                            page->discard();
                        } else {
                            QTimer::singleShot(100, this, [this, previous]() {
                                ui->listWidget->blockSignals(true);
                                ui->listWidget->setCurrentItem(previous);
                                ui->listWidget->blockSignals(false);
                            });
                            page->highlightUnsavedChange();
                            return;
                        }
                    }
                }
                if (current) {
                    auto curpage = m_pages.at(
                        ui->listWidget->indexFromItem(current).row());
                    ui->stackedWidget->setCurrentWidget(curpage);
                }
            });
    connect(ui->btnRestore, &QPushButton::clicked, this, [this]() {
        auto idx = ui->listWidget->currentRow();
        auto page = m_pages.at(idx);
        page->restore();
    });

    m_dialog = new FramelessDialogBase(parent);
    m_dialog->installEventFilter(this);
    m_dialog->buildUpContent(this);
    m_dialog->setWindowIcon(icon);
    m_dialog->setWindowTitle(title);

    ui->btnRestore->setStyleSheet(
        QStringLiteral("QToolButton::down-arrow {width:10px; height:10px; "
                       "subcontrol-position:right center; "
                       "subcontrol-origin:content; left: -2px;}"));
    auto menu = new QMenu(ui->btnRestore);
    auto a = menu->addAction(tr("Restore current"));
    connect(a, &QAction::triggered, this, [this]() {
        auto ret = WingMessageBox::warning(
            this, tr("Restore"),
            tr("This change is irreversible. Are you sure to restore the "
               "default settings for this page?"),
            QMessageBox::Yes | QMessageBox::No);
        if (ret == QMessageBox::No) {
            return;
        }
        auto idx = ui->listWidget->currentRow();
        auto page = m_pages.at(idx);
        if (idx >= 0) {
            page->restore();
        }
        toastTakeEffectReboot(page);
    });

    a = menu->addAction(tr("Restore all"));
    connect(a, &QAction::triggered, this, [this]() {
        auto ret = WingMessageBox::critical(
            this, tr("Restore"),
            tr("This modification is irreversible. Are you sure to restore all "
               "default settings?"),
            QMessageBox::Yes | QMessageBox::No);
        if (ret == QMessageBox::No) {
            return;
        }
        for (const auto &p : std::as_const(m_pages)) {
            p->restore();
        }
        toastTakeEffectReboot(nullptr);
    });
    ui->btnRestore->setMenu(menu);

    Utilities::moveToCenter(this);
}

SettingDialog::~SettingDialog() {
    for (auto *page : std::as_const(m_pages)) {
        QObject::disconnect(page, nullptr, this, nullptr);
    }
    delete ui;
    m_dialog->deleteLater();
}

void SettingDialog::addPage(WingHex::SettingPage *page,
                            WingHex::SettingPage *before) {
    if (!page || m_pages.contains(page)) {
        return;
    }
    const auto beforeRow = m_pages.indexOf(before);
    const auto row = beforeRow >= 0 ? beforeRow : m_pages.size();
    m_pages.insert(row, page);
    connect(page, &QObject::destroyed, this,
            [this, page] { removePage(page); });
    connect(page, &WingHex::SettingPage::optionNeedRestartChanged, this,
            &SettingDialog::onPageRestartRequired);
    if (m_built) {
        const QSignalBlocker blocker(ui->listWidget);
        installPage(page, row);
    }
}

void SettingDialog::removePage(WingHex::SettingPage *page) {
    const auto row = m_pages.indexOf(page);
    if (row < 0) {
        return;
    }
    m_pages.removeAt(row);
    if (m_built) {
        const QSignalBlocker blocker(ui->listWidget);
        delete ui->listWidget->takeItem(row);
        ui->stackedWidget->removeWidget(page);
        const auto current = ui->listWidget->currentRow();
        if (current >= 0 && current < m_pages.size()) {
            ui->stackedWidget->setCurrentWidget(m_pages.at(current));
        }
    }
}

QStringList SettingDialog::pageIds() const {
    QStringList result;
    for (const auto *page : m_pages) {
        result.append(pageId(page));
    }
    return result;
}

QString SettingDialog::pageId(const WingHex::SettingPage *page) {
    Q_ASSERT(page);
    const auto id = page->id();
    return id.isEmpty() ? page->name() : id;
}

void SettingDialog::installPage(WingHex::SettingPage *page, qsizetype row) {
    auto *item = new QListWidgetItem(page->categoryIcon(), page->name());
    item->setSizeHint(QSize(0, 40));
    ui->listWidget->insertItem(row, item);
    ui->stackedWidget->insertWidget(row, page);
}

void SettingDialog::build() {
    if (m_built) {
        return;
    }
    m_built = true;
    for (qsizetype row = 0; row < m_pages.size(); ++row) {
        installPage(m_pages.at(row), row);
    }
    if (!m_pages.isEmpty()) {
        ui->listWidget->setCurrentRow(0);
    }
}

void SettingDialog::showConfig(int index) {
    if (index >= 0 && index < m_pages.size()) {
        ui->listWidget->setCurrentRow(index);
    }
    Utilities::moveToCenter(this);
    m_dialog->exec();
}

void SettingDialog::showConfig(WingHex::SettingPage *page) {
    Q_ASSERT(page);
    showConfig(m_pages.indexOf(page));
}

void SettingDialog::showConfig(QAnyStringView id) {
    if (!id.isEmpty()) {
        for (qsizetype row = 0; row < m_pages.size(); ++row) {
            if (QAnyStringView::compare(id, pageId(m_pages.at(row)),
                                        Qt::CaseInsensitive) == 0) {
                showConfig(row);
                return;
            }
        }
    }
    showConfig(0);
}

QByteArray SettingDialog::saveLayout() {
    QByteArray ret;
    QDataStream buffer(&ret, QDataStream::WriteOnly);
    buffer << m_dialog->saveGeometry();
    buffer << ui->splitter->saveState();
    return ret;
}

void SettingDialog::restoreLayout(const QByteArray &layout) {
    auto data = layout;
    QDataStream buffer(&data, QDataStream::ReadOnly);
    QByteArray ret;
    buffer >> ret;
    if (!ret.isEmpty()) {
        m_dialog->restoreGeometry(ret);
    }
    buffer >> ret;
    if (!ret.isEmpty()) {
        ui->splitter->restoreState(ret);
    }
}

bool SettingDialog::eventFilter(QObject *, QEvent *event) {
    if (event->type() == QEvent::Close) {
        auto e = static_cast<QCloseEvent *>(event);
        auto page = m_pages.at(ui->listWidget->currentRow());
        if (page->containUnsavedChanges()) {
            auto ret = WingMessageBox::question(
                this, tr("Unsaved changes"),
                tr("Discard unsaved changes and close?"));
            if (ret == QMessageBox::Yes) {
                page->discard();
            } else {
                page->highlightUnsavedChange();
                event->ignore();
                return true;
            }
        }
        Q_EMIT sigOnClosing();
    }
    return false;
}

void SettingDialog::onPageRestartRequired() {
    toastTakeEffectReboot(qobject_cast<WingHex::SettingPage *>(sender()));
}

void SettingDialog::toastTakeEffectReboot(WingHex::SettingPage *page) {
    const auto icon = page ? page->categoryIcon().pixmap(200, 200)
                           : ThemeManager::instance().standardPixmap(
                                 ThemeManager::StandardIcon::Settings);
    showRestartNotice(m_dialog, icon);
}

void SettingDialog::showRestartNotice(QWidget *parent, const QPixmap &icon) {
    Toast::toast(parent, icon,
                 tr("Restart the application to apply these changes"));
}
