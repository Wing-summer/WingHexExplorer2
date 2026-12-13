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

#include "scripteditor.h"

#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QSaveFile>
#include <QScopeGuard>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QStringConverter>

#include <KSyntaxHighlighting/Definition>
#include <KSyntaxHighlighting/Repository>

#include "class/file/fileutilities.h"
#include "class/file/recenthistory.h"
#include "class/settings/thememanager.h"
#include "editorlspevent.h"
#include "luau/lsp/luaulanguageserver.h"
#include "luau/luauformatter.h"
#include "luau/runtime/scriptfile.h"
#include "luau/runtime/scriptsettings.h"
#include "luaucompletion.h"
#include "luauindentation.h"
#include "utilities.h"

constexpr auto ScriptLimit = 1024 * 1024;

ScriptEditor::ScriptEditor(Mode mode, QWidget *parent)
    : ads::CDockWidget(nullptr, QString(), parent), m_mode(mode) {
    this->setFeatures(
        CDockWidget::DockWidgetFocusable | CDockWidget::DockWidgetMovable |
        CDockWidget::DockWidgetClosable | CDockWidget::DockWidgetPinnable |
        CDockWidget::CustomCloseHandling);
    this->setFocusPolicy(Qt::StrongFocus);
    this->setObjectName(QStringLiteral("ScriptEditor"));

    m_editor = new CodeEdit(this);
    // Delay only the display of diagnostics. Completion needs the latest text.
    m_diagnosticTimer.setSingleShot(true);
    m_diagnosticTimer.setInterval(300);
    connect(&m_diagnosticTimer, &QTimer::timeout, this, [this] {
        if (m_pendingDiagnostics) {
            applyDiagnostics(*m_pendingDiagnostics);
            m_pendingDiagnostics.reset();
        }
    });
    connect(m_editor, &CodeEdit::textChanged, this, [this] {
        if (isScriptMode()) {
            m_diagnosticTimer.start();
            syncDocChange();
        }
    });
    m_editor->installEventFilter(this);

    connect(m_editor, &CodeEdit::symbolMarkLineMarginClicked, this,
            &ScriptEditor::sigOnToggleMark);
    connect(m_editor, &CodeEdit::sigOnNavigationRequested, this,
            &ScriptEditor::navigateToDefinition);
    connect(m_editor, &CodeEdit::sigOnDefinitionHoverChanged, this,
            &ScriptEditor::updateDefinitionHover);
    connect(m_editor, &CodeEdit::sigOnRenameRequested, this,
            &ScriptEditor::sigOnRenameRequested);
    connect(m_editor, &CodeEdit::sigOnContentModified, this,
            &ScriptEditor::processTitle);

    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this,
            &ScriptEditor::sigOnReloadNeeded);

    this->setWidget(m_editor);

    configureLanguage();
    m_instances.append(this);
}

ScriptEditor::~ScriptEditor() {
    closeAnalysisDocument();
    m_instances.removeOne(this);
}

QString ScriptEditor::fileName() const { return m_editor->windowFilePath(); }

lsp::DocumentUri ScriptEditor::lspFileNameURL() const {
    return isScriptMode() ? QUrl::fromLocalFile(fileName()) : QUrl();
}

void ScriptEditor::configureLanguage() {
    const bool scriptMode = isScriptMode();
    m_editor->setLuauActionsEnabled(scriptMode);
    m_editor->setShowSymbolMark(scriptMode);
    if (scriptMode) {
        m_editor->setIndentationStrategy(LuauIndentation::forEditor);
        m_editor->setSyntax(
            CodeEdit::syntaxRepo().definitionForName(QStringLiteral("Luau")));
        auto *completion = new LuauCompletion(this, m_editor);
        completion->setEnabled(true);
        auto &lsp = LuauLanguageServer::instance();
        connect(&lsp, &LuauLanguageServer::sigOnDocumentAnalyzed, this,
                &ScriptEditor::updateSemanticTokens);
        connect(&lsp, &LuauLanguageServer::sigOnPublishDiagnostic, this,
                &ScriptEditor::updateDiagnostics);
        return;
    }
    if (auto *completion = m_editor->completer()) {
        auto &lsp = LuauLanguageServer::instance();
        disconnect(&lsp, &LuauLanguageServer::sigOnDocumentAnalyzed, this,
                   &ScriptEditor::updateSemanticTokens);
        disconnect(&lsp, &LuauLanguageServer::sigOnPublishDiagnostic, this,
                   &ScriptEditor::updateDiagnostics);
        m_editor->setCompleter(nullptr);
        delete completion;
        applyDiagnostics({});
        m_editor->hideHelpTooltip();
        m_editor->setSemanticSelections({});
    }
    m_editor->setIndentationStrategy({});
    updateTextSyntax();
}

