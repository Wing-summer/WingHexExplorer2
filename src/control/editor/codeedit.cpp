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

#include "codeedit.h"

#include <utility>

#include <QAbstractItemView>
#include <QAction>
#include <QIcon>
#include <QMenu>
#include <QMetaEnum>
#include <QModelIndex>
#include <QPainter>
#include <QScrollBar>
#include <QShortcut>

#include <KSyntaxHighlighting/Definition>
#include <KSyntaxHighlighting/Repository>
#include <KSyntaxHighlighting/Theme>

#include "class/settings/thememanager.h"
#include "class/util/qkeysequences.h"
#include "luau/runtime/scriptsettings.h"
#include "model/codecompletionmodel.h"
#include "searchreplacewidget.h"
#include "wingcompleter.h"

CodeEdit::CodeEdit(QWidget *parent)
    : WingCodeEdit(parent), m_luauActions(this) {
    connect(this->document(), &QTextDocument::modificationChanged, this,
            &CodeEdit::sigOnContentModified);
    addEditorBasicShortcut();
    addMoveLineShortcut();
    m_luauActions.addAction(
        addAction(tr("Go to definition"), Qt::Key_F12, this, [this] {
            Q_EMIT sigOnNavigationRequested(actionCursor(), false);
        }));
    m_luauActions.addAction(addAction(
        tr("Go to type definition"), Qt::SHIFT | Qt::Key_F12, this,
        [this] { Q_EMIT sigOnNavigationRequested(actionCursor(), true); }));
    m_luauActions.addAction(
        addAction(tr("Rename symbol"), Qt::Key_F2, this,
                  [this] { Q_EMIT sigOnRenameRequested(actionCursor()); }));
    for (auto &&action : m_luauActions.actions()) {
        action->setShortcutContext(Qt::WidgetShortcut);
    }
    setLuauActionsEnabled(false);
    viewport()->setMouseTracking(true);
    m_definitionHoverTimer.setSingleShot(true);
    m_definitionHoverTimer.setInterval(65);
    connect(&m_definitionHoverTimer, &QTimer::timeout, this,
            [this] { Q_EMIT sigOnDefinitionHoverChanged(m_definitionHover); });
    connect(document(), &QTextDocument::contentsChanged, this, [this] {
        clearDefinitionHover();
        setRenameHighlights({});
    });

    connect(&ScriptSettings::instance(),
            &ScriptSettings::sigOnEditorSettingsUpdate, this,
            &CodeEdit::applyEditorSetStyle);
    connect(&ThemeManager::instance(), &ThemeManager::sigOnThemeChanged, this,
            &CodeEdit::applyEditorSetStyle);
    applyEditorSetStyle();
    setShowSymbolMark(true);

    m_searchWidget = new SearchReplaceWidget(this);
    connect(this, &CodeEdit::textChanged, this, [this] {
        if (m_searchWidget->isVisible()) {
            showSearchReplaceBar(false, false);
        }
    });

    m_gotoWidget = new GotoLineWidget(this);
    connect(this, &CodeEdit::blockCountChanged, m_gotoWidget,
            &GotoLineWidget::setTotalLines);
    connect(m_gotoWidget, &GotoLineWidget::sigOnGotoLine, this,
            [this](int line) {
                auto doc = document();
                auto block = doc->findBlockByNumber(line - 1);

                if (block.isValid()) {
                    QTextCursor cursor(block);
                    cursor.movePosition(QTextCursor::StartOfBlock);
                    setTextCursor(cursor);
                    ensureCursorVisible();
                }
            });

    showSearchReplaceBar(false, false);
    showGotoBar(false);
}

void CodeEdit::showSearchReplaceBar(bool show, bool replace) {
    if (m_gotoWidget->isVisible()) {
        showGotoBar(false);
    }
    m_searchWidget->setVisible(show);
    m_searchWidget->setEnabled(show);
    if (show) {
        const QTextCursor cursor = textCursor();
        if (cursor.hasSelection()) {
            m_searchWidget->setSearchText(cursor.selectedText());
        }
        m_searchWidget->setReplaceMode(replace);
        m_searchWidget->activate();
        m_searchWidget->resize(m_searchWidget->sizeHint());
    } else {
        clearLiveSearch();
        setFocus(Qt::OtherFocusReason);
    }
}

