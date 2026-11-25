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

#include "scriptprojectdialog.h"
#include "ui_scriptprojectdialog.h"

#include <QDialogButtonBox>
#include <QLabel>
#include <QTextBrowser>

#include "class/settings/thememanager.h"
#include "common/wingmessagebox.h"
#include "luau/plugin/scriptpluginpackage.h"
#include "scriptprojectwidgets.h"
#include "utilities.h"

ScriptProjectDialog::ScriptProjectDialog(QWidget *parent)
    : FramelessDialogBase(parent), ui(std::make_unique<Ui::BundleDetails>()) {
    auto *content = new QWidget(this);
    ui->setupUi(content);
    content->setWindowIcon(ThemeManager::instance().standardIcon(
        ThemeManager::StandardIcon::Script));
    connect(ui->buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    buildUpContent(content);
}

ScriptProjectDialog::~ScriptProjectDialog() = default;

std::optional<ScriptProject>
ScriptProjectDialog::edit(const ScriptProject &project, QWidget *parent) {
    ProjectDialog dialog(project, parent);
    if (dialog.exec() != QDialog::Accepted) {
        return std::nullopt;
    }
    return dialog.project();
}

bool ScriptProjectDialog::showBundle(const QString &path, QWidget *parent) {
    ScriptPluginPackage package;
    const auto loaded = package.load(path);
    if (!loaded) {
        WingMessageBox::critical(parent, tr("Bundle details"), loaded.message);
        return false;
    }
    showBundle(package, parent);
    return true;
}

void ScriptProjectDialog::showBundle(const ScriptPluginPackage &package,
                                     QWidget *parent) {
    ScriptProjectDialog dialog(parent);
    const auto meta = package.metadata();
    const auto image =
        package.readResource(meta.value(QStringLiteral("icon")).toString());
    if (image) {
        QPixmap pixmap;
        if (pixmap.loadFromData(*image)) {
            dialog.ui->icon->setPixmap(pixmap.scaled(
                64, 64, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        }
    }
    auto *details = dialog.ui->browser;
    const auto name = meta.value(QStringLiteral("name")).toString();
    const auto version = meta.value(QStringLiteral("version")).toString();
    details->setHtml(QStringLiteral("<h2>%1</h2><p>%2</p>%3")
                         .arg(name.toHtmlEscaped(), version.toHtmlEscaped(),
                              bundleInfoHtml(package)));
    QObject::connect(details, &QTextBrowser::anchorClicked, &dialog,
                     [&package, &dialog](const QUrl &url) {
                         if (url.scheme() == QStringLiteral("bundle")) {
                             showBundleDocument(package, url.host(), &dialog);
                         }
                     });
    dialog.resize(700, 600);
    Utilities::moveToCenter(&dialog);
    dialog.exec();
}

QString ScriptProjectDialog::bundleInfoHtml(const ScriptPluginPackage &package,
                                            const QString &displayedId,
                                            const QString &displayedAuthor) {
    const auto meta = package.metadata();
    auto html =
        QStringLiteral("<h4 style='margin-top:8px;margin-bottom:2px'>%1</h4>"
                       "<table cellspacing='5'>")
            .arg(tr("Bundle details").toHtmlEscaped());
    const auto addField = [&html](const QString &label, const QString &value) {
        if (!value.isEmpty()) {
            html += QStringLiteral(
                        "<tr><td valign='top'><b>%1</b></td><td>%2</td></tr>")
                        .arg(label.toHtmlEscaped(), value.toHtmlEscaped());
        }
    };
    const auto id = meta.value(QStringLiteral("id")).toString();
    if (id != displayedId) {
        addField(tr("Package ID"), id);
    }
    const auto author = meta.value(QStringLiteral("author")).toString();
    if (author != displayedAuthor) {
        addField(tr("Author"), author);
    }
    addField(tr("Entry script"),
             meta.value(QStringLiteral("entry")).toString());
    addField(tr("Contents"), meta.value(QStringLiteral("mode")).toString() ==
                                     QStringLiteral("bytecode")
                                 ? tr("Bytecode")
                                 : tr("Source"));
    addField(tr("Certificate fingerprint"),
             meta.value(QStringLiteral("certificate")).toString());
    QStringList links;
    if (!meta.value(QStringLiteral("readme")).toString().isEmpty()) {
        links.append(QStringLiteral("<a href='bundle://readme'>%1</a>")
                         .arg(tr("README").toHtmlEscaped()));
    }
    if (!meta.value(QStringLiteral("license")).toString().isEmpty()) {
        links.append(QStringLiteral("<a href='bundle://license'>%1</a>")
                         .arg(tr("License").toHtmlEscaped()));
    }
    html += QStringLiteral("</table>");
    if (!links.isEmpty()) {
        html +=
            QStringLiteral("<p style='margin-top:2px;margin-bottom:2px'>%1</p>")
                .arg(links.join(QStringLiteral(" &nbsp; ")));
    }
    return html;
}

void ScriptProjectDialog::showBundleDocument(const ScriptPluginPackage &package,
                                             const QString &key,
                                             QWidget *parent) {
    const bool readme = key == QStringLiteral("readme");
    if (!readme && key != QStringLiteral("license")) {
        return;
    }
    const auto path = package.metadata().value(key).toString();
    const auto data = package.readResource(path);
    if (!data) {
        return;
    }
    ScriptProjectDialog dialog(parent);
    dialog.setWindowTitle(readme ? tr("README") : tr("License"));
    dialog.ui->icon->hide();
    auto *text = dialog.ui->browser;
    if (path.endsWith(QStringLiteral(".md"), Qt::CaseInsensitive)) {
        text->setMarkdown(QString::fromUtf8(*data));
    } else {
        text->setPlainText(QString::fromUtf8(*data));
    }
    dialog.resize(650, 500);
    Utilities::moveToCenter(&dialog);
    dialog.exec();
}
