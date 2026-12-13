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

#include "uiservices.h"

#include <QApplication>
#include <QFileDialog>
#include <QFont>

#include "WingCodeEdit/wingcodeedit.h"
#include <KSyntaxHighlighting/Repository>

#include "class/application/logger.h"
#include "class/settings/languagemanager.h"
#include "class/settings/settingmanager.h"
#include "class/settings/thememanager.h"
#include "dialog/settingdialog.h"
#include "settings/lspsettingdialog.h"
#include "settings/qeditconfig.h"
#ifdef WINGHEX_USE_FRAMELESS
#include "widgetframe/framelesshelper.h"
#endif

void initializeUiServices(bool scripting) {
    LanguageManager::instance();
    auto &settings = SettingManager::instance();
    Logger::instance().setLogLevel(Logger::Level(settings.logLevel()));
    qApp->setFont(QFont(settings.appFontFamily(), settings.appfontSize()));
    auto &theme = ThemeManager::instance();
    theme.setTheme(ThemeManager::Theme(settings.themeID()));
#ifdef WINGHEX_USE_FRAMELESS
    FramelessHelper::initialize();
#endif
    if (scripting) {
        WingCodeEdit::syntaxRepo().addCustomSearchPath(
            QStringLiteral(":/WingScript/Luau"));
    }
}

void addScriptEditorSettingsPages(SettingDialog *dialog) {
    Q_ASSERT(dialog);
    dialog->addPage(new QEditConfig(false, dialog));
    dialog->addPage(new QEditConfig(true, dialog));
    dialog->addPage(new LspSettingDialog(dialog));
}

SettingDialog *createScriptSettingsDialog(QWidget *parent) {
    auto &set = SettingManager::instance();
    // script settings
    auto dialog = new SettingDialog(
        ThemeManager::instance().standardIcon(
            ThemeManager::StandardIcon::ScriptSettings),
        QCoreApplication::translate("MainWindow", "Scripting environment"),
        parent);
    addScriptEditorSettingsPages(dialog);
    dialog->build();

    const auto ge = set.settingsScriptLayout();
    if (!ge.isEmpty()) {
        dialog->restoreLayout(ge);
    }
    QObject::connect(dialog, &SettingDialog::sigOnClosing, dialog, [dialog]() {
        SettingManager::instance().setSettingsScriptLayout(
            dialog->saveLayout());
    });
    return dialog;
}

QFileDialog::Options fileDialogOptions(QFileDialog::Options options) {
    if (!SettingManager::instance().useNativeFileDialog()) {
        options |= QFileDialog::DontUseNativeDialog;
    }
    return options;
}
