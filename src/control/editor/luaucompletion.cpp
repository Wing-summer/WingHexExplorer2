/*==============================================================================
** Copyright (C) 2026-2029 WingSummer
**
** This program is free software: you can redistribute it and/or modify it under
** the terms of the GNU Affero General Public License, version 3.
**
** This program is distributed in the hope that it will be useful, but WITHOUT
** ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
** FITNESS FOR A PARTICULAR PURPOSE. See the GNU Affero General Public License
** for more details.
**
** You should have received a copy of the GNU Affero General Public License
** along with this program. If not, see <https://www.gnu.org/licenses/>.
** =============================================================================
*/

#include "luaucompletion.h"

#include <algorithm>

#include <QAbstractItemModel>
#include <QAbstractItemView>
#include <QFocusEvent>
#include <QKeyEvent>
#include <QPointer>
#include <QScrollBar>

#include "Luau/Cancellation.h"

#include "WingCodeEdit/wingcodeedit.h"
#include "WingCodeEdit/wingcodepopup.h"

#include "luau/lsp/lsp.h"
#include "luau/lsp/luaulanguageserver.h"
#include "model/codecompletionmodel.h"

namespace {

bool isIdentifierText(QStringView text) {
    return std::all_of(text.cbegin(), text.cend(), [](QChar ch) {
        return ch.isLetterOrNumber() || ch == QLatin1Char('_');
    });
}

std::optional<qsizetype> completionScore(const lsp::CompletionItem &item,
                                         QStringView prefix) {
    const QStringView label(item.label);
    if (label.compare(prefix, Qt::CaseInsensitive) == 0) {
        return 0;
    }
    if (label.startsWith(prefix, Qt::CaseInsensitive)) {
        return 1;
    }
    if (prefix.size() < 2 || item.kind == lsp::CompletionItemKind::File ||
        item.kind == lsp::CompletionItemKind::Folder ||
        !isIdentifierText(prefix) || !isIdentifierText(label)) {
        return std::nullopt;
    }

    // Prefer candidates that match with fewer skipped characters.
    qsizetype matched = 0;
    for (qsizetype i = 0; i < label.size(); ++i) {
        if (label[i].toCaseFolded() == prefix[matched].toCaseFolded() &&
            ++matched == prefix.size()) {
            return 3 + i - matched;
        }
    }
    return std::nullopt;
}

} // namespace

LuauCompletion::LuauCompletion(LspEditorInterace *inter, WingCodeEdit *editor)
    : WingCompleter(editor), m_signatureTimer(new ResettableTimer(this)),
      m_inter(inter), m_editor(editor) {
    Q_ASSERT(inter);
    Q_ASSERT(editor);

    setTriggerList({".", "(", ",", ":", "@", "\"", "'", "/"});
    setTriggerAmount(3);
    setCompletionMode(QCompleter::UnfilteredPopupCompletion);

    connect(this,
            QOverload<const QModelIndex &>::of(&LuauCompletion::activated),
            this, &LuauCompletion::onActivatedCodeComplete);
    editor->installEventFilter(this);
    popup()->installEventFilter(this);
    connect(m_signatureTimer, &ResettableTimer::sigOnTimeout, this,
            &LuauCompletion::onSignatureHelpUpdate);
    connect(editor, &QPlainTextEdit::textChanged, this, [this] {
        cancelCompletion();
        popup()->hide();
        onSignatureHelpRefreshRequested();
    });
    connect(editor, &QPlainTextEdit::cursorPositionChanged, this,
            &LuauCompletion::onSignatureHelpRefreshRequested);
}

LuauCompletion::~LuauCompletion() { cancelCompletion(); }

void LuauCompletion::cancelCompletion() {
    m_completionRequests.advance();
    if (m_completionToken) {
        m_completionToken->cancel();
        m_completionToken.reset();
    }
}

void LuauCompletion::clearFunctionTip() {
    m_signatureTimer->stop();
    m_signatureRequests.advance();
    m_inter->clearFunctionTip();
}

QString LuauCompletion::wordSeperators() const {
    return QStringLiteral("~!$%^&*()+{}|<>?,:;[]\\-=\"'/@.");
}

