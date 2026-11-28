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

#ifndef _QCONSOLEWIDGET_H_
#define _QCONSOLEWIDGET_H_

#include <QCompleter>
#include <QString>
#include <QStringList>

#include "WingCodeEdit/wingcodeedit.h"

class QConsoleWidget : public WingCodeEdit {
    Q_OBJECT

public:
    enum ConsoleMode { Input, Output };
    Q_ENUM(ConsoleMode)

    enum ConsoleChannel {
        StandardInput,
        StandardOutput,
        StandardError,
        nConsoleChannels
    };
    Q_ENUM(ConsoleChannel)

public:
    explicit QConsoleWidget(QWidget *parent = nullptr);
    virtual ~QConsoleWidget();

public:
    ConsoleMode mode() const;
    void setMode(ConsoleMode m);

    static const QStringList &history();
    static void recordHistory(const QString &command);
    static void clearHistory();

    // get the current command line
    QString getCommandLine();

    virtual void paste();

    int currentHeaderPos() const;

    int write(const QString &message); // return block ID

signals:
    // fired when user hits the return key
    void sigOnConsoleCommand(const QString &code);
    // fired when user enters a Ctrl-Q
    void sigOnAbortEvaluation();

protected:
    bool canPaste() const;
    bool canCut() const;

    virtual void handleReturnKey(Qt::KeyboardModifiers mod);
    virtual void handleTabKey(Qt::KeyboardModifiers mod);
    virtual bool handleBackspaceAtInputStart();
    virtual void prepareInputNavigation();
    void handleHistoryKey(QKeyEvent *event);

    // reimp QPlainTextEdit functions
    void keyPressEvent(QKeyEvent *e) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    // Returns true if there is a selection in edit zone
    bool isSelectionInEditZone() const;
    // Returns true if cursor is in edit zone
    bool isCursorInEditZone() const;
    // replace the command line
    void replaceCommandLine(const QString &str);

    virtual QString currentCommandLine() const;
    virtual int inputStartForBlock(const QTextBlock &block) const;
    int blockTextStart(const QTextBlock &block) const override;

protected:
    virtual void dragMoveEvent(QDragMoveEvent *e) override;
    virtual void mousePressEvent(QMouseEvent *event) override;
    virtual void insertFromMimeData(const QMimeData *source) override;

protected:
    ConsoleMode m_mode;
    int m_inpos;

private:
    void stopHistoryNavigation();
    void restoreHistoryDraft();
    static QStringList m_history;
    QStringList m_historySnapshot;
    QString m_historyDraft;
    qsizetype m_historyIndex = -1;
};

#endif
