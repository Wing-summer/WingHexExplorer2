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

#include "binarypatternedit.h"

#include <algorithm>

#include <QColor>
#include <QFontDatabase>
#include <QPalette>
#include <QRegularExpression>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextEdit>

namespace {

QColor resolvedColor(const QColor &color, const QPalette &palette,
                     QPalette::ColorRole fallback) {
    return color.isValid() ? color : palette.color(fallback);
}

} // namespace

BinaryPatternHighlighter::BinaryPatternHighlighter(BinaryPatternEdit *editor)
    : QSyntaxHighlighter(editor->document()), m_editor(editor) {}

void BinaryPatternHighlighter::highlightBlock(const QString &text) {
    const auto palette = m_editor->palette();
    const auto hex =
        resolvedColor(m_editor->hexColor(), palette, QPalette::Text);
    const auto wildcard =
        resolvedColor(m_editor->wildcardColor(), palette, QPalette::Link);
    const auto group =
        resolvedColor(m_editor->groupColor(), palette, QPalette::LinkVisited);
    const auto repeat =
        resolvedColor(m_editor->repeatColor(), palette, QPalette::Highlight);
    bool inRepeat = previousBlockState() == 1;
    QTextCharFormat format;
    for (int i = 0; i < text.size(); ++i) {
        const auto c = text.at(i);
        if (c == '{') {
            inRepeat = true;
        }
        QColor color = hex;
        if (inRepeat) {
            color = repeat;
        } else if (c == '?') {
            color = wildcard;
        } else if (c == '(' || c == ')') {
            color = group;
        }
        format.setForeground(color);
        setFormat(i, 1, format);
        if (c == '}') {
            inRepeat = false;
        }
    }
    setCurrentBlockState(inRepeat ? 1 : 0);
}

BinaryPatternEdit::BinaryPatternEdit(QWidget *parent)
    : QPlainTextEdit(parent),
      m_highlighter(new BinaryPatternHighlighter(this)) {
    setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    setTabChangesFocus(true);
    setAccessibleName(tr("Binary pattern"));
    setMinimumHeight(fontMetrics().height() * 4);
}

void BinaryPatternEdit::changeEvent(QEvent *event) {
    QPlainTextEdit::changeEvent(event);
    if (event->type() == QEvent::PaletteChange ||
        event->type() == QEvent::StyleChange) {
        m_highlighter->rehighlight();
    }
}

bool BinaryPatternEdit::allowed(const QString &text) {
    static const QRegularExpression invalid(
        QStringLiteral(R"([^0-9a-fA-F?(){},\s])"));
    if (text.contains(invalid)) {
        Q_EMIT sigOnInvalidPatternInput();
        return false;
    }
    return true;
}

void BinaryPatternEdit::keyPressEvent(QKeyEvent *event) {
    const auto text = event->text();
    if (!text.isEmpty() && text.front().isPrint() &&
        !(event->modifiers() & (Qt::ControlModifier | Qt::MetaModifier)) &&
        !allowed(text)) {
        event->accept();
        return;
    }
    QPlainTextEdit::keyPressEvent(event);
}

void BinaryPatternEdit::insertFromMimeData(const QMimeData *source) {
    const auto text = source->text();
    if (allowed(text)) {
        auto cursor = textCursor();
        cursor.beginEditBlock();
        cursor.insertText(text);
        cursor.endEditBlock();
        setTextCursor(cursor);
    }
}

void BinaryPatternEdit::inputMethodEvent(QInputMethodEvent *event) {
    if (allowed(event->commitString())) {
        QPlainTextEdit::inputMethodEvent(event);
    }
}

void BinaryPatternEdit::markError(qsizetype offset, const QColor &color) {
    if (offset < 0 || document()->isEmpty()) {
        setExtraSelections({});
        return;
    }
    QTextEdit::ExtraSelection selection;
    selection.cursor = textCursor();
    selection.cursor.setPosition(
        int(std::min<qsizetype>(offset, document()->characterCount() - 2)));
    selection.cursor.movePosition(QTextCursor::NextCharacter,
                                  QTextCursor::KeepAnchor);
    selection.format.setUnderlineStyle(QTextCharFormat::WaveUnderline);
    selection.format.setUnderlineColor(color);
    setExtraSelections({selection});
}

void BinaryPatternEdit::updateColor(QColor &current, const QColor &color) {
    if (current == color) {
        return;
    }
    current = color;
    m_highlighter->rehighlight();
}

void BinaryPatternEdit::setHexColor(const QColor &color) {
    updateColor(m_hexColor, color);
}

void BinaryPatternEdit::setWildcardColor(const QColor &color) {
    updateColor(m_wildcardColor, color);
}

void BinaryPatternEdit::setGroupColor(const QColor &color) {
    updateColor(m_groupColor, color);
}

void BinaryPatternEdit::setRepeatColor(const QColor &color) {
    updateColor(m_repeatColor, color);
}
