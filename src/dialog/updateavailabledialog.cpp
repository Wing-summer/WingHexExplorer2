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

#include "updateavailabledialog.h"
#include "ui_updateavailabledialog.h"

#include <QDesktopServices>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>

#include "class/settings/thememanager.h"

UpdateAvailableDialog::UpdateAvailableDialog(
    const WingUpdater::Release &release, QWidget *parent)
    : FramelessDialogBase(parent),
      ui(std::make_unique<Ui::UpdateAvailableDialog>()),
      m_releasePageUrl(release.pageUrl) {
    auto *content = new QWidget(this);
    ui->setupUi(content);
    content->setWindowIcon(ThemeManager::instance().standardIcon(
        ThemeManager::StandardIcon::Update));
    ui->version->setText(
        tr("Version %1 is available. You are using %2.")
            .arg(release.tag, QStringLiteral(WINGHEX_VERSION)));
    ui->releaseNotes->setPlainText(release.notes);
    ui->status->hide();
    ui->releasePageButton->setEnabled(!m_releasePageUrl.isEmpty());

    connect(ui->releasePageButton, &QPushButton::clicked, this,
            &UpdateAvailableDialog::openReleasePage);
    connect(ui->closeButton, &QPushButton::clicked, this, &QDialog::reject);

    buildUpContent(content);
    resize(620, 480);
}

UpdateAvailableDialog::~UpdateAvailableDialog() = default;

void UpdateAvailableDialog::openReleasePage() {
    if (!QDesktopServices::openUrl(m_releasePageUrl)) {
        ui->status->setText(tr("Unable to open the release page."));
        ui->status->show();
    }
}