bool LuauCompletion::processTrigger(const QString &trigger,
                                    const QString &content) {
    cancelCompletion();
    const auto request = m_completionRequests.current();
    const auto lspURL = m_inter->lspFileNameURL();
    if (lspURL.isEmpty() || (trigger.isEmpty() && content.isEmpty())) {
        popup()->hide();
        return false;
    }

    const auto cursor = m_inter->currentPosition();
    if (cursor.blockNumber < 0 || cursor.positionInBlock < 0) {
        return false;
    }

    const auto separators = wordSeperators();
    auto split = std::find_if(
        content.crbegin(), content.crend(),
        [separators](const QChar &ch) { return separators.contains(ch); });
    const auto prefixStart = std::distance(split, content.crend());
    const auto prefix = content.sliced(prefixStart);

    popup()->hide();
    clearFunctionTip();

    lsp::CompletionParams params{
        lspURL, {uint(cursor.blockNumber), uint(cursor.positionInBlock)}};
    // Prefix characters still belong to the member access that opened
    // completion, even when they arrive before the first reply.
    auto memberTrigger = trigger;
    if (memberTrigger.isEmpty() && prefixStart > 0) {
        const auto separator = content.at(prefixStart - 1);
        if (separator == QLatin1Char(':') || separator == QLatin1Char('.')) {
            memberTrigger = separator;
        }
    }
    if (!memberTrigger.isEmpty()) {
        params.context = lsp::CompletionParams::Context{
            lsp::CompletionTriggerKind::TriggerCharacter, memberTrigger};
    }

    const auto revision = m_editor->document()->revision();
    m_inter->syncDocChange();
    m_completionToken = std::make_shared<Luau::FrontendCancellationToken>();
    LuauLanguageServer::instance()
        .requestCompletion(params, m_completionToken)
        .then(this, [this, request, revision, lspURL, cursor,
                     prefix = trigger.isEmpty() ? prefix : QString()](
                        const QVector<lsp::CompletionItem> &results) {
            if (!m_completionRequests.isCurrent(request)) {
                return;
            }
            m_completionToken.reset();
            const auto current = m_inter->currentPosition();
            if (!enabled() || !m_editor->hasFocus() || m_editor->isReadOnly() ||
                revision != m_editor->document()->revision() ||
                lspURL != m_inter->lspFileNameURL() ||
                cursor.blockNumber != current.blockNumber ||
                cursor.positionInBlock != current.positionInBlock) {
                return;
            }
            if (results.isEmpty()) {
                onSignatureHelpRefreshRequested();
                return;
            }

            struct RankedItem {
                const lsp::CompletionItem *item;
                qsizetype score;
            };
            QList<RankedItem> matches;
            matches.reserve(results.size());
            const auto *document = m_editor->document();
            const auto isEditable = [this,
                                     document](const lsp::TextEdit &edit) {
                const auto start =
                    m_inter->completionEditPosition(document, edit.range.start);
                return start >= 0 && m_inter->completionEditPosition(
                                         document, edit.range.end) >= start;
            };
            for (const auto &item : results) {
                const auto score = completionScore(item, prefix);
                if (score && (!item.textEdit || isEditable(*item.textEdit)) &&
                    std::all_of(item.additionalTextEdits.cbegin(),
                                item.additionalTextEdits.cend(), isEditable)) {
                    matches.append({&item, *score});
                }
            }
            if (matches.isEmpty()) {
                onSignatureHelpRefreshRequested();
                return;
            }
            std::stable_sort(matches.begin(), matches.end(),
                             [](const auto &left, const auto &right) {
                                 return left.score < right.score;
                             });
            QList<CodeInfoTip> items;
            items.reserve(matches.size());
            for (const auto &match : std::as_const(matches)) {
                items.append(CodeInfoTip(*match.item));
            }
            QPointer<QAbstractItemModel> oldModel = model();
            setModel(new CodeCompletionModel(items, this));
            if (oldModel && oldModel->parent() == this) {
                oldModel->deleteLater();
            }
            setCompletionPrefix(prefix);
            auto *view = static_cast<WingCodePopup *>(popup());
            const auto first = completionModel()->index(0, 0);
            if (!first.isValid()) {
                onSignatureHelpRefreshRequested();
                return;
            }
            auto rect = m_editor->cursorRect();
            rect.setWidth(view->sizeHintForColumn(0) +
                          view->verticalScrollBar()->sizeHint().width());
            complete(rect);
            view->setCurrentIndex(first);
            view->showTooltip(first);
        });
    return false;
}

