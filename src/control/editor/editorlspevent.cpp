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

#include "editorlspevent.h"

#include <QColor>
#include <QCursor>
#include <QFont>
#include <QHelpEvent>
#include <QTextCharFormat>
#include <QTextDocument>
#include <QTextEdit>
#include <QToolTip>

#include "WingCodeEdit/wingcodeedit.h"
#include <KSyntaxHighlighting/Theme>

#include "luau/lsp/luaulanguageserver.h"

bool EditorLspEvent::processEvent(QEvent *event, LspEditorInterace *editor,
                                  WingCodeEdit *widget) {
    auto type = event->type();
    if (type == QEvent::ToolTip) {
        auto uri = editor->lspFileNameURL();
        if (uri.isEmpty()) {
            return false;
        }

        auto helpEvent = static_cast<QHelpEvent *>(event);
        auto point = helpEvent->pos();
        point.setX(point.x() - widget->lineMarginWidth());
        auto cursor = widget->cursorForPosition(point);
        auto pos = editor->cursorPosition(cursor);

        if (pos.blockNumber < 0 || pos.positionInBlock < 0) {
            return false;
        }

        lsp::HoverParams params{
            uri, {uint(pos.blockNumber), uint(pos.positionInBlock)}};
        const auto globalPosition = helpEvent->globalPos();
        const auto pointerPosition = QCursor::pos();
        const auto revision = widget->document()->revision();
        QToolTip::hideText();
        LuauLanguageServer::instance().requestHover(params).then(
            widget, [editor, widget, uri, globalPosition, pointerPosition,
                     revision](const std::optional<lsp::Hover> &hover) {
                if (!hover || hover->contents.value.isEmpty() ||
                    !widget->isVisible() || uri != editor->lspFileNameURL() ||
                    revision != widget->document()->revision() ||
                    pointerPosition != QCursor::pos()) {
                    return;
                }
                auto text = hover->contents.value;
                if (hover->contents.kind == lsp::MarkupKind::Markdown) {
                    QTextDocument markdown;
                    markdown.setMarkdown(text);
                    text = markdown.toHtml();
                }
                QToolTip::showText(globalPosition, text, widget);
            });
        return true;
    }
    return false;
}

int EditorLspEvent::absolutePositionForLineCharacter(const QTextDocument *doc,
                                                     int line, int character) {
    if (!doc || line < 0 || character < 0) {
        return -1;
    }

    const QTextBlock block = doc->findBlockByNumber(line);
    if (!block.isValid()) {
        return -1;
    }

    const int blockStart = block.position();
    const int blockLenWithoutSeparator = qMax(0, block.length() - 1);

    if (character > blockLenWithoutSeparator) {
        return -1;
    }

    return blockStart + character;
}

WingCodeEdit::SeverityLevel
EditorLspEvent::severityLevel(lsp::DiagnosticSeverity severity) {
    switch (severity) {
    case lsp::DiagnosticSeverity::Error:
        return WingCodeEdit::SeverityLevel::Error;
    case lsp::DiagnosticSeverity::Warning:
        return WingCodeEdit::SeverityLevel::Warning;
    case lsp::DiagnosticSeverity::Information:
        return WingCodeEdit::SeverityLevel::Information;
    case lsp::DiagnosticSeverity::Hint:
        return WingCodeEdit::SeverityLevel::Hint;
    }
    return WingCodeEdit::SeverityLevel::Information;
}

namespace {

QTextCharFormat semanticTokenFormat(const KSyntaxHighlighting::Theme &theme,
                                    lsp::SemanticTokenTypes type) {
    using TokenType = lsp::SemanticTokenTypes;
    using TextStyle = KSyntaxHighlighting::Theme::TextStyle;

    QTextCharFormat format;
    auto style = TextStyle::Normal;
    switch (type) {
    case TokenType::Class:
    case TokenType::Enum:
    case TokenType::Namespace:
        format.setFontWeight(QFont::Bold);
        [[fallthrough]];
    case TokenType::Type:
        style = TextStyle::DataType;
        break;
    case TokenType::Variable:
        style = TextStyle::Variable;
        break;
    case TokenType::Function:
    case TokenType::Method:
        style = TextStyle::Function;
        break;
    default:
        break;
    }

    format.setForeground(QColor::fromRgb(theme.textColor(style)));
    if (theme.isBold(style)) {
        format.setFontWeight(QFont::Bold);
    }
    if (theme.isItalic(style)) {
        format.setFontItalic(true);
    }
    if (theme.isUnderline(style)) {
        format.setFontUnderline(true);
    }
    if (theme.isStrikeThrough(style)) {
        format.setFontStrikeOut(true);
    }
    return format;
}

} // namespace

void EditorLspEvent::applySemanticTokens(WingCodeEdit *editor,
                                         const QVector<SemanticToken> &tokens) {
    Q_ASSERT(editor);
    auto *document = editor->document();
    const auto maxPosition = document->characterCount() - 1;
    const auto theme = editor->theme();
    QList<QTextEdit::ExtraSelection> selections;
    selections.reserve(tokens.size());
    for (const auto &token : tokens) {
        if (token.start.line != token.end.line ||
            token.end.column <= token.start.column) {
            continue;
        }
        const auto start = absolutePositionForLineCharacter(
            document, int(token.start.line), int(token.start.column));
        if (start < 0 || start >= maxPosition) {
            continue;
        }
        const auto length = qMin<qsizetype>(
            token.end.column - token.start.column, maxPosition - start);
        QTextCursor cursor(document);
        cursor.setPosition(start);
        cursor.setPosition(start + int(length), QTextCursor::KeepAnchor);
        selections.append(
            {cursor, semanticTokenFormat(theme, token.tokenType)});
    }
    editor->setExtraSelections(selections);
}
