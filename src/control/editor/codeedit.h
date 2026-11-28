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

#ifndef CODEEDIT_H
#define CODEEDIT_H

#include <QActionGroup>
#include <QTimer>

#include "control/gotolinewidget.h"
#include "wingcodeedit.h"

class SearchReplaceWidget;

class CodeEdit : public WingCodeEdit {
    Q_OBJECT

public:
    explicit CodeEdit(QWidget *parent = nullptr);

    void showSearchReplaceBar(bool show, bool replace);
    void showGotoBar(bool show);
    void setContentModified(bool b);

    void setLuauActionsEnabled(bool enabled);
    void setSemanticSelections(QList<QTextEdit::ExtraSelection> selections);
    void setDefinitionLink(const QTextCursor &cursor);
    void setRenameHighlights(QList<QTextCursor> cursors);

signals:
    void sigOnContentModified(bool b);
    void sigOnNavigationRequested(const QTextCursor &cursor,
                                  bool typeDefinition);
    void sigOnDefinitionHoverChanged(const QTextCursor &cursor);
    void sigOnRenameRequested(const QTextCursor &cursor);

protected slots:
    virtual void onCompletion(const QModelIndex &index) override;

protected:
    virtual bool event(QEvent *event) override;
    virtual bool viewportEvent(QEvent *event) override;
    virtual void resizeEvent(QResizeEvent *event) override;
    virtual void keyPressEvent(QKeyEvent *event) override;
    virtual void contextMenuEvent(QContextMenuEvent *event) override;
    virtual void mousePressEvent(QMouseEvent *event) override;
    virtual void paintEvent(QPaintEvent *event) override;
    virtual void wheelEvent(QWheelEvent *event) override;

private:
    void addEditorBasicShortcut();
    void addMoveLineShortcut();
    QTextCursor actionCursor() const;
    void updateDefinitionHover(const QPoint &point);
    void clearDefinitionHover();
    QTextCursor definitionCursorAt(const QPoint &point) const;
    void refreshLuauSelections();
    void applyEditorSetStyle();
    void toggleComment();

private:
    SearchReplaceWidget *m_searchWidget;
    GotoLineWidget *m_gotoWidget;
    QActionGroup m_luauActions;
    QTimer m_definitionHoverTimer;
    QTextCursor m_definitionHover;
    QTextCursor m_definitionLink;
    QTextCursor m_contextActionCursor;
    QList<QTextCursor> m_renameHighlights;
    QList<QTextEdit::ExtraSelection> m_semanticSelections;
};

#endif // CODEEDIT_H