bool LuauCompletion::eventFilter(QObject *watched, QEvent *event) {
    if (watched == popup()) {
        if (event->type() == QEvent::Show) {
            clearFunctionTip();
        } else if (event->type() == QEvent::Hide && !m_signatureHelpDismissed) {
            // Restore help after focus and completion edits have settled.
            m_signatureTimer->reset(1);
        }
        if (event->type() == QEvent::KeyPress &&
            static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape) {
            cancelCompletion();
        }
        if (event->type() != QEvent::KeyPress ||
            static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape) {
            return WingCompleter::eventFilter(watched, event);
        }
    }

    if (event->type() == QEvent::KeyPress) {
        const auto *keyEvent = static_cast<QKeyEvent *>(event);
        if (keyEvent->key() == Qt::Key_Escape) {
            const bool dismissingHelp =
                !popup()->isVisible() && (m_editor->isHelpTooltipVisible() ||
                                          m_signatureTimer->isActive());
            cancelCompletion();
            m_signatureHelpDismissed = true;
            clearFunctionTip();
            if (dismissingHelp) {
                return true;
            }
        } else {
            const auto text = keyEvent->text();
            if (text == QLatin1String("(") || text == QLatin1String(",") ||
                text == QLatin1String(")")) {
                m_signatureHelpDismissed = false;
                // Query after the editor has applied the key, including any
                // auto-inserted closing parenthesis.
                m_signatureTimer->reset(1);
            } else {
                switch (keyEvent->key()) {
                case Qt::Key_Left:
                case Qt::Key_Right:
                case Qt::Key_Up:
                case Qt::Key_Down:
                case Qt::Key_Home:
                case Qt::Key_End:
                case Qt::Key_PageUp:
                case Qt::Key_PageDown:
                    m_signatureHelpDismissed = false;
                    break;
                default:
                    break;
                }
            }
        }
    } else if (event->type() == QEvent::MouseButtonRelease ||
               event->type() == QEvent::FocusIn) {
        m_signatureHelpDismissed = false;
        onSignatureHelpRefreshRequested();
    } else if ((event->type() == QEvent::FocusOut &&
                static_cast<QFocusEvent *>(event)->reason() !=
                    Qt::PopupFocusReason) ||
               event->type() == QEvent::Hide ||
               event->type() == QEvent::Wheel) {
        cancelCompletion();
        clearFunctionTip();
    }
    return WingCompleter::eventFilter(watched, event);
}

bool LuauCompletion::canShowSignatureHelp() const {
    return enabled() && !m_editor->isReadOnly() && m_editor->hasFocus() &&
           !popup()->isVisible() && !m_completionToken;
}

void LuauCompletion::onSignatureHelpRefreshRequested() {
    if (!canShowSignatureHelp()) {
        clearFunctionTip();
        return;
    }
    // Coalesce text/cursor changes without postponing updates indefinitely
    // during continuous typing. A failed query does not disable later ones.
    if (!m_signatureHelpDismissed && !m_signatureTimer->isActive()) {
        m_signatureTimer->reset(80);
    }
}

void LuauCompletion::onSignatureHelpUpdate() {
    if (m_signatureHelpDismissed || !canShowSignatureHelp()) {
        clearFunctionTip();
        return;
    }
    const auto uri = m_inter->lspFileNameURL();
    const auto position = m_inter->currentPosition();
    if (uri.isEmpty() || position.blockNumber < 0 ||
        position.positionInBlock < 0) {
        clearFunctionTip();
        return;
    }

    const auto revision = m_editor->document()->revision();
    const auto request = m_signatureRequests.advance();
    const lsp::SignatureHelpParams params{
        uri, {uint(position.blockNumber), uint(position.positionInBlock)}};
    LuauLanguageServer::instance().requestSignatureHelp(params).then(
        this, [this, request, revision, uri,
               position](const std::optional<lsp::SignatureHelp> &help) {
            if (!m_signatureRequests.isCurrent(request) ||
                m_signatureHelpDismissed || !canShowSignatureHelp() ||
                uri != m_inter->lspFileNameURL() ||
                revision != m_editor->document()->revision()) {
                return;
            }
            const auto current = m_inter->currentPosition();
            if (current.blockNumber != position.blockNumber ||
                current.positionInBlock != position.positionInBlock) {
                return;
            }
            if (!help || help->signatures.empty()) {
                m_inter->clearFunctionTip();
                return;
            }

            QList<WingSignatureTooltip::Signature> signatures;
            for (const auto &signature : help->signatures) {
                WingSignatureTooltip::Signature item;
                item.label = signature.label;
                item.doc = signature.documentation.value;
                signatures.append(std::move(item));
            }
            m_inter->showFunctionTip(signatures);
        });
}

void LuauCompletion::onActivatedCodeComplete(const QModelIndex &index) {
    Q_UNUSED(index);
    m_signatureHelpDismissed = false;
    // Activation can be delivered before the completion edit is inserted.
    m_signatureTimer->reset(1);
}
