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

#include "editorsettingdialog.h"
#include "ui_editorsettingdialog.h"

#include "QHexView/document/buffer/qhexstorage.h"

#include "class/settings/settingmanager.h"
#include "class/settings/thememanager.h"
#include "utilities.h"

EditorSettingDialog::EditorSettingDialog(QWidget *parent)
    : WingHex::SettingPage(parent), ui(new Ui::EditorSettingDialog) {
    ui->setupUi(this);
    ui->cbHexWidth->addItems(Utilities::hexLineWidthStrings());

    ui->sbPayloadMemory->setRange(HexStorage::MinimumMemoryMiB,
                                  HexStorage::MaximumMemoryMiB);
    reload();
    auto sm = &SettingManager::instance();
    connect(ui->cbShowaddr, &QCheckBox::toggled, sm,
            &SettingManager::setEditorShowHeader);
    connect(ui->cbShowcol, &QCheckBox::toggled, sm,
            &SettingManager::setEditorShowcol);
    connect(ui->cbShowtext, &QCheckBox::toggled, sm,
            &SettingManager::setEditorShowtext);
    connect(ui->cbCursorSync, &QCheckBox::toggled, sm,
            &SettingManager::setEditorCursorSync);
    connect(ui->sbFontSize, &QSpinBox::valueChanged, sm,
            &SettingManager::setEditorfontSize);
    connect(ui->sbDecStrLimit, &QSpinBox::valueChanged, sm,
            &SettingManager::setDecodeStrlimit);
    connect(ui->sbPayloadMemory, &QSpinBox::valueChanged, sm,
            &SettingManager::setEditorPayloadMemoryMiB);
    connect(ui->sbCopyLimit, &QSpinBox::valueChanged, sm,
            &SettingManager::setCopylimit);
    connect(ui->cbHexWidth, &QComboBox::currentIndexChanged, this,
            [](int index) {
                auto values = Utilities::hexLineValues();
                SettingManager::instance().setEditorHexLineWidth(
                    *std::next(values.begin(), index));
            });
}

EditorSettingDialog::~EditorSettingDialog() { delete ui; }

void EditorSettingDialog::reload() {
    auto &set = SettingManager::instance();
    ui->cbHexWidth->setCurrentIndex(
        Utilities::hexLineWidthIdx(set.editorHexLineWidth()));
    ui->cbShowaddr->setChecked(set.editorShowHeader());
    ui->cbShowcol->setChecked(set.editorShowcol());
    ui->cbShowtext->setChecked(set.editorShowtext());
    ui->cbCursorSync->setChecked(set.editorCursorSync());
    ui->sbFontSize->setValue(set.appfontSize());
    ui->sbDecStrLimit->setValue(set.decodeStrlimit());
    ui->sbCopyLimit->setValue(set.copylimit());
    ui->sbPayloadMemory->setValue(set.editorPayloadMemoryMiB());
}

QIcon EditorSettingDialog::categoryIcon() const {
    return ThemeManager::instance().standardIcon(
        ThemeManager::StandardIcon::Edit);
}

QString EditorSettingDialog::pageTitle() { return tr("Hex editing"); }

QString EditorSettingDialog::name() const { return pageTitle(); }

QString EditorSettingDialog::id() const { return PageId; }

void EditorSettingDialog::restore() {
    SettingManager::instance().reset(SettingManager::Setting::Editor);
    reload();
}
