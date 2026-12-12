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

#include "scriptsettingdialog.h"
#include "ui_scriptsettingdialog.h"

#include <QFileDevice>
#include <QListWidgetItem>
#include <QSignalBlocker>

#include "QConsoleWidget/QConsoleWidget.h"
#include "QConsoleWidget/commandhistorymanager.h"

#include "class/settings/settingmanager.h"
#include "class/settings/thememanager.h"
#include "dialog/common/wingmessagebox.h"
#include "luau/runtime/scriptmanager.h"
#include "scriptrepositorypropertiesdialog.h"
#include "utilities.h"

namespace {
enum CategoryRole { MetadataRole = Qt::UserRole, SavedCheckStateRole };

void setCategoryMetadata(QListWidgetItem &item,
                         const ScriptManager::ScriptDirMeta &meta) {
    auto name = meta.name;
    if (meta.isEmptyDir) {
        name.append(' ').append(ScriptSettingDialog::tr("[Empty]"));
    }
    using Icon = ThemeManager::StandardIcon;
    item.setText(name);
    item.setIcon(meta.icon.isNull() ? ThemeManager::instance().standardIcon(
                                          meta.isSys ? Icon::ScriptFolder
                                                     : Icon::UserScriptFolder)
                                    : meta.icon);
    item.setData(MetadataRole, QVariant::fromValue(meta));
}

void appendCategory(QListWidget &list, const ScriptManager::ScriptDirMeta &meta,
                    bool hidden) {
    auto *item = new QListWidgetItem(&list);
    setCategoryMetadata(*item, meta);
    const auto state = hidden ? Qt::Unchecked : Qt::Checked;
    item->setData(SavedCheckStateRole, int(state));
    item->setCheckState(state);
}
} // namespace

ScriptSettingDialog::ScriptSettingDialog(QWidget *parent)
    : WingHex::SettingPage(parent), ui(new Ui::ScriptSettingDialog) {
    ui->setupUi(this);

    Utilities::addSpecialMark(ui->cbEnable);
    Utilities::addSpecialMark(ui->cbAllowUsrScript);

    loadData();

    connect(ui->cbEnable, &QCheckBox::toggled, this,
            &ScriptSettingDialog::optionNeedRestartChanged);
    connect(ui->listWidget, &QListWidget::itemChanged, this,
            &ScriptSettingDialog::updateSaveButton);

    connect(ui->cbAllowUsrScript, &QCheckBox::toggled, this,
            &ScriptSettingDialog::optionNeedRestartChanged);
    auto set = &SettingManager::instance();
    connect(ui->cbEnable, &QCheckBox::toggled, set,
            &SettingManager::setScriptEnabled);
    connect(ui->cbEnable, &QCheckBox::toggled, this,
            &ScriptSettingDialog::updateOptionAvailability);
    connect(ui->cbAllowUsrScript, &QCheckBox::toggled, set,
            &SettingManager::setAllowUsrScriptInRoot);
    connect(ui->cbFileWrite, &QCheckBox::toggled, set,
            &SettingManager::setScriptFileEnableOverwrite);
    connect(ui->cbFileSysWrite, &QCheckBox::toggled, set,
            &SettingManager::setScriptFileSystemWrite);

    connect(ui->btnSave, &QPushButton::clicked, this,
            &ScriptSettingDialog::saveCategories);
    connect(ui->listWidget, &QListWidget::currentItemChanged, this,
            &ScriptSettingDialog::updateCategoryDetails);
    connect(ui->editProperties, &QPushButton::clicked, this,
            &ScriptSettingDialog::editSelectedProperties);
    connect(ui->clearInputHistory, &QPushButton::clicked, this,
            &ScriptSettingDialog::clearConsoleHistory);

    createCategoryMenu();
}

ScriptSettingDialog::~ScriptSettingDialog() { delete ui; }

void ScriptSettingDialog::loadData() {
    const auto &settings = SettingManager::instance();
    const bool enabled = settings.scriptEnabled();
    for (const auto &[option, checked] :
         {qMakePair(ui->cbEnable, enabled),
          qMakePair(ui->cbFileWrite, settings.scriptFileEnableOverwrite()),
          qMakePair(ui->cbFileSysWrite, settings.scriptFileSystemWrite())}) {
        const QSignalBlocker blocker(option);
        option->setChecked(checked);
    }
    updateOptionAvailability();
    ui->groupBox_2->setEnabled(enabled);
    updateCategoryDetails(nullptr);
    const QSignalBlocker blocker(ui->listWidget);
    ui->listWidget->clear();
    ui->btnSave->setEnabled(false);
    if (!enabled) {
        return;
    }
    auto &scripts = ScriptManager::instance();
    const auto hiddenUser = settings.usrHideCats();
    const auto hiddenSystem = settings.sysHideCats();
    for (auto &&category : scripts.usrScriptsDbCats()) {
        appendCategory(*ui->listWidget, scripts.usrDirMeta(category),
                       hiddenUser.contains(category));
    }
    for (auto &&category : scripts.sysScriptsDbCats()) {
        appendCategory(*ui->listWidget, scripts.sysDirMeta(category),
                       hiddenSystem.contains(category));
    }
}

