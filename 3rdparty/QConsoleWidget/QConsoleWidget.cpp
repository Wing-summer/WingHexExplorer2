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

#include "QConsoleWidget.h"

#include <utility>

#include <QAbstractItemView>
#include <QAbstractTextDocumentLayout>
#include <QApplication>
#include <QClipboard>
#include <QDebug>
#include <QKeyEvent>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPointer>
#include <QScrollBar>
#include <QStringListModel>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocumentFragment>
#include <QTextLayout>

#include <KSyntaxHighlighting/Definition>
#include <KSyntaxHighlighting/Repository>
#include <KSyntaxHighlighting/Theme>

QConsoleWidget::QConsoleWidget(QWidget *parent)
    : WingCodeEdit(parent), m_mode(Output), m_inpos(0) {
    setTextInteractionFlags(Qt::TextEditorInteraction);
    setUndoRedoEnabled(false);

    setAutoCloseChar(true);
    setMatchBraces(true);

    setDefaultTheme();
}

QConsoleWidget::~QConsoleWidget() {}

QConsoleWidget::ConsoleMode QConsoleWidget::mode() const { return m_mode; }

void QConsoleWidget::setMode(ConsoleMode m) {
    if (m == m_mode) {
        return;
    }

    if (m == Input) {
        QTextCursor cursor = textCursor();
        cursor.movePosition(QTextCursor::End);
        setTextCursor(cursor);
        m_inpos = cursor.position();
        m_mode = Input;
    }

    if (m == Output) {
        stopHistoryNavigation();
        m_mode = Output;
    }
}

QString QConsoleWidget::getCommandLine() {
    if (m_mode == Output) {
        return {};
    }

    QString code = currentCommandLine();
    code.replace(QChar::ParagraphSeparator, QChar::LineFeed);
    return code.trimmed();
}

void QConsoleWidget::paste() {
    if (mode() != Input || !canPaste()) {
        return;
    }
    QTextCursor textCursor = this->textCursor();
    const QMimeData *const clipboard = QApplication::clipboard()->mimeData();
    const QString text = clipboard->text();
    if (!text.isNull()) {
        stopHistoryNavigation();
        textCursor.insertText(text);
        setTextCursor(textCursor);
    }
}

void QConsoleWidget::handleReturnKey(Qt::KeyboardModifiers mod) {
    Q_UNUSED(mod);

    QString code = getCommandLine();

    // start new block
    appendPlainText(QString());
    setMode(Output);

    QTextCursor textCursor = this->textCursor();
    textCursor.movePosition(QTextCursor::End);
    setTextCursor(textCursor);

    // Update the history
    if (!code.isEmpty()) {
        recordHistory(code);
    }

    Q_EMIT sigOnConsoleCommand(code);
}

void QConsoleWidget::handleTabKey(Qt::KeyboardModifiers mod) {
    const auto key =
        mod.testFlag(Qt::ShiftModifier) ? Qt::Key_Backtab : Qt::Key_Tab;
    QKeyEvent event(QEvent::KeyPress, key, mod, QStringLiteral("\t"));
    WingCodeEdit::keyPressEvent(&event);
}

bool QConsoleWidget::handleBackspaceAtInputStart() { return false; }

void QConsoleWidget::prepareInputNavigation() {}

void QConsoleWidget::handleHistoryKey(QKeyEvent *event) {
    prepareInputNavigation();
    const auto up = event->key() == Qt::Key_Up;
    const auto modifiers = event->modifiers();
    event->accept();
    auto doc = this->document();
    auto cursor = textCursor();
    const auto first = doc->findBlock(m_inpos);
    const auto last = doc->lastBlock();
    auto block = cursor.block();
    doc->documentLayout()->blockBoundingRect(block);
    const auto line =
        block.layout()->lineForTextPosition(cursor.positionInBlock());
    const auto firstLine =
        first.layout()->lineForTextPosition(m_inpos - first.position());
    const auto atBoundary =
        up ? block == first && (!line.isValid() || !firstLine.isValid() ||
                                line.lineNumber() <= firstLine.lineNumber())
           : block == last &&
                 (!line.isValid() ||
                  line.lineNumber() == last.layout()->lineCount() - 1);

    if (modifiers != Qt::NoModifier || !atBoundary) {
        if (cursor.anchor() < m_inpos) {
            cursor.setPosition(m_inpos);
        }
        const auto anchorMode = modifiers.testFlag(Qt::ShiftModifier)
                                    ? QTextCursor::KeepAnchor
                                    : QTextCursor::MoveAnchor;
        cursor.movePosition(up ? QTextCursor::Up : QTextCursor::Down,
                            anchorMode);
        cursor.setPosition(
            qMax(cursor.position(), inputStartForBlock(cursor.block())),
            anchorMode);
        setTextCursor(cursor);
        ensureCursorVisible();
        return;
    }

    if (m_historyIndex < 0) {
        if (!up) {
            return;
        }
        if (m_history.isEmpty()) {
            QApplication::beep();
            return;
        }
        m_historySnapshot = m_history;
        m_historyDraft = currentCommandLine();
        m_historyDraft.replace(QChar::ParagraphSeparator, QChar::LineFeed);
    }

    const auto next = m_historyIndex + (up ? 1 : -1);
    if (next == m_historySnapshot.size()) {
        QApplication::beep();
        return;
    }
    if (next < 0) {
        restoreHistoryDraft();
        return;
    }

    m_historyIndex = next;
    replaceCommandLine(m_historySnapshot.at(m_historyIndex));
    if (up) {
        cursor = textCursor();
        cursor.setPosition(m_inpos);
        setTextCursor(cursor);
    }
}