void CodeEdit::showGotoBar(bool show) {
    if (m_searchWidget->isVisible()) {
        showSearchReplaceBar(false, false);
    }
    m_gotoWidget->setOriginLine(textCursor().blockNumber() + 1);
    m_gotoWidget->setVisible(show);
    m_gotoWidget->setEnabled(show);
    m_gotoWidget->resize(m_gotoWidget->sizeHint());
}

void CodeEdit::onCompletion(const QModelIndex &index) {
    auto completer = this->completer();
    if (completer->widget() != this) {
        return;
    }

    const auto tip = index.data(Qt::SelfDataRole).value<CodeInfoTip>();
    if (tip.applyEdit(this, completer->completionPrefix(), true)) {
        reindentCurrentLine();
    }
}

void CodeEdit::addEditorBasicShortcut() {
    auto find = new QShortcut(QKeySequence(QKeySequence::Find), this);
    find->setContext(Qt::WidgetShortcut);
    connect(find, &QShortcut::activated, this,
            [this]() { showSearchReplaceBar(true, false); });

    auto replace = new QShortcut(QKeySequence(QKeySequence::Replace), this);
    replace->setContext(Qt::WidgetShortcut);
    connect(replace, &QShortcut::activated, this,
            [this]() { showSearchReplaceBar(true, true); });

    auto gotoShortcut = new QShortcut(
        QKeySequences::instance().keySequence(QKeySequences::Key::GOTO), this);
    connect(gotoShortcut, &QShortcut::activated, this,
            [this]() { showGotoBar(true); });
}

void CodeEdit::addMoveLineShortcut() {
    auto upLines = new QShortcut(
        QKeySequence(Qt::ControlModifier | Qt::AltModifier | Qt::Key_Up), this);
    upLines->setContext(Qt::WidgetShortcut);
    connect(upLines, &QShortcut::activated, this,
            [this]() { moveLines(QTextCursor::PreviousBlock); });
    auto downLines = new QShortcut(
        QKeySequence(Qt::ControlModifier | Qt::AltModifier | Qt::Key_Down),
        this);
    downLines->setContext(Qt::WidgetShortcut);
    connect(downLines, &QShortcut::activated, this,
            [this]() { moveLines(QTextCursor::NextBlock); });
}

void CodeEdit::applyEditorSetStyle() {
    auto &set = ScriptSettings::instance();

    auto thname = set.editorTheme();
    if (thname.isEmpty()) {
        switch (ThemeManager::instance().currentTheme()) {
        case ThemeManager::Theme::Dark:
            this->setTheme(syntaxRepo().defaultTheme(
                KSyntaxHighlighting::Repository::DarkTheme));
            break;
        case ThemeManager::Theme::System:
            // should not go there
            Q_ASSERT(false);
            Q_FALLTHROUGH();
        case ThemeManager::Theme::Light:
            this->setTheme(syntaxRepo().defaultTheme(
                KSyntaxHighlighting::Repository::LightTheme));
            break;
        }
    } else {
        this->setTheme(syntaxRepo().theme(thname));
    }

    setDefaultFont(set.editorFont());
    this->setTabWidth(set.editorTabWidth());
    this->setIndentationMode(WingCodeEdit::IndentationMode(set.editorInden()));
    this->setShowLineNumbers(set.editorShowLineNumber());
    this->setShowFolding(set.editorFolding());
    this->setShowIndentGuides(set.editorShowGuideLine());
    this->setWordWrap(set.editorWordWrap());
    this->setMatchBraces(set.editorMatchBraces());
    this->setShowWhitespace(set.editorShowWhiteSpace());
    this->setAutoCloseChar(set.editorAutoCloseChar());
    this->setAutoIndent(set.editorAutoIden());
}