void ScriptSettingDialog::updateOptionAvailability() {
    const auto &settings = SettingManager::instance();
    const bool enabled = settings.scriptEnabled();
    const bool adminConfigurable =
        enabled && SettingManager::canConfigureAdminScripts();
    const QSignalBlocker blocker(ui->cbAllowUsrScript);
    ui->cbAllowUsrScript->setChecked(adminConfigurable &&
                                     settings.allowUsrScriptInRoot());
    ui->cbAllowUsrScript->setEnabled(adminConfigurable);
    ui->cbFileWrite->setEnabled(enabled);
    ui->cbFileSysWrite->setEnabled(enabled);
}

void ScriptSettingDialog::updateCategoryDetails(QListWidgetItem *item) {
    if (!item) {
        ui->editProperties->setEnabled(false);
        ui->textBrowser->clear();
        return;
    }
    const auto metadata =
        item->data(MetadataRole).value<ScriptManager::ScriptDirMeta>();
    ui->editProperties->setEnabled(!metadata.isSys);
    ui->textBrowser->updateData(metadata);
}

void ScriptSettingDialog::editSelectedProperties() {
    auto *item = ui->listWidget->currentItem();
    if (!item) {
        return;
    }
    const auto metadata =
        item->data(MetadataRole).value<ScriptManager::ScriptDirMeta>();
    if (metadata.isSys) {
        return;
    }

    ScriptRepositoryPropertiesDialog dialog(metadata, this);
    if (dialog.exec() == QDialog::Accepted) {
        const QSignalBlocker blocker(ui->listWidget);
        setCategoryMetadata(
            *item, ScriptManager::instance().usrDirMeta(metadata.rawName));
        updateCategoryDetails(item);
        Q_EMIT sigOnUserRepositoryChanged();
    }
}

void ScriptSettingDialog::updateSaveButton() {
    ui->btnSave->setEnabled(containUnsavedChanges());
}

void ScriptSettingDialog::saveCategories() {
    QStringList hiddenUser;
    QStringList hiddenSystem;
    const QSignalBlocker blocker(ui->listWidget);
    for (int row = 0; row < ui->listWidget->count(); ++row) {
        auto *item = ui->listWidget->item(row);
        const auto state = item->checkState();
        if (state == Qt::Unchecked) {
            const auto meta =
                item->data(MetadataRole).value<ScriptManager::ScriptDirMeta>();
            (meta.isSys ? hiddenSystem : hiddenUser).append(meta.rawName);
        }
        item->setData(SavedCheckStateRole, int(state));
    }
    auto &settings = SettingManager::instance();
    settings.setUsrHideCats(hiddenUser);
    settings.setSysHideCats(hiddenSystem);
    updateSaveButton();
    Q_EMIT optionNeedRestartChanged();
}

void ScriptSettingDialog::clearConsoleHistory() {
    const auto title = tr("Clear history");
    if (WingMessageBox::question(
            this, title,
            tr("Clear shared history in the main and script consoles?"),
            QMessageBox::Yes | QMessageBox::Cancel,
            QMessageBox::Cancel) != QMessageBox::Yes) {
        return;
    }

    const auto error = CommandHistoryManager::save({});
    if (error != QFileDevice::NoError) {
        const auto reason = error == QFileDevice::PermissionsError
                                ? tr("Permission denied.")
                                : tr("Could not open the history file.");
        WingMessageBox::critical(this, title,
                                 tr("Could not clear history. %1").arg(reason));
        return;
    }

    QConsoleWidget::clearHistory();
    WingMessageBox::information(this, title, tr("History cleared."));
}

void ScriptSettingDialog::createCategoryMenu() {
    auto widget = ui->listWidget;
    widget->setSelectionMode(QListWidget::ExtendedSelection);
    widget->setContextMenuPolicy(Qt::ActionsContextMenu);
    widget->addAction(tr("Show selected"), widget, [widget]() {
        const auto sels = widget->selectedItems();
        for (const auto &item : sels) {
            item->setCheckState(Qt::Checked);
        }
    });
    widget->addAction(tr("Hide selected"), widget, [widget]() {
        const auto sels = widget->selectedItems();
        for (const auto &item : sels) {
            item->setCheckState(Qt::Unchecked);
        }
    });
    auto a = new QAction(widget);
    a->setSeparator(true);
    widget->addAction(a);
    widget->addAction(tr("Select all"), widget, &QListWidget::selectAll);
    widget->addAction(tr("Clear selection"), widget,
                      &QListWidget::clearSelection);
    a = new QAction(widget);
    a->setSeparator(true);
    widget->addAction(a);
    widget->addAction(tr("Discard changes"), this,
                      &ScriptSettingDialog::discard);
}

QIcon ScriptSettingDialog::categoryIcon() const {
    return ThemeManager::instance().standardIcon(
        ThemeManager::StandardIcon::Script);
}

QString ScriptSettingDialog::name() const { return tr("Script"); }

QString ScriptSettingDialog::id() const { return PageId; }

bool ScriptSettingDialog::containUnsavedChanges() const {
    for (int row = 0; row < ui->listWidget->count(); ++row) {
        const auto *item = ui->listWidget->item(row);
        if (item->data(SavedCheckStateRole).toInt() != item->checkState()) {
            return true;
        }
    }
    return false;
}

void ScriptSettingDialog::restore() {
    auto &set = SettingManager::instance();
    set.reset(SettingManager::Script);
    loadData();
}

void ScriptSettingDialog::discard() {
    const QSignalBlocker blocker(ui->listWidget);
    for (int row = 0; row < ui->listWidget->count(); ++row) {
        auto *item = ui->listWidget->item(row);
        item->setCheckState(
            Qt::CheckState(item->data(SavedCheckStateRole).toInt()));
    }
    updateSaveButton();
}
