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

#ifndef SCRIPTPROJECTDIALOG_H
#define SCRIPTPROJECTDIALOG_H

#include <memory>
#include <optional>

#include <QCoreApplication>
#include <QTextBrowser>
#include <QWidget>

#include "framelessdialogbase.h"
#include "luau/plugin/scriptpluginpackage.h"
#include "luau/scriptbuild.h"

namespace Ui {
class BundleDetails;
}

class ScriptProjectDialog final : public FramelessDialogBase {
    Q_OBJECT

public:
    virtual ~ScriptProjectDialog() override;

    static std::optional<ScriptProject> edit(const ScriptProject &project,
                                             QWidget *parent);
    static bool showBundle(const QString &path, QWidget *parent);
    static void showBundle(const ScriptPluginPackage &package, QWidget *parent);
    static QString bundleInfoHtml(const ScriptPluginPackage &package,
                                  const QString &displayedId = {},
                                  const QString &displayedAuthor = {});
    static void showBundleDocument(const ScriptPluginPackage &package,
                                   const QString &key, QWidget *parent);

private:
    explicit ScriptProjectDialog(QWidget *parent);

    std::unique_ptr<Ui::BundleDetails> ui;
};

#endif // SCRIPTPROJECTDIALOG_H