void ScriptEditor::updateTextSyntax() {
    const auto path = fileName();
    const auto &syntax = CodeEdit::syntaxRepo();
    if (ScriptFiles::kind(path) == ScriptFiles::Kind::Configuration &&
        !ScriptFiles::isEditableSource(path)) {
        m_editor->setSyntax(syntax.definitionForName(QStringLiteral("JSON")));
    } else {
        m_editor->setSyntax(
            syntax.definitionForFileName(FileUtilities::fileName(path)));
    }
}

void ScriptEditor::closeAnalysisDocument() {
    m_diagnosticTimer.stop();
    m_pendingDiagnostics.reset();
    m_navigationRequests.advance();
    m_definitionHoverRequests.advance();
    m_editor->setDefinitionLink({});
    const auto uri = lspFileNameURL();
    if (!uri.isEmpty()) {
        LuauLanguageServer::instance().postCloseDocument(uri);
    }
}

void ScriptEditor::setMode(Mode mode) {
    if (m_mode == mode) {
        return;
    }
    closeAnalysisDocument();
    m_mode = mode;
    configureLanguage();
    syncDocChange();
}

void ScriptEditor::updateFilePath(const QString &path) {
    if (path == fileName()) {
        return;
    }
    closeAnalysisDocument();
    m_editor->setWindowFilePath(path);
    if (!isScriptMode()) {
        updateTextSyntax();
    }
}

void ScriptEditor::navigateToDefinition(const QTextCursor &cursor,
                                        bool typeDefinition) {
    const auto uri = lspFileNameURL();
    if (uri.isEmpty()) {
        return;
    }
    const auto position = cursorPosition(cursor);
    if (position.blockNumber < 0 || position.positionInBlock < 0) {
        return;
    }
    const lsp::Position lspPosition{uint(position.blockNumber),
                                    uint(position.positionInBlock)};
    using Navigation = QFutureWatcher<lsp::DefinitionResult>;
    auto *watcher = new Navigation(this);
    const auto request = m_navigationRequests.advance();
    const auto revision = m_editor->document()->revision();
    connect(watcher, &Navigation::finished, this,
            [this, watcher, request, revision, uri] {
                watcher->deleteLater();
                if (!m_navigationRequests.isCurrent(request) ||
                    lspFileNameURL() != uri ||
                    m_editor->document()->revision() != revision ||
                    !m_editor->hasFocus()) {
                    return;
                }
                for (const auto &location : watcher->result()) {
                    if (location.uri.isLocalFile()) {
                        Q_EMIT sigOnNavigateToLocation(
                            location.uri.toLocalFile(),
                            location.range.start.line,
                            location.range.start.character);
                        return;
                    }
                }
            });
    watcher->setFuture(LuauLanguageServer::instance().requestDefinition(
        {uri, lspPosition}, typeDefinition));
}

