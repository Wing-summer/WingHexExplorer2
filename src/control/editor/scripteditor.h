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

#ifndef SCRIPTEDITOR_H
#define SCRIPTEDITOR_H

#include <optional>

#include <QFileSystemWatcher>
#include <QFocusEvent>
#include <QIcon>
#include <QList>
#include <QPair>
#include <QPoint>
#include <QTimer>
#include <QUrl>
#include <QVector>

#include "Qt-Advanced-Docking-System/src/DockWidget.h"

#include "class/util/requestgeneration.h"
#include "codeedit.h"
#include "editorsaveresult.h"
#include "lspeditorinterface.h"
#include "luau/lsp/semantictokensvisitor.h"

class ScriptEditor final : public ads::CDockWidget, public LspEditorInterace {
    Q_OBJECT

public:
    enum class Mode { Script, Text };
    explicit ScriptEditor(Mode mode, QWidget *parent = nullptr);
    virtual ~ScriptEditor() override;

    CodeEdit *editor() const;
    QString fileName() const;
    bool isModified() const;
    bool isDocumentOpen() const;

    inline bool isScriptMode() const { return m_mode == Mode::Script; }

    void setMode(Mode mode);
    bool formatCode();

    static const QList<ScriptEditor *> &instances();
    static bool isAllClosed();

public:
    void scrollView(const QPoint &p);
    QPoint scrollViewValue() const;

    void setCursorPos(const QPair<qsizetype, qsizetype> &p);
    QTextCursor cursorForRange(const lsp::Range &range) const;
    QPair<qsizetype, qsizetype> cursorPosValue() const;
    bool reloadLater() const;
    void setReloadLater(bool newReloadLater);

public:
    virtual bool isStateSaveEnabled() const override;
    QIcon editorIcon() const;
    QString infoFileName() const;
    QString infoTooltip() const;
    QString infoPath() const;

public:
    virtual lsp::DocumentUri lspFileNameURL() const override;
    virtual CursorPos currentPosition() const override;
    virtual CursorPos cursorPosition(const QTextCursor &cursor) const override;
    virtual void showFunctionTip(
        const QList<WingSignatureTooltip::Signature> &sigs) override;
    virtual void clearFunctionTip() override;
    virtual void syncDocChange() override;

    virtual bool eventFilter(QObject *watched, QEvent *event) override;

protected:
    virtual void focusInEvent(QFocusEvent *event) override;

signals:
    void sigOnToggleMark(int line);
    void sigOnReloadNeeded();
    void sigOnNavigateToLocation(const QString &path, int line, int character);
    void sigOnRenameRequested(const QTextCursor &cursor);

public slots:
    void setReadOnly(bool b);
    bool openFile(const QString &filename);

    bool save(const QString &path = QString());
    EditorSaveResult saveWithResult(const QString &path = {});
    bool reload();

    void find();
    void replace();
    void gotoLine();

private:
    void processTitle();
    void configureLanguage();
    void updateTextSyntax();
    void navigateToDefinition(const QTextCursor &cursor, bool typeDefinition);
    void updateDefinitionHover(const QTextCursor &cursor);
    void closeAnalysisDocument();
    void updateFilePath(const QString &path);
    bool acceptsAnalysis(const lsp::DocumentUri &uri, quint64 revision) const;
    void updateDiagnostics(const lsp::DocumentUri &uri,
                           const QVector<lsp::Diagnostic> &diagnostics,
                           quint64 revision);
    void applyDiagnostics(const QVector<lsp::Diagnostic> &diagnostics);
    void updateSemanticTokens(const lsp::DocumentUri &uri, quint64 revision,
                              const QVector<SemanticToken> &tokens);

private:
    inline static QList<ScriptEditor *> m_instances;

    Mode m_mode;
    CodeEdit *m_editor = nullptr;
    bool m_reloadLater = false;

    bool m_hasDiagnostics = false;
    QTimer m_diagnosticTimer;
    std::optional<QVector<lsp::Diagnostic>> m_pendingDiagnostics;
    QFileSystemWatcher m_watcher;
    RequestGeneration m_navigationRequests;
    RequestGeneration m_definitionHoverRequests;
};

#endif // SCRIPTEDITOR_H
