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

#include "scriptinfobroswer.h"

#include <QScrollBar>
#include <QTextCursor>
#include <QTextDocument>

namespace {
QString detailField(const QString &label, const QString &value) {
    if (value.isEmpty()) {
        return {};
    }
    return QStringLiteral("<tr><td valign='top'><b>%1</b></td><td>%2</td></tr>")
        .arg(label.toHtmlEscaped(), value);
}
} // namespace

ScriptInfoBroswer::ScriptInfoBroswer(QWidget *parent) : QTextBrowser(parent) {
    setUndoRedoEnabled(false);
    setOpenLinks(true);
    setOpenExternalLinks(true);
    setReadOnly(true);
    setAcceptRichText(true);
}

void ScriptInfoBroswer::updateData(const ScriptManager::ScriptDirMeta &meta) {
    m_icon = meta.icon;
    m_isSys = meta.isSys;
    const QUrl iconUrl(QStringLiteral("scicon:/repository"));
    document()->addResource(
        QTextDocument::ImageResource, iconUrl,
        loadResource(QTextDocument::ImageResource, iconUrl));

    auto details = QStringLiteral("<table cellspacing='5'>");
    details += detailField(tr("Name"), meta.name.toHtmlEscaped());
    details += detailField(tr("Folder name"), meta.rawName.toHtmlEscaped());
    details += detailField(tr("Version"), meta.version.toHtmlEscaped());
    details += detailField(tr("Author"), meta.author.toHtmlEscaped());
    details += detailField(tr("License"), meta.license.toHtmlEscaped());
    details += detailField(tr("Context menu"), meta.isContextMenu
                                                   ? QStringLiteral("true")
                                                   : QStringLiteral("false"));
    if (!meta.homepage.isEmpty()) {
        const auto homepage = meta.homepage.toHtmlEscaped();
        const QUrl url(meta.homepage);
        const bool webLink =
            url.isValid() && (url.scheme() == QStringLiteral("https") ||
                              url.scheme() == QStringLiteral("http"));
        details += detailField(
            tr("Homepage"),
            webLink
                ? QStringLiteral("<a href='%1'>%2</a>")
                      .arg(QString::fromLatin1(url.toEncoded()).toHtmlEscaped(),
                           homepage)
                : homepage);
    }
    details += QStringLiteral("</table>");
    if (!meta.comment.isEmpty()) {
        details +=
            QStringLiteral(
                "<p style='margin-top:6px;margin-bottom:2px'><b>%1</b></p>%2")
                .arg(tr("Comment").toHtmlEscaped(), meta.comment);
    }
    setHtml(QStringLiteral(
                "<img src='scicon:/repository' width='48' height='48'>%1")
                .arg(details));
    moveCursor(QTextCursor::Start);
    verticalScrollBar()->setValue(0);
}

QVariant ScriptInfoBroswer::loadResource(int type, const QUrl &name) {
    if (type == QTextDocument::ImageResource) {
        if (QStringLiteral("scicon").compare(name.scheme())) {
            return {};
        }

        constexpr auto wh = 48;
        if (m_icon.isNull()) {
            return ThemeManager::instance()
                .standardIcon(
                    m_isSys ? ThemeManager::StandardIcon::ScriptFolder
                            : ThemeManager::StandardIcon::UserScriptFolder)
                .pixmap(wh, wh);
        } else {
            return m_icon.pixmap(wh, wh);
        }
    }

    return QTextBrowser::loadResource(type, name);
}