void ScriptEditor::updateDefinitionHover(const QTextCursor &cursor) {
    const auto request = m_definitionHoverRequests.advance();
    const auto uri = lspFileNameURL();
    if (cursor.isNull() || uri.isEmpty()) {
        return;
    }
    const auto revision = m_editor->document()->revision();
    using Watcher = QFutureWatcher<std::optional<lsp::Range>>;
    auto *watcher = new Watcher(this);
    connect(watcher, &Watcher::finished, this,
            [this, watcher, request, revision, uri] {
                watcher->deleteLater();
                if (!m_definitionHoverRequests.isCurrent(request) ||
                    lspFileNameURL() != uri ||
                    m_editor->document()->revision() != revision ||
                    !m_editor->hasFocus()) {
                    return;
                }
                if (const auto range = watcher->result()) {
                    m_editor->setDefinitionLink(cursorForRange(*range));
                }
            });
    watcher->setFuture(LuauLanguageServer::instance().requestDefinitionLink(
        {uri, {uint(cursor.blockNumber()), uint(cursor.positionInBlock())}}));
}

bool ScriptEditor::openFile(const QString &filename) {
    const QFileInfo info(filename);
    const bool textConfiguration =
        !isScriptMode() &&
        ScriptFiles::kind(filename) == ScriptFiles::Kind::Configuration;
    if ((isScriptMode() && !ScriptFiles::isEditableSource(filename)) ||
        (textConfiguration ? !info.isFile() : !Utilities::isTextFile(info))) {
        return false;
    }
    QFile file(filename);
    if (file.size() > ScriptLimit ||
        !file.open(QFile::ReadOnly | QFile::Text)) {
        return false;
    }

    const auto bytes = file.readAll();
    if (file.error() != QFile::NoError) {
        return false;
    }
    QStringDecoder decoder(QStringConverter::Utf8);
    const QString text = decoder(bytes);
    if (!isScriptMode() && (decoder.hasError() || text.contains(QChar::Null))) {
        return false;
    }
    applyDiagnostics({});
    {
        const QSignalBlocker blockChanges(m_editor);
        m_editor->setPlainText(text);
    }
    m_editor->zoomReset();
    file.close();

    const auto oldPath = fileName();
    if (!oldPath.isEmpty()) {
        m_watcher.removePath(oldPath);
    }
    updateFilePath(filename);
    m_watcher.addPath(filename);
    m_editor->document()->setModified(false);
    processTitle();
    syncDocChange();
    return true;
}

bool ScriptEditor::save(const QString &path) {
    return bool(saveWithResult(path));
}

EditorSaveResult ScriptEditor::saveWithResult(const QString &path) {
    using Status = EditorSaveResult::Status;
    if (isScriptMode() && !path.isEmpty() &&
        !ScriptFiles::isEditableSource(path)) {
        return {Status::Failed, tr("Unsupported file format.")};
    }
    const auto oldFileName = fileName();
    const auto target = path.isEmpty() ? oldFileName : path;
    auto document = m_editor->document();
    if (!path.isEmpty() || document->isModified()) {
        const auto data = m_editor->toPlainText().toUtf8();
        if (data.size() > ScriptLimit) {
            return {Status::Failed, tr("The file exceeds the size limit.")};
        }

        if (!oldFileName.isEmpty()) {
            m_watcher.removePath(oldFileName);
        }
        const auto restoreWatch = qScopeGuard([this] {
            const auto path = fileName();
            if (!path.isEmpty()) {
                m_watcher.addPath(path);
            }
        });
        QSaveFile file(target);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
            return {Status::Failed,
                    tr("Could not open the file for writing. %1")
                        .arg(file.errorString())};
        }
        if (file.write(data) != data.size()) {
            return {Status::Failed,
                    tr("Could not write the file. %1").arg(file.errorString())};
        }
        if (!file.commit()) {
            return {
                Status::Failed,
                tr("Could not commit the file. %1").arg(file.errorString())};
        }
        updateFilePath(target);
    }

    document->setModified(false);
    processTitle();
    syncDocChange();
    return {};
}

bool ScriptEditor::reload() { return openFile(fileName()); }

void ScriptEditor::find() { m_editor->showSearchReplaceBar(true, false); }

void ScriptEditor::replace() { m_editor->showSearchReplaceBar(true, true); }

void ScriptEditor::gotoLine() { m_editor->showGotoBar(true); }

void ScriptEditor::setReadOnly(bool b) {
    m_editor->setReadOnly(b);
    this->setIcon(b ? ThemeManager::instance().standardIcon(
                          ThemeManager::StandardIcon::ReadOnlyLock)
                    : QIcon());
}