void QConsoleWidget::keyPressEvent(QKeyEvent *e) {
    if (processCompletionBegin(e)) {
        return;
    }

    int key = e->key();
    if (mode() == Input && (key == Qt::Key_Up || key == Qt::Key_Down ||
                            key == Qt::Key_Tab || key == Qt::Key_Backtab)) {
        prepareInputNavigation();
    }

    QTextCursor textCursor = this->textCursor();
    bool selectionInEditZone = isSelectionInEditZone();

    auto mods = e->modifiers();

    // check for user abort request
    if (mods == Qt::ControlModifier) {
        switch (key) {
        case Qt::Key_Q:
            Q_EMIT sigOnAbortEvaluation();
            e->accept();
            return;
        case Qt::Key_C:
            // Allow copying anywhere in the console ...
            if (textCursor.hasSelection()) {
                copy();
            }
            e->accept();
            return;
        }
    }

    // the rest of key events are ignored during output mode
    if (mode() != Input) {
        e->ignore();
        return;
    }

    if (mods == Qt::ControlModifier) {
        switch (key) {
        case Qt::Key_X:
            // Allow cut only if the selection is limited to the interactive
            // area
            if (selectionInEditZone) {
                stopHistoryNavigation();
                cut();
            }
            e->accept();
            return;
        case Qt::Key_V:
            // Allow paste only if the selection is in the interactive area
            if (selectionInEditZone || isCursorInEditZone()) {
                paste();
            }

            e->accept();
            return;
        case Qt::Key_Backspace:
            e->accept();
            stopHistoryNavigation();
            replaceCommandLine(QString());
            return;
        }
    }

    const auto shiftMod = mods.testFlag(Qt::ShiftModifier);

    const auto navigationKey =
        key == Qt::Key_Up || key == Qt::Key_Down || key == Qt::Key_Left ||
        key == Qt::Key_Right || key == Qt::Key_Home || key == Qt::Key_End ||
        key == Qt::Key_PageUp || key == Qt::Key_PageDown ||
        key == Qt::Key_Shift || key == Qt::Key_Control || key == Qt::Key_Alt;
    if (!navigationKey) {
        stopHistoryNavigation();
    }

    // Force the cursor back to the interactive area
    // for all keys except modifiers
    if (!isCursorInEditZone() && key != Qt::Key_Control &&
        key != Qt::Key_Shift && key != Qt::Key_Alt) {
        auto block = textCursor.block();
        if (block.position() >= document()->findBlock(m_inpos).position()) {
            textCursor.setPosition(inputStartForBlock(block));
        } else {
            textCursor.movePosition(QTextCursor::End);
        }
        setTextCursor(textCursor);
    }

    switch (key) {
    case Qt::Key_Up:
    case Qt::Key_Down:
        handleHistoryKey(e);
        break;

    case Qt::Key_Left: {
        auto pos = textCursor.position();
        auto block = textCursor.block();
        if ((!textCursor.hasSelection() || shiftMod) &&
            pos == inputStartForBlock(block) && pos > m_inpos) {
            textCursor.movePosition(QTextCursor::PreviousBlock,
                                    shiftMod ? QTextCursor::KeepAnchor
                                             : QTextCursor::MoveAnchor);
            textCursor.movePosition(QTextCursor::EndOfBlock,
                                    shiftMod ? QTextCursor::KeepAnchor
                                             : QTextCursor::MoveAnchor);
            setTextCursor(textCursor);
        } else if (pos > inputStartForBlock(block)) {
            processDefaultKeyPressEvent(e);
            auto cursor = this->textCursor();
            if (cursor.position() < inputStartForBlock(block)) {
                cursor.setPosition(inputStartForBlock(block),
                                   shiftMod ? QTextCursor::KeepAnchor
                                            : QTextCursor::MoveAnchor);
                setTextCursor(cursor);
            }
        } else {
            QApplication::beep();
            e->accept();
        }
    } break;

    case Qt::Key_Right: {
        auto block = textCursor.block();
        auto nextBlock = block.next();
        if (textCursor.atBlockEnd() && nextBlock.isValid()) {
            textCursor.setPosition(inputStartForBlock(nextBlock),
                                   shiftMod ? QTextCursor::KeepAnchor
                                            : QTextCursor::MoveAnchor);
            setTextCursor(textCursor);
        } else {
            processDefaultKeyPressEvent(e);
        }
    } break;

    case Qt::Key_Delete:
        e->accept();
        if (selectionInEditZone) {
            cut();
        } else {
            auto block = textCursor.block();
            auto nextBlock = block.next();
            // cursor must be in edit zone
            if (textCursor.hasSelection() ||
                textCursor.selectionStart() < m_inpos) {
                QApplication::beep();
            } else if (!textCursor.hasSelection() && textCursor.atBlockEnd() &&
                       nextBlock.isValid()) {
                textCursor.setPosition(inputStartForBlock(nextBlock),
                                       QTextCursor::KeepAnchor);
                textCursor.removeSelectedText();
                setTextCursor(textCursor);
            } else {
                processDefaultKeyPressEvent(e);
            }
        }
        break;

    case Qt::Key_Backspace: {
        e->accept();
        auto block = textCursor.block();
        if (!textCursor.hasSelection() &&
            textCursor.position() == inputStartForBlock(block) &&
            e->modifiers() == Qt::NoModifier && handleBackspaceAtInputStart()) {
            break;
        }
        if (selectionInEditZone) {
            cut();
        } else {
            // cursor must be in edit zone
            if (textCursor.hasSelection() ||
                textCursor.selectionStart() <= inputStartForBlock(block)) {
                QApplication::beep();
            } else {
                processDefaultKeyPressEvent(e);
            }
        }
    } break;

    case Qt::Key_Tab:
    case Qt::Key_Backtab:
        e->accept();
        if (textCursor.hasSelection() && !selectionInEditZone) {
            return;
        }
        handleTabKey(key == Qt::Key_Backtab ? mods | Qt::ShiftModifier : mods);
        return;

    case Qt::Key_Home:
        e->accept();
        textCursor.setPosition(mods.testFlag(Qt::ControlModifier)
                                   ? m_inpos
                                   : inputStartForBlock(textCursor.block()),
                               shiftMod ? QTextCursor::KeepAnchor
                                        : QTextCursor::MoveAnchor);
        setTextCursor(textCursor);
        break;

    case Qt::Key_Enter:
    case Qt::Key_Return:
        e->accept();
        handleReturnKey(e->modifiers());
        break;

    default:
        e->accept();
        if (textCursor.hasSelection() && !selectionInEditZone &&
            !e->text().isEmpty()) {
            return;
        }
        processDefaultKeyPressEvent(e);
        break;
    }

    if (processCompletionEnd(e)) {
        return;
    }
}

