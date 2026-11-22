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

#ifndef SCRIPTPACKAGEDIALOG_H
#define SCRIPTPACKAGEDIALOG_H

#include <functional>
#include <memory>

#include <QFutureWatcher>
#include <QPushButton>

#include "framelessdialogbase.h"
#include "luau/scriptbuild.h"

class ScriptBuildOutput final {
public:
    static QString outputBasePath(const QString &input);

    static QString chooseArtifactFile(QWidget *parent, const QString &caption,
                                      const QString &initialPath,
                                      const QString &filter,
                                      const QString &suffix);

    static bool confirmOutput(QWidget *parent, const QString &caption,
                              const QString &path);
};

using BuildReport = std::function<void(const QString &, bool)>;

namespace Ui {
class PackageDialog;
}

class PackageDialog final : public FramelessDialogBase {
    Q_OBJECT

public:
    explicit PackageDialog(const QString &input, const ScriptProject *project,
                           const BuildReport &report, QWidget *parent);

    QString output() const;

    ScriptPackageOptions options() const;

    virtual ~PackageDialog() override;

    virtual void accept() override;

private:
    std::unique_ptr<Ui::PackageDialog> ui;

    void browseOutput();

    void browseKey();

    void setCounts(qsizetype scripts, qsizetype resources);

    void showAnalysis();

private:
    BuildReport m_report;
    QString m_suffix;
    QPushButton *m_package = nullptr;
    QFutureWatcher<ScriptProjectFiles> m_analysis;
};

#endif // SCRIPTPACKAGEDIALOG_H