void CodeEdit::toggleComment() {
    auto cursor = this->textCursor();
    if (cursor.hasSelection()) {
        auto start = cursor.selectionStart();
        auto end = cursor.selectionEnd();
        auto cmtbegin = QStringLiteral("/*");
        auto cmtend = QStringLiteral("*/");

        // only add comment
        cursor.beginEditBlock();
        cursor.setPosition(end);
        cursor.insertText(cmtend);
        cursor.setPosition(start);
        cursor.insertText(cmtbegin);
        cursor.endEditBlock();
    } else {
        auto blk = cursor.block();
        auto txt = blk.text();
        auto comment = QStringLiteral("//");

        cursor.movePosition(QTextCursor::StartOfLine);
        auto r = std::find_if_not(txt.begin(), txt.end(),
                                  [](const QChar &ch) { return ch.isSpace(); });
        auto len = std::distance(txt.begin(), r);
        cursor.movePosition(QTextCursor::NextCharacter, QTextCursor::MoveAnchor,
                            len);
        auto oldcur = cursor;
        if (r == txt.end() || len + 2 > txt.length()) {
            cursor.insertText(comment);
        } else {
            cursor.movePosition(QTextCursor::NextCharacter,
                                QTextCursor::KeepAnchor, 2);
            auto sel = cursor.selectedText();
            if (sel == comment) {
                cursor.removeSelectedText();
            } else {
                oldcur.insertText(comment);
            }
        }
    }
}

void CodeEdit::setContentModified(bool b) { Q_EMIT sigOnContentModified(b); }

void CodeEdit::resizeEvent(QResizeEvent *event) {
    if (event) {
        WingCodeEdit::resizeEvent(event);
    }

    // Move the search widget to the upper-right corner
    auto margins = this->contentsMargins();
    auto off =
        this->width() - margins.right() - this->verticalScrollBar()->width();
    auto top = margins.top();

    auto size = m_searchWidget->sizeHint();
    m_searchWidget->resize(size);
    m_searchWidget->move(off - size.width(), top);

    size = m_gotoWidget->sizeHint();
    m_gotoWidget->resize(size);
    m_gotoWidget->move(off - size.width(), top);
}

void CodeEdit::keyPressEvent(QKeyEvent *event) {
    if (event->key() == Qt::Key_Control && !event->isAutoRepeat() &&
        viewport()->underMouse()) {
        updateDefinitionHover(viewport()->mapFromGlobal(QCursor::pos()));
    }
    bool unHandled = true;
    if (event->matches(QKeySequence::Find)) {
        showSearchReplaceBar(true, false);
        unHandled = false;
    } else if (event->matches(QKeySequence::Replace)) {
        showSearchReplaceBar(true, true);
        unHandled = false;
    } else {
        auto gotoSc =
            QKeySequences::instance().keySequence(QKeySequences::Key::GOTO);
        if (QKeySequence(event->keyCombination()).matches(gotoSc)) {
            showGotoBar(true);
            unHandled = false;
        } else {
            switch (event->key()) {
            case Qt::Key_Escape:
                if (m_searchWidget->isVisible()) {
                    m_searchWidget->cancel();
                    unHandled = false;
                }
                if (m_gotoWidget->isVisible()) {
                    m_gotoWidget->cancel();
                    unHandled = false;
                }
                break;
            case Qt::Key_Return:
            case Qt::Key_Enter:
                if (m_searchWidget->isVisible()) {
                    m_searchWidget->accept();
                    unHandled = false;
                }
                if (m_gotoWidget->isVisible()) {
                    m_gotoWidget->accept();
                    unHandled = false;
                }
                break;
            case Qt::Key_Slash: {
                if (event->modifiers() == Qt::ControlModifier) {
                    toggleComment();
                }
            } break;
            default:
                break;
            }
        }
    }

    if (unHandled) {
        if (isHelpTooltipVisible()) {
            if (event->modifiers() == Qt::KeyboardModifier::NoModifier) {
                auto key = event->key();
                if (auto c = completer()) {
                    auto pp = c->popup();
                    if (!pp || !pp->isVisible()) {
                        if (key == Qt::Key_Enter || key == Qt::Key_Return) {
                            hideHelpTooltip();
                        }
                    }
                }
            }
        }
        WingCodeEdit::keyPressEvent(event);
    }
}