void QConsoleWidget::contextMenuEvent(QContextMenuEvent *event) {
    QMenu *menu = createStandardContextMenu();

    QAction *a;
    if ((a = menu->findChild<QAction *>("edit-cut"))) {
        a->setEnabled(canCut());
    }
    if ((a = menu->findChild<QAction *>("edit-delete"))) {
        a->setEnabled(canCut());
    }
    if ((a = menu->findChild<QAction *>("edit-paste"))) {
        a->setEnabled(canPaste());
    }

    menu->exec(event->globalPos());
    delete menu;
}

bool QConsoleWidget::isSelectionInEditZone() const {
    QTextCursor textCursor = this->textCursor();
    if (!textCursor.hasSelection()) {
        return false;
    }

    return canPaste();
}

bool QConsoleWidget::isCursorInEditZone() const {
    auto textCursor = this->textCursor();
    return textCursor.position() >= inputStartForBlock(textCursor.block());
}

bool QConsoleWidget::canPaste() const {
    QTextCursor textCursor = this->textCursor();
    if (textCursor.position() < inputStartForBlock(textCursor.block())) {
        return false;
    }
    textCursor.setPosition(textCursor.anchor());
    if (textCursor.position() < inputStartForBlock(textCursor.block())) {
        return false;
    }
    return true;
}

bool QConsoleWidget::canCut() const { return isSelectionInEditZone(); }

