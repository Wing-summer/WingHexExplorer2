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

#include "aboutsoftwaredialog.h"
#include "ui_aboutsoftwaredialog.h"

#include "class/settings/languagemanager.h"
#include "class/settings/thememanager.h"
#include "utilities.h"

AboutSoftwareDialog::AboutSoftwareDialog(QWidget *parent)
    : QWidget(parent), ui(new Ui::AboutSoftwareDialog) {
    ui->setupUi(this);
    setWindowIcon(ThemeManager::instance().standardIcon(
        ThemeManager::StandardIcon::Software));

    auto data = LanguageManager::instance().data();
    ui->tbAbout->setMarkdown(data.about);
    ui->tbBaseObj->setMarkdown(readContent(
        QStringLiteral(":/com.wingsummer.winghex/src/components.md")));
    ui->lblVersion->setText(qApp->applicationVersion());

    // Chinese People Use Bilingual (Chinese-English) Agreements
    if (LanguageManager::instance().defaultLocale().territory() ==
        QLocale::Territory::China) {
        ui->tbLicense->setMarkdown(readContent(
            QStringLiteral(":/com.wingsummer.winghex/src/LICENSE.md")));
    } else {
        ui->tbLicense->setMarkdown(
            readContent(QStringLiteral(":/com.wingsummer.winghex/LICENSE")));
    }

    m_dialog = new FramelessDialogBase(parent);
    m_dialog->buildUpContent(this);
    m_dialog->setWindowTitle(this->windowTitle());
    m_dialog->setMinimumSize(800, 600);

    Utilities::moveToCenter(m_dialog);
}

AboutSoftwareDialog::~AboutSoftwareDialog() {
    delete ui;
    m_dialog->deleteLater();
}

int AboutSoftwareDialog::exec() { return m_dialog->exec(); }

QString AboutSoftwareDialog::readContent(const QString &path) {
    QFile file(path);
    auto ret = file.open(QFile::ReadOnly);
    Q_ASSERT(ret);
    Q_UNUSED(ret);
    return QString::fromUtf8(file.readAll());
}
