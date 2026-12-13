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

#include "scriptrepositorypropertiesdialog.h"
#include "ui_scriptrepositorypropertiesdialog.h"

#include <optional>

#include <QAction>
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QHeaderView>
#include <QImageReader>
#include <QJsonObject>
#include <QLayout>
#include <QMouseEvent>
#include <QPushButton>
#include <QSet>
#include <QTableWidget>

#include "class/application/uiservices.h"
#include "class/file/fileutilities.h"
#include "class/settings/thememanager.h"
#include "dialog/common/languageselectdialog.h"

ScriptRepositoryPropertiesDialog::ScriptRepositoryPropertiesDialog(
    const ScriptManager::ScriptDirMeta &metadata, QWidget *parent)
    : QDialog(parent), ui(new Ui::ScriptRepositoryPropertiesDialog),
      m_id(metadata.rawName),
      m_repositoryPath(FileUtilities::filePath(
          ScriptManager::instance().userScriptPath(), m_id)),
      m_originalName(metadata.manifestName) {
    ui->setupUi(this);
    ui->localizedNames->horizontalHeader()->setSectionResizeMode(
        0, QHeaderView::ResizeToContents);
    ui->nameEdit->setPlaceholderText(metadata.rawName);
    ui->nameEdit->setText(
        m_originalName.isObject() ? metadata.name : m_originalName.toString());
    const bool localized = m_originalName.isObject();
    if (localized) {
        const auto names = m_originalName.toObject();
        for (auto it = names.constBegin(); it != names.constEnd(); ++it) {
            appendLanguage(it.key(), it.value().toString());
        }
    } else if (!ui->nameEdit->text().isEmpty()) {
        appendLanguage(QStringLiteral("en_US"), ui->nameEdit->text());
    }
    ui->localizedName->setChecked(localized);
    updateNameMode(localized);
    connect(ui->localizedName, &QCheckBox::toggled, this,
            &ScriptRepositoryPropertiesDialog::updateNameMode);
    connect(ui->addLanguage, &QPushButton::clicked, this,
            &ScriptRepositoryPropertiesDialog::addLanguage);
    connect(ui->removeLanguage, &QPushButton::clicked, this,
            &ScriptRepositoryPropertiesDialog::removeLanguage);
    connect(ui->localizedNames, &QTableWidget::cellDoubleClicked, this,
            &ScriptRepositoryPropertiesDialog::changeLanguage);
    connect(ui->localizedNames, &QTableWidget::currentItemChanged, this,
            [this](const QTableWidgetItem *current) {
                ui->removeLanguage->setEnabled(current != nullptr);
            });
    ui->hexMenu->setChecked(metadata.isContextMenu);
    ui->errorLabel->hide();
    showIcon(metadata.icon);
    ui->iconPreview->installEventFilter(this);
    auto *changeIcon = ui->iconPreview->addAction(
        tr("Change icon"), this, &ScriptRepositoryPropertiesDialog::chooseIcon);
    changeIcon->setShortcut(Qt::Key_Return);
    changeIcon->setShortcutContext(Qt::WidgetShortcut);
    ui->iconPreview->addAction(tr("Reset icon"), this,
                               &ScriptRepositoryPropertiesDialog::resetIcon);
    connect(ui->buttonBox, &QDialogButtonBox::accepted, this,
            &ScriptRepositoryPropertiesDialog::applyProperties);
    connect(ui->buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
}

ScriptRepositoryPropertiesDialog::~ScriptRepositoryPropertiesDialog() {
    delete ui;
}

void ScriptRepositoryPropertiesDialog::addLanguage() {
    const auto locale = selectLanguage();
    if (!locale.isEmpty()) {
        auto *language = appendLanguage(locale, {});
        auto *name = ui->localizedNames->item(language->row(), 1);
        ui->localizedNames->setCurrentItem(name);
        ui->localizedNames->editItem(name);
    }
}

void ScriptRepositoryPropertiesDialog::removeLanguage() {
    const auto row = ui->localizedNames->currentRow();
    if (row >= 0) {
        ui->localizedNames->removeRow(row);
    }
}

QTableWidgetItem *
ScriptRepositoryPropertiesDialog::appendLanguage(const QString &locale,
                                                 const QString &name) {
    const auto row = ui->localizedNames->rowCount();
    ui->localizedNames->insertRow(row);
    auto *language = new QTableWidgetItem;
    setLanguage(*language, locale);
    language->setFlags(language->flags() & ~Qt::ItemIsEditable);
    ui->localizedNames->setItem(row, 0, language);
    ui->localizedNames->setItem(row, 1, new QTableWidgetItem(name));
    return language;
}

void ScriptRepositoryPropertiesDialog::setLanguage(QTableWidgetItem &item,
                                                   const QString &locale) {
    const auto name = LanguageSelectDialog::languageName(locale);
    item.setText(name);
    item.setToolTip(name);
    item.setData(Qt::UserRole, locale);
}

QString ScriptRepositoryPropertiesDialog::selectLanguage(int row) {
    const auto *table = ui->localizedNames;
    QSet<QString> usedLocales;
    for (int index = 0; index < table->rowCount(); ++index) {
        if (index != row) {
            usedLocales.insert(
                table->item(index, 0)->data(Qt::UserRole).toString());
        }
    }
    const auto current =
        row < 0 ? QString()
                : table->item(row, 0)->data(Qt::UserRole).toString();
    LanguageSelectDialog dialog(usedLocales, current, this);
    if (dialog.exec() != QDialog::Accepted) {
        return {};
    }
    return dialog.selectedLocale();
}

void ScriptRepositoryPropertiesDialog::changeLanguage(int row, int column) {
    if (column == 0) {
        const auto locale = selectLanguage(row);
        if (!locale.isEmpty()) {
            setLanguage(*ui->localizedNames->item(row, 0), locale);
        }
    }
}

bool ScriptRepositoryPropertiesDialog::eventFilter(QObject *watched,
                                                   QEvent *event) {
    if (watched == ui->iconPreview &&
        event->type() == QEvent::MouseButtonDblClick &&
        static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton) {
        chooseIcon();
        return true;
    }
    return QDialog::eventFilter(watched, event);
}

void ScriptRepositoryPropertiesDialog::updateNameMode(bool localized) {
    ui->nameEdit->setVisible(!localized);
    ui->localizedNamesPanel->setVisible(localized);
    ui->nameLabel->setBuddy(
        localized ? static_cast<QWidget *>(ui->localizedNames) : ui->nameEdit);
    if (isVisible()) {
        layout()->activate();
        resize(width(), sizeHint().height());
    }
}

QJsonValue ScriptRepositoryPropertiesDialog::editedName() const {
    if (!ui->localizedName->isChecked()) {
        const auto name = ui->nameEdit->text();
        if (name.trimmed().isEmpty() && QJsonValue(name) != m_originalName) {
            return QJsonValue(QJsonValue::Undefined);
        }
        return QJsonValue(name);
    }

    QJsonObject names;
    for (int row = 0; row < ui->localizedNames->rowCount(); ++row) {
        const auto locale =
            ui->localizedNames->item(row, 0)->data(Qt::UserRole).toString();
        names.insert(locale, ui->localizedNames->item(row, 1)->text());
    }
    return names;
}

void ScriptRepositoryPropertiesDialog::chooseIcon() {
    QStringList formats;
    for (auto &&format : QImageReader::supportedImageFormats()) {
        formats.append(QStringLiteral("*.%1").arg(QString::fromLatin1(format)));
    }
    const auto selected = QFileDialog::getOpenFileName(
        this, tr("Choose a repository icon"), m_repositoryPath,
        tr("Images (%1)").arg(formats.join(QLatin1Char(' '))), nullptr,
        fileDialogOptions());
    if (selected.isEmpty()) {
        return;
    }
    if (ScriptRepository::iconRelativePath(m_repositoryPath, selected)
            .isEmpty()) {
        ui->errorLabel->setText(tr("Choose an icon inside this repository."));
        ui->errorLabel->show();
        return;
    }
    const QIcon icon(selected);
    if (icon.isNull()) {
        ui->errorLabel->setText(tr("Could not read the selected image."));
        ui->errorLabel->show();
        return;
    }
    m_properties.iconSource = selected;
    showIcon(icon);
    ui->errorLabel->hide();
}

void ScriptRepositoryPropertiesDialog::resetIcon() {
    m_properties.iconSource = QString();
    showIcon({});
    ui->errorLabel->hide();
}

void ScriptRepositoryPropertiesDialog::showIcon(const QIcon &icon) {
    const auto display = icon.isNull()
                             ? ThemeManager::instance().standardIcon(
                                   ThemeManager::StandardIcon::UserScriptFolder)
                             : icon;
    ui->iconPreview->setPixmap(display.pixmap(48, 48));
}

void ScriptRepositoryPropertiesDialog::applyProperties() {
    const auto name = editedName();
    m_properties.name =
        name == m_originalName ? std::nullopt : std::optional(name);
    m_properties.hexmenu = ui->hexMenu->isChecked();
    const auto result =
        ScriptManager::instance().updateUserRepository(m_id, m_properties);
    if (result) {
        accept();
        return;
    }
    ui->errorLabel->setText(
        tr("Could not save repository properties. %1").arg(result.message));
    ui->errorLabel->show();
}