void ScriptEditor::processTitle() {
    auto filename = FileUtilities::fileName(fileName());
    if (m_editor->document()->isModified()) {
        setWindowTitle(filename.prepend(QStringLiteral("* ")));
    } else {
        setWindowTitle(filename);
    }
}

void ScriptEditor::syncDocChange() {
    const auto uri = lspFileNameURL();
    if (uri.isEmpty()) {
        return;
    }
    const auto revision = nextAnalysisRevision();
    m_pendingDiagnostics.reset();
    LuauLanguageServer::instance().postDocumentAnalysis(
        uri, m_editor->toPlainText(), revision);
}

bool ScriptEditor::isStateSaveEnabled() const { return false; }

bool ScriptEditor::acceptsAnalysis(const lsp::DocumentUri &uri,
                                   quint64 revision) const {
    return isCurrentAnalysisRevision(revision) && !uri.isEmpty() &&
           uri == lspFileNameURL();
}

void ScriptEditor::updateDiagnostics(
    const lsp::DocumentUri &uri, const QVector<lsp::Diagnostic> &diagnostics,
    quint64 revision) {
    if (!acceptsAnalysis(uri, revision)) {
        return;
    }
    if (m_diagnosticTimer.isActive()) {
        m_pendingDiagnostics = diagnostics;
        return;
    }
    applyDiagnostics(diagnostics);
}

void ScriptEditor::applyDiagnostics(
    const QVector<lsp::Diagnostic> &diagnostics) {
    if (!m_hasDiagnostics && diagnostics.isEmpty()) {
        return;
    }
    m_hasDiagnostics = !diagnostics.isEmpty();
    m_editor->clearSquiggle();
    for (const auto &diagnostic : diagnostics) {
        m_editor->addSquiggle(
            EditorLspEvent::severityLevel(diagnostic.severity),
            {diagnostic.range.start.line + 1, diagnostic.range.start.character},
            {diagnostic.range.end.line + 1, diagnostic.range.end.character},
            diagnostic.message);
    }
    // This also notifies the diagnostics list when the last error is fixed.
    m_editor->highlightAllSquiggle();
}

void ScriptEditor::updateSemanticTokens(const lsp::DocumentUri &uri,
                                        quint64 revision,
                                        const QVector<SemanticToken> &tokens) {
    if (acceptsAnalysis(uri, revision)) {
        m_editor->setSemanticSelections(
            EditorLspEvent::semanticSelections(m_editor, tokens));
    }
}

LspEditorInterace::CursorPos
ScriptEditor::cursorPosition(const QTextCursor &cursor) const {
    LspEditorInterace::CursorPos pos;
    pos.blockNumber = cursor.blockNumber();
    pos.positionInBlock = cursor.positionInBlock();
    return pos;
}

LspEditorInterace::CursorPos ScriptEditor::currentPosition() const {
    auto tc = m_editor->textCursor();
    return cursorPosition(tc);
}

void ScriptEditor::showFunctionTip(
    const QList<WingSignatureTooltip::Signature> &sigs) {
    m_editor->showHelpTooltip(sigs);
}

void ScriptEditor::clearFunctionTip() { m_editor->hideHelpTooltip(); }

CodeEdit *ScriptEditor::editor() const { return m_editor; }

bool ScriptEditor::formatCode() {
    if (!isScriptMode()) {
        return false;
    }
    auto &s = ScriptSettings::instance();

    LuauFormat::FormatOptions options;
    options.indentSize = s.fmtIndentSpace();
    options.useTabs = s.fmtUseTabIndent();
    options.preserveBlockNewlineGaps = s.fmtKeepNewLineGap();
    options.quoteStyle = LuauFormat::QuoteStyle(s.fmtStrQuoteStyle());

    auto tc = m_editor->textCursor();
    const auto source = m_editor->toPlainText();
    const auto c = LuauFormat::formatWithCursor(source, tc.anchor(),
                                                tc.position(), options);
    if (!c) {
        return false;
    }

    if (c->formatted == source) {
        return true;
    }

    tc.beginEditBlock();
    tc.select(QTextCursor::Document);
    tc.insertText(c->formatted);
    tc.endEditBlock();

    tc.clearSelection();
    tc.setPosition(c->cursorAnchor);
    tc.setPosition(c->cursorPosition, QTextCursor::KeepAnchor);
    m_editor->setTextCursor(tc);

    return true;
}