void CodeEdit::contextMenuEvent(QContextMenuEvent *event) {
    QMenu menu(this);
    if (event->reason() == QContextMenuEvent::Mouse) {
        m_contextActionCursor = cursorForPosition(event->pos());
    }

    auto &theme = ThemeManager::instance();
    menu.addAction(theme.standardIcon(ThemeManager::StandardIcon::Copy),
                   tr("Copy"), QKeySequence(QKeySequence::Copy), this,
                   &CodeEdit::copy);
    menu.addAction(theme.standardIcon(ThemeManager::StandardIcon::Cut),
                   tr("Cut"), QKeySequence(QKeySequence::Cut), this,
                   &CodeEdit::cut);
    menu.addAction(theme.standardIcon(ThemeManager::StandardIcon::Paste),
                   tr("Paste"), QKeySequence(QKeySequence::Paste), this,
                   &CodeEdit::paste);
    menu.addSeparator();

    menu.addAction(theme.standardIcon(ThemeManager::StandardIcon::Find),
                   tr("Find"), QKeySequence(QKeySequence::Find), this,
                   [this]() { showSearchReplaceBar(true, false); });
    menu.addAction(theme.standardIcon(ThemeManager::StandardIcon::Replace),
                   tr("Replace"), QKeySequence(QKeySequence::Replace), this,
                   [this]() { showSearchReplaceBar(true, true); });
    menu.addAction(
        theme.standardIcon(ThemeManager::StandardIcon::GoTo), tr("Go to"),
        QKeySequences::instance().keySequence(QKeySequences::Key::GOTO), this,
        [this]() { showGotoBar(true); });
    if (m_luauActions.isEnabled()) {
        menu.addSeparator();
        menu.addActions(m_luauActions.actions());
    }
    menu.addSeparator();

    menu.addAction(tr("Toggle comment"),
                   QKeySequence(Qt::ControlModifier | Qt::Key_Slash), this,
                   &CodeEdit::toggleComment);

    menu.addAction(tr("Toggle folding"), this, [this]() {
        if (isCurrentLineFolded()) {
            unfoldCurrentLine();
        } else {
            foldCurrentLine();
        }
    });
    menu.addAction(tr("Fold all"), this, [this]() { foldAll(); });

    menu.exec(event->globalPos());
    m_contextActionCursor = {};
}

void CodeEdit::mousePressEvent(QMouseEvent *event) {
    if (isHelpTooltipVisible()) {
        hideHelpTooltip();
    }
    if (m_luauActions.isEnabled() && event->button() == Qt::LeftButton &&
        event->modifiers() == Qt::ControlModifier) {
        const auto cursor = definitionCursorAt(event->position().toPoint());
        if (!cursor.isNull()) {
            setFocus(Qt::MouseFocusReason);
            Q_EMIT sigOnNavigationRequested(cursor, false);
            event->accept();
            return;
        }
    }
    WingCodeEdit::mousePressEvent(event);
}

void CodeEdit::setLuauActionsEnabled(bool enabled) {
    m_luauActions.setEnabled(enabled);
    if (!enabled) {
        clearDefinitionHover();
    }
}

bool CodeEdit::event(QEvent *event) {
    if (event->type() == QEvent::FocusOut) {
        clearDefinitionHover();
    } else if (event->type() == QEvent::KeyRelease) {
        const auto *key = static_cast<QKeyEvent *>(event);
        if (key->key() == Qt::Key_Control && !key->isAutoRepeat()) {
            clearDefinitionHover();
        }
    }
    return WingCodeEdit::event(event);
}

bool CodeEdit::viewportEvent(QEvent *event) {
    if (event->type() == QEvent::Leave) {
        clearDefinitionHover();
    }
    const auto handled = WingCodeEdit::viewportEvent(event);
    if (event->type() == QEvent::MouseMove) {
        const auto *mouse = static_cast<QMouseEvent *>(event);
        if (mouse->modifiers() == Qt::ControlModifier &&
            mouse->buttons() == Qt::NoButton) {
            updateDefinitionHover(mouse->position().toPoint());
        } else {
            clearDefinitionHover();
        }
    }
    return handled;
}