void QConsoleWidget::replaceCommandLine(const QString &str) {

    // Select the text after the last command prompt ...
    QTextCursor textCursor = this->textCursor();
    textCursor.movePosition(QTextCursor::End);
    textCursor.setPosition(m_inpos, QTextCursor::KeepAnchor);

    // ... and replace it with new string.
    textCursor.insertText(str);

    // move to the end of the document
    textCursor.movePosition(QTextCursor::End);
    setTextCursor(textCursor);
}

QString QConsoleWidget::currentCommandLine() const {
    QTextCursor textCursor = this->textCursor();
    textCursor.movePosition(QTextCursor::End);
    textCursor.setPosition(m_inpos, QTextCursor::KeepAnchor);
    return textCursor.selectedText();
}

int QConsoleWidget::inputStartForBlock(const QTextBlock &block) const {
    return qMax(m_inpos, block.position());
}

int QConsoleWidget::blockTextStart(const QTextBlock &block) const {
    if (block.position() < document()->findBlock(m_inpos).position()) {
        return -1;
    }
    return inputStartForBlock(block) - block.position();
}

void QConsoleWidget::dragMoveEvent(QDragMoveEvent *e) { e->ignore(); }

int QConsoleWidget::currentHeaderPos() const { return m_inpos; }

int QConsoleWidget::write(const QString &message) {
    QTextCursor tc = textCursor();

    if (mode() == Input) {
        // in Input mode output messages are inserted
        // before the edit block

        // get offset of current pos from the end
        int editpos = tc.position();
        tc.movePosition(QTextCursor::End);
        editpos = tc.position() - editpos;

        // convert the input pos as relative from the end
        m_inpos = tc.position() - m_inpos;

        // insert block
        tc.movePosition(QTextCursor::StartOfBlock);
        tc.insertBlock();
        auto id = tc.blockNumber();
        tc.movePosition(QTextCursor::PreviousBlock);

        tc.insertText(message);
        tc.movePosition(QTextCursor::End);
        // restore input pos
        m_inpos = tc.position() - m_inpos;
        // restore the edit pos
        tc.movePosition(QTextCursor::Left, QTextCursor::MoveAnchor, editpos);

        setTextCursor(tc);
        return id;
    } else {
        // in output mode messages are ed
        QTextCursor tc1 = tc;
        tc1.movePosition(QTextCursor::End);

        // check is cursor was not at the end
        // (e.g. had been moved per mouse action)
        bool needsRestore = tc1.position() != tc.position();

        // insert text
        setTextCursor(tc1);
        auto id = tc1.blockNumber();
        tc1.insertText(message);
        ensureCursorVisible();

        // restore cursor if needed
        if (needsRestore) {
            setTextCursor(tc);
        }

        return id;
    }
}

QStringList QConsoleWidget::m_history;

const QStringList &QConsoleWidget::history() { return m_history; }

void QConsoleWidget::recordHistory(const QString &command) {
    constexpr qsizetype HistoryLimit = 100;
    const auto index = m_history.indexOf(command);
    if (index >= 0) {
        m_history.move(index, 0);
        return;
    }
    if (m_history.size() == HistoryLimit) {
        m_history.pop_back();
    }
    m_history.prepend(command);
}

void QConsoleWidget::clearHistory() {
    m_history.clear();

    QList<QPointer<QConsoleWidget>> browsing;
    for (auto *widget : QApplication::allWidgets()) {
        auto *console = qobject_cast<QConsoleWidget *>(widget);
        if (console && console->m_historyIndex >= 0) {
            browsing.append(console);
        }
    }
    for (const auto &console : std::as_const(browsing)) {
        if (console && console->m_historyIndex >= 0) {
            console->restoreHistoryDraft();
        }
    }
}

void QConsoleWidget::stopHistoryNavigation() {
    if (m_historyIndex >= 0) {
        m_historyIndex = -1;
        m_historySnapshot.clear();
        m_historyDraft.clear();
    }
}

void QConsoleWidget::restoreHistoryDraft() {
    const auto draft = std::move(m_historyDraft);
    stopHistoryNavigation();
    replaceCommandLine(draft);
}

void QConsoleWidget::mousePressEvent(QMouseEvent *event) {
    if (event->button() == Qt::MiddleButton) {
        copy();
        QTextCursor cursor = cursorForPosition(event->pos());
        setTextCursor(cursor);
        paste();
        return;
    }
    WingCodeEdit::mousePressEvent(event);
}

void QConsoleWidget::insertFromMimeData(const QMimeData *source) {
    if (mode() == Input && canPaste()) {
        stopHistoryNavigation();
        WingCodeEdit::insertFromMimeData(source);
    }
}