bool ScriptEditor::isDocumentOpen() const {
    return !isClosed() || dockManager();
}

bool ScriptEditor::isModified() const {
    return m_editor->document()->isModified();
}

bool ScriptEditor::eventFilter(QObject *watched, QEvent *event) {
    if (watched == m_editor && isScriptMode()) {
        if (EditorLspEvent::processEvent(event, this, m_editor)) {
            return true;
        }
        if (event->type() == QEvent::FocusOut) {
            m_editor->hideHelpTooltip();
        }
    }
    return ads::CDockWidget::eventFilter(watched, event);
}

bool ScriptEditor::reloadLater() const { return m_reloadLater; }

void ScriptEditor::setReloadLater(bool newReloadLater) {
    m_reloadLater = newReloadLater;
}

const QList<ScriptEditor *> &ScriptEditor::instances() { return m_instances; }

bool ScriptEditor::isAllClosed() {
    return m_instances.isEmpty() ||
           std::all_of(
               m_instances.begin(), m_instances.end(),
               [](ScriptEditor *editor) -> bool { return editor->isClosed(); });
}

void ScriptEditor::scrollView(const QPoint &p) {
    m_editor->horizontalScrollBar()->setValue(p.x());
    m_editor->verticalScrollBar()->setValue(p.y());
}

QPoint ScriptEditor::scrollViewValue() const {
    return {m_editor->horizontalScrollBar()->value(),
            m_editor->verticalScrollBar()->value()};
}

void ScriptEditor::setCursorPos(const QPair<qsizetype, qsizetype> &p) {
    auto [line, col] = p;
    if (line < 0 || line >= m_editor->blockCount()) {
        return;
    }

    auto doc = m_editor->document();
    auto block = doc->findBlockByLineNumber(line);
    if (col < 0 || col >= block.length() - 1) {
        return;
    }

    QTextCursor cursor(block);
    cursor.movePosition(QTextCursor::NextCharacter, QTextCursor::MoveAnchor,
                        col);
    m_editor->setTextCursor(cursor);
}

QTextCursor ScriptEditor::cursorForRange(const lsp::Range &range) const {
    auto *document = m_editor->document();
    const auto start = document->findBlockByNumber(range.start.line);
    const auto end = document->findBlockByNumber(range.end.line);
    if (!start.isValid() || !end.isValid() ||
        range.start.character >= uint(start.length()) ||
        range.end.character >= uint(end.length())) {
        return {};
    }
    const auto startPosition = start.position() + range.start.character;
    const auto endPosition = end.position() + range.end.character;
    if (endPosition < startPosition) {
        return {};
    }
    QTextCursor cursor(document);
    cursor.setPosition(startPosition);
    cursor.setPosition(endPosition, QTextCursor::KeepAnchor);
    return cursor;
}

QPair<qsizetype, qsizetype> ScriptEditor::cursorPosValue() const {
    auto pos = currentPosition();
    return {pos.blockNumber, pos.positionInBlock};
}

QIcon ScriptEditor::editorIcon() const {
    return ThemeManager::instance().standardIcon(
        ThemeManager::StandardIcon::Luau);
}

QString ScriptEditor::infoFileName() const { return fileName(); }

QString ScriptEditor::infoTooltip() const {
    RecentFileManager::RecentInfo info;
    info.url = QUrl::fromLocalFile(infoPath());
    return RecentHistory::getDisplayTooltip(info, true);
}

QString ScriptEditor::infoPath() const { return fileName(); }

void ScriptEditor::focusInEvent(QFocusEvent *event) {
    m_editor->setFocus(event->reason());
    ads::CDockWidget::focusInEvent(event);
}