QTextCursor CodeEdit::definitionCursorAt(const QPoint &point) const {
    auto cursor = cursorForPosition(point);
    const auto caret = cursorRect(cursor);
    if (point.y() < caret.top() || point.y() > caret.bottom()) {
        return {};
    }
    if (point.x() < caret.left() && cursor.positionInBlock() > 0) {
        cursor.movePosition(QTextCursor::PreviousCharacter);
    }
    auto next = cursor;
    if (cursor.atBlockEnd() || !next.movePosition(QTextCursor::NextCharacter)) {
        return {};
    }
    const auto start = cursorRect(cursor);
    const auto end = cursorRect(next);
    if (point.x() < start.left() || point.x() > end.right()) {
        return {};
    }
    return cursor;
}

void CodeEdit::updateDefinitionHover(const QPoint &point) {
    if (!m_luauActions.isEnabled()) {
        return;
    }
    const auto cursor = definitionCursorAt(point);
    if (cursor.isNull()) {
        clearDefinitionHover();
        return;
    }
    if (cursor == m_definitionHover ||
        (!m_definitionLink.isNull() &&
         cursor.position() >= m_definitionLink.selectionStart() &&
         cursor.position() < m_definitionLink.selectionEnd())) {
        return;
    }
    clearDefinitionHover();
    m_definitionHover = cursor;
    m_definitionHoverTimer.start();
}

void CodeEdit::clearDefinitionHover() {
    if (!m_definitionHover.isNull()) {
        m_definitionHover = {};
        m_definitionHoverTimer.stop();
        Q_EMIT sigOnDefinitionHoverChanged({});
    }
    setDefinitionLink({});
}

void CodeEdit::setSemanticSelections(
    QList<QTextEdit::ExtraSelection> selections) {
    m_semanticSelections = std::move(selections);
    refreshLuauSelections();
}

void CodeEdit::setDefinitionLink(const QTextCursor &cursor) {
    if (cursor == m_definitionLink) {
        return;
    }
    m_definitionLink = cursor;
    if (cursor.isNull()) {
        viewport()->setCursor(Qt::IBeamCursor);
    } else {
        viewport()->setCursor(Qt::PointingHandCursor);
    }
    refreshLuauSelections();
}

void CodeEdit::refreshLuauSelections() {
    auto selections = m_semanticSelections;
    if (!m_definitionLink.isNull()) {
        QTextCharFormat format;
        format.setFontUnderline(true);
        selections.append({m_definitionLink, format});
    }
    setExtraSelections(selections);
}

void CodeEdit::setRenameHighlights(QList<QTextCursor> cursors) {
    m_renameHighlights = std::move(cursors);
    viewport()->update();
}

void CodeEdit::paintEvent(QPaintEvent *event) {
    WingCodeEdit::paintEvent(event);
    if (m_renameHighlights.isEmpty()) {
        return;
    }
    QPainter painter(viewport());
    painter.setPen(palette().color(QPalette::Active, QPalette::Highlight));
    for (auto cursor : std::as_const(m_renameHighlights)) {
        const auto end = cursor.selectionEnd();
        cursor.setPosition(cursor.selectionStart());
        const auto from = cursorRect(cursor);
        cursor.setPosition(end);
        const auto to = cursorRect(cursor);
        if (from.top() == to.top()) {
            painter.drawRect(from.united(to).adjusted(-1, 0, 0, -1));
        }
    }
}

QTextCursor CodeEdit::actionCursor() const {
    return m_contextActionCursor.isNull() ? textCursor()
                                          : m_contextActionCursor;
}

void CodeEdit::wheelEvent(QWheelEvent *event) {
    clearDefinitionHover();
    if (isHelpTooltipVisible()) {
        hideHelpTooltip();
    }
    WingCodeEdit::wheelEvent(event);
}
