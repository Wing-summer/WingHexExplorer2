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

#include "scriptpackagedialog.h"
#include "ui_scriptpackagedialog.h"

#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QtConcurrentRun>

#include "class/application/uiservices.h"
#include "class/file/fileutilities.h"
#include "class/settings/thememanager.h"
#include "luau/runtime/scriptfile.h"
#include "utilities.h"

QString ScriptBuildOutput::outputBasePath(const QString &input) {
    const QFileInfo file(input);
    QDir directory(file.absolutePath());
    if (ScriptFiles::isProject(input)) {
        directory.cdUp();
    }
    return directory.filePath(file.completeBaseName());
}

QString ScriptBuildOutput::chooseArtifactFile(QWidget *parent,
                                              const QString &caption,
                                              const QString &initialPath,
                                              const QString &filter,
                                              const QString &suffix) {
    auto output = QFileDialog::getSaveFileName(
        parent, caption, initialPath, filter, nullptr,
        fileDialogOptions(QFileDialog::DontConfirmOverwrite));
    if (!output.isEmpty() && FileUtilities::suffix(output).isEmpty()) {
        output += suffix;
    }
    return output;
}

bool ScriptBuildOutput::confirmOutput(QWidget *parent, const QString &caption,
                                      const QString &path) {
    return !QFileInfo::exists(path) ||
           QMessageBox::question(
               parent, caption,
               QCoreApplication::translate("ScriptBuildDialog",
                                           "Replace the existing file?") +
                   QStringLiteral("\n") + QDir::toNativeSeparators(path),
               QMessageBox::Yes | QMessageBox::No,
               QMessageBox::No) == QMessageBox::Yes;
}

PackageDialog::PackageDialog(const QString &input, const ScriptProject *project,
                             const BuildReport &report, QWidget *parent)
    : FramelessDialogBase(parent), ui(std::make_unique<Ui::PackageDialog>()),
      m_report(report),
      m_suffix(project ? ScriptBuild::packageSuffix(project->kind)
                       : ScriptFiles::suffix(ScriptFiles::Kind::ScriptBundle)) {
    auto *content = new QWidget(this);
    ui->setupUi(content);
    content->setWindowIcon(ThemeManager::instance().standardIcon(
        ThemeManager::StandardIcon::Device));

    ui->output->setText(ScriptBuildOutput::outputBasePath(input) + m_suffix);
    ui->bytecode->setChecked(project && project->packageBytecode);
    ui->diagnostics->setMaximumHeight(fontMetrics().lineSpacing() * 5);
    ui->diagnostics->hide();

    m_package = ui->buttons->button(QDialogButtonBox::Ok);
    m_package->setText(tr("Package"));
    connect(ui->chooseOutput, &QPushButton::clicked, this,
            &PackageDialog::browseOutput);
    connect(ui->chooseKey, &QPushButton::clicked, this,
            &PackageDialog::browseKey);
    connect(ui->buttons, &QDialogButtonBox::accepted, this,
            &PackageDialog::accept);
    connect(ui->buttons, &QDialogButtonBox::rejected, this,
            &PackageDialog::reject);

    if (project) {
        m_package->setEnabled(false);
        ui->summary->setText(tr("Collecting project files..."));
        connect(&m_analysis, &QFutureWatcher<ScriptProjectFiles>::finished,
                this, &PackageDialog::showAnalysis);
        m_analysis.setFuture(QtConcurrent::run(&ScriptBuild::collect, *project,
                                               QMap<QString, QByteArray>{}));
    } else {
        setCounts(1, 0);
    }
    buildUpContent(content);
    resize(fontMetrics().horizontalAdvance(QChar('0')) * 60,
           sizeHint().height());
    Utilities::moveToCenter(this);
}

PackageDialog::~PackageDialog() = default;

QString PackageDialog::output() const { return ui->output->text(); }

ScriptPackageOptions PackageDialog::options() const {
    ScriptPackageOptions options;
    options.bytecode = ui->bytecode->isChecked();
    options.privateKey = ui->key->text();
    return options;
}

void PackageDialog::accept() {
    if (m_package->isEnabled() &&
        ScriptBuildOutput::confirmOutput(this, windowTitle(), output())) {
        FramelessDialogBase::accept();
    }
}

void PackageDialog::browseOutput() {
    const auto path = ScriptBuildOutput::chooseArtifactFile(
        this, windowTitle(), output(), tr("Luau bundle (*%1)").arg(m_suffix),
        m_suffix);
    if (!path.isEmpty()) {
        ui->output->setText(path);
    }
}

void PackageDialog::browseKey() {
    const auto path = QFileDialog::getOpenFileName(
        this, tr("Choose signing private key"), ui->key->text(),
        tr("PEM private keys (*.pem);;All files (*)"), nullptr,
        fileDialogOptions());
    if (!path.isEmpty()) {
        ui->key->setText(path);
    }
}

void PackageDialog::setCounts(qsizetype scripts, qsizetype resources) {
    ui->summary->setText(
        tr("Scripts %1 · Resources %2").arg(scripts).arg(resources));
}

void PackageDialog::showAnalysis() {
    const auto files = m_analysis.result();
    if (!files) {
        ui->summary->setText(files.message);
        if (m_report) {
            m_report(files.message, true);
        }
        return;
    }
    setCounts(files.modules.size(), files.resources.size());
    if (!files.warnings.isEmpty()) {
        ui->diagnostics->setPlainText(files.warnings.join('\n'));
        ui->diagnostics->show();
        if (m_report) {
            for (const auto &warning : files.warnings) {
                m_report(warning, false);
            }
        }
    }
    m_package->setEnabled(true);
}
