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
#include <QTextBlock>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextEdit>
#include <QVector>

namespace {

QColor resolvedColor(const QColor &color, const QPalette &palette,
                     QPalette::ColorRole fallback) {
    return color.isValid() ? color : palette.color(fallback);
}

struct PatternFormatState {
    bool inRepeat = false;
    bool afterItem = false;
    int nibbles = 0;
};

void appendOutput(QString *output, QChar c) {
    if (output) {
        output->append(c);
    }
}

void appendFormatted(PatternFormatState &state, QChar c, QString *output) {
    if (c == QLatin1Char('\n')) {
        appendOutput(output, c);
        state = {};
    } else if (state.inRepeat) {
        appendOutput(output, c);
        if (c == QLatin1Char('}')) {
            state.inRepeat = false;
            state.afterItem = true;
        }
    } else if (c.isSpace()) {
        // Display separators do not contribute to byte alignment.
    } else if (c == QLatin1Char('{')) {
        appendOutput(output, c);
        state.inRepeat = true;
        state.nibbles = 0;
    } else if (c == QLatin1Char(')')) {
        appendOutput(output, c);
        state.afterItem = true;
        state.nibbles = 0;
    } else {
        if (state.afterItem && !state.nibbles) {
            appendOutput(output, QLatin1Char(' '));
        }
        appendOutput(output, c.toUpper());
        if (c == QLatin1Char('(')) {
            state.afterItem = false;
            state.nibbles = 0;
        } else {
            state.nibbles = (state.nibbles + 1) % 2;
            state.afterItem = true;
        }
    }
}

int mapPosition(int position, int startPosition, int regionEnd,
                const QVector<int> &positions, int delta) {
    if (position < startPosition) {
        return position;
    }
    if (position <= regionEnd) {
        return startPosition + positions[position - startPosition];
    }
    return position + delta;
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

void BinaryPatternEdit::formatIncremental(int startPosition, int endPosition) {
    auto *doc = document();
    const int maximum = doc->characterCount() - 1;
    startPosition = qBound(0, startPosition, maximum);
    endPosition = qBound(0, endPosition, maximum);
    if (startPosition > endPosition) {
        std::swap(startPosition, endPosition);
    }
    const auto firstBlock = doc->findBlock(startPosition);
    const auto lastBlock = doc->findBlock(endPosition);
    if (!firstBlock.isValid() || !lastBlock.isValid()) {
        return;
    }
    const auto firstText = firstBlock.text();
    int offset = startPosition - firstBlock.position();
    while (offset > 0 && firstText.at(offset - 1).isSpace()) {
        --offset;
    }
    startPosition = firstBlock.position() + offset;
    const int regionEnd = lastBlock.position() + lastBlock.length() - 1;

    PatternFormatState state;
    for (int i = 0; i < offset; ++i) {
        appendFormatted(state, firstText.at(i), nullptr);
    }

    QString input;
    for (auto block = firstBlock; block.isValid(); block = block.next()) {
        const int from = block == firstBlock ? offset : 0;
        input += block.text().sliced(from);
        if (block == lastBlock) {
            break;
        }
        input += QLatin1Char('\n');
    }

    QString output;
    output.reserve(input.size());
    QVector<int> positions(input.size() + 1);
    for (int i = 0; i < input.size(); ++i) {
        appendFormatted(state, input.at(i), &output);
        positions[i + 1] = int(output.size());
    }
    if (input == output) {
        return;
    }

    const auto cursor = textCursor();
    const int delta = int(output.size() - input.size());
    const int anchor = mapPosition(cursor.anchor(), startPosition, regionEnd,
                                   positions, delta);
    const int position = mapPosition(cursor.position(), startPosition,
                                     regionEnd, positions, delta);
    int first = 0;
    while (first < input.size() && first < output.size() &&
           input.at(first) == output.at(first)) {
        ++first;
    }
    int last = 0;
    while (last < input.size() - first && last < output.size() - first &&
           input.at(input.size() - last - 1) ==
               output.at(output.size() - last - 1)) {
        ++last;
    }
    auto replacement = QTextCursor(doc);
    replacement.setPosition(startPosition + first);
    replacement.setPosition(startPosition + input.size() - last,
                            QTextCursor::KeepAnchor);
    replacement.insertText(output.sliced(first, output.size() - first - last));
    replacement.setPosition(anchor);
    replacement.setPosition(position, QTextCursor::KeepAnchor);
    setTextCursor(replacement);
}

void BinaryPatternEdit::keyPressAndFormat(QKeyEvent *event) {
    editAndFormat([this, event] { QPlainTextEdit::keyPressEvent(event); });
}

void BinaryPatternEdit::keyPressEvent(QKeyEvent *event) {
    if (!isReadOnly() &&
        (event->key() == Qt::Key_Backspace || event->key() == Qt::Key_Delete) &&
        event->modifiers() == Qt::NoModifier) {
        auto cursor = textCursor();
        if (cursor.hasSelection()) {
            keyPressAndFormat(event);
            event->accept();
            return;
        }
        const auto direction = event->key() == Qt::Key_Backspace
                                   ? QTextCursor::PreviousCharacter
                                   : QTextCursor::NextCharacter;
        const auto input = toPlainText();
        int position = cursor.position();
        const int step = direction == QTextCursor::PreviousCharacter ? -1 : 1;
        while (true) {
            const int probe = position + (step < 0 ? -1 : 0);
            if (probe < 0 || probe >= input.size() ||
                input.at(probe) != QLatin1Char(' ')) {
                break;
            }
            position += step;
        }
        cursor.beginEditBlock();
        cursor.setPosition(position);
        if (cursor.movePosition(direction, QTextCursor::KeepAnchor)) {
            const int removedStart = cursor.selectionStart();
            cursor.removeSelectedText();
            setTextCursor(cursor);
            formatIncremental(removedStart, cursor.position());
        }
        cursor.endEditBlock();
        event->accept();
        return;
    }
    const bool plainModifiers =
        !(event->modifiers() & (Qt::ControlModifier | Qt::MetaModifier));
    const bool isReturn =
        event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter;
    if (!isReadOnly() && isReturn && plainModifiers) {
        keyPressAndFormat(event);
        return;
    }
    const auto text = event->text();
    if (text.isEmpty() || !text.front().isPrint() || !plainModifiers) {
        QPlainTextEdit::keyPressEvent(event);
        return;
    }
    if (!allowed(text)) {
        event->accept();
        return;
    }
    if (isReadOnly()) {
        QPlainTextEdit::keyPressEvent(event);
        return;
    }
    keyPressAndFormat(event);
}

void BinaryPatternEdit::insertFromMimeData(const QMimeData *source) {
    const auto text = source->text();
    if (isReadOnly() || !allowed(text) || text.isEmpty()) {
        return;
    }
    editAndFormat([this, &text] {
        auto cursor = textCursor();
        cursor.insertText(text);
        setTextCursor(cursor);
    });
}

void BinaryPatternEdit::inputMethodEvent(QInputMethodEvent *event) {
    const auto commit = event->commitString();
    if (!allowed(commit)) {
        return;
    }
    if (commit.isEmpty()) {
        QPlainTextEdit::inputMethodEvent(event);
        return;
    }
    editAndFormat([this, event] { QPlainTextEdit::inputMethodEvent(event); });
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
