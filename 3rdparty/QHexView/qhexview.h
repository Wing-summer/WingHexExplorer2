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
**
** The original License is MIT from Dax89/QHexView. I have modified a lot so I
** decide to change the Open Source License. You can use the original library
** under MIT. Thanks for Dax89's efforts.
** =============================================================================
*/

#ifndef QHEXVIEW_H
#define QHEXVIEW_H

#define QHEXVIEW_VERSION 3.1

#include <QAbstractScrollArea>
#include <QInputMethodEvent>
#include <QTimer>
#include <QVariant>

#include "document/qhexdocument.h"
#include "document/qhexrenderer.h"

class QHexView : public QAbstractScrollArea {
    Q_OBJECT

    Q_PROPERTY(QColor headerColor READ headerColor WRITE setHeaderColor NOTIFY
                   sigOnHeaderColorChanged FINAL)
    Q_PROPERTY(QColor addressColor READ addressColor WRITE setAddressColor
                   NOTIFY sigOnAddressColorChanged FINAL)
    Q_PROPERTY(QColor bytesBackground READ bytesBackground WRITE
                   setBytesBackground NOTIFY sigOnBytesBackgroundChanged FINAL)
    Q_PROPERTY(QColor bytesAlterBackground READ bytesAlterBackground WRITE
                   setBytesAlterBackground NOTIFY
                       sigOnBytesAlterBackgroundChanged FINAL)
    Q_PROPERTY(QColor bytesColor READ bytesColor WRITE setBytesColor NOTIFY
                   sigOnBytesColorChanged FINAL)
    Q_PROPERTY(QColor selectionColor READ selectionColor WRITE setSelectionColor
                   NOTIFY sigOnSelectionColorChanged FINAL)
    Q_PROPERTY(
        QColor selBackgroundColor READ selBackgroundColor WRITE
            setSelBackgroundColor NOTIFY sigOnSelBackgroundColorChanged FINAL)
    Q_PROPERTY(QColor borderColor READ borderColor WRITE setBorderColor NOTIFY
                   sigOnBorderColorChanged FINAL)
    Q_PROPERTY(qreal scaleRate READ scaleRate WRITE setScaleRate NOTIFY
                   sigOnScaleRateChanged FINAL)

public:
    explicit QHexView(QWidget *parent = nullptr);
    virtual ~QHexView();

public:
    enum class ViewMode { Hex, Text };
    ViewMode viewMode() const;
    void setViewMode(ViewMode mode);
    QVariant inputMethodQuery(Qt::InputMethodQuery query) const override;

public:
    QSharedPointer<QHexDocument> document();
    QHexRenderer *renderer();
    bool setRenderer(QHexRenderer *renderer);

    bool lockKeepSize() const;

    bool isReadOnly();
    void setReadOnly(bool readOnly);
    bool viewReadOnly() const;
    bool isKeepSize();
    bool isLocked();
    qsizetype documentLines();
    qsizetype documentBytes();
    qsizetype currentRow();
    qsizetype currentColumn();
    qsizetype currentOffset();
    qsizetype currentSelectionLength();

    qsizetype selectionCount();
    bool hasSelection();

    bool asciiVisible();
    bool addressVisible();
    bool headerVisible();

    quintptr addressBase();

    bool isSaved();
    static QFont getHexeditorFont();
    void getStatus();

    QColor headerColor() const;
    QColor addressColor() const;
    QColor bytesBackground() const;
    QColor bytesAlterBackground() const;
    QColor bytesColor() const;
    QColor selectionColor() const;
    QColor selBackgroundColor() const;
    QColor borderColor() const;

    qreal fontSize() const;
    qreal scaleRate() const;

    bool atEnd() const;

    QByteArray selectedBytes(qsizetype index) const;
    QByteArray previewSelectedBytes() const;
    QByteArrayList selectedBytes() const;

    qsizetype copyLimit() const;
    QHexCursor *cursor() const;
    bool cursorSync() const;

public slots:
    // modified by wingsummer
    void setDocument(const QSharedPointer<QHexDocument> &document,
                     QHexCursor *cursor = nullptr);
    void resetDocument();
    // Capitalized editing methods record undo commands; lowercase methods
    // modify the document directly.
    bool RemoveSelection(int nibbleindex = 1);
    bool removeSelection();

    bool setLockedFile(bool b);
    bool setKeepSize(bool b);
    void setLockKeepSize(bool b);
    void setAddressBase(quintptr base);

    void setHeaderColor(const QColor &newHeaderColor);
    void setAddressColor(const QColor &newAddressColor);
    void setBytesBackground(const QColor &newBytesBackground);
    void setBytesAlterBackground(const QColor &newBytesAlterBackground);
    void setBytesColor(const QColor &newBytesColor);
    void setSelectionColor(const QColor &newSelectionColor);
    void setSelBackgroundColor(const QColor &newSelBackgroundColor);
    void setBorderColor(const QColor &newBorderColor);

    void setFontSize(qreal size);
    void setScaleRate(qreal rate);
    qsizetype findNext(qsizetype begin, const QByteArray &ba);
    qsizetype findPrevious(qsizetype begin, const QByteArray &ba);

    void setAsciiVisible(bool b);
    void setAddressVisible(bool b);
    void setHeaderVisible(bool b);

    bool cut(bool hex);
    bool copy(bool hex = false);
    bool paste(bool hex = false);

    bool Cut(bool hex = false, int nibbleindex = 0);
    bool Paste(bool hex = false, int nibbleindex = 0);
    void Replace(qsizetype offset, uchar b, int nibbleindex);
    void Replace(qsizetype offset, const QByteArray &data, int nibbleindex = 0);

    void setCopyLimit(qsizetype newCopylimit);
    void setCursorSync(bool newCursorSync);

    void ensureCurrentLineVisible();
    void toggleArea();

private:
    void connectDocumentSignals();
    void connectCursorSignals();
    void onDocumentLineWidthChanged();
    void onCursorSelectionChanged();
    void onCursorInsertionModeChanged();
    void updateViewport();
    void onDocumentContentsChanged();
    void refresh();
    static QByteArray clipboardBytes(bool hex);

    void adjustLineVisible(qsizetype line);

signals:
    void sigOnViewModeChanged(QHexView::ViewMode mode);
    void sigOnCursorLocationChanged();
    void sigOnCursorSelectionChanged();
    void sigOnCanUndoChanged(bool canUndo);
    void sigOnCanRedoChanged(bool canRedo);
    void sigOnDocumentSaved(bool saved);
    void sigOnDocumentLockedFile(bool locked);
    void sigOnDocumentKeepSize(bool keep);
    void sigOnEditableAreaClicked(QHexRenderer::Areas area);
    void sigOnInsertionModeChanged();

    void sigOnScaleRateChanged();
    void sigOnCopyLimitRaised();
    void sigOnDocumentContentsChanged();

    /*=============================*/

    void sigOnHeaderColorChanged();
    void sigOnAddressColorChanged();
    void sigOnBytesBackgroundChanged();
    void sigOnBytesAlterBackgroundChanged();
    void sigOnBytesColorChanged();
    void sigOnSelectionColorChanged();
    void sigOnSelBackgroundColorChanged();
    void sigOnBorderColorChanged();
    void sigOnInputTextHitLimit();

    void sigOnHeaderAreaClicked(QHexRenderer::Areas area);
    void sigOnPaintCustomEvent(int xOffset, qsizetype firstVisible,
                               qsizetype begin, qsizetype end);

protected:
    void inputMethodEvent(QInputMethodEvent *event) override;
    virtual bool event(QEvent *e) override;
    virtual void keyPressEvent(QKeyEvent *e) override;
    virtual void keyReleaseEvent(QKeyEvent *e) override;
    virtual void mousePressEvent(QMouseEvent *e) override;
    virtual void mouseMoveEvent(QMouseEvent *e) override;
    virtual void mouseReleaseEvent(QMouseEvent *e) override;
    virtual void mouseDoubleClickEvent(QMouseEvent *e) override;
    virtual void focusInEvent(QFocusEvent *e) override;
    virtual void focusOutEvent(QFocusEvent *e) override;
    virtual void wheelEvent(QWheelEvent *e) override;
    virtual void resizeEvent(QResizeEvent *e) override;
    virtual void paintEvent(QPaintEvent *e) override;

private slots:
    void renderCurrentLine();
    void processPosChanged();
    void blinkCursor();

private:
    void moveNext(QHexCursor::SelectionModes modes);
    void movePrevious(QHexCursor::SelectionModes modes);

    QHexCursor::SelectionModes getSelectionMode() const;
    static QHexCursor::SelectionModes
    getSelectionMode(Qt::KeyboardModifiers mods);

    static bool isInSelection(QHexCursor::SelectionModes modes);

private:
    bool processMove(QHexCursor *cur, QKeyEvent *e);
    bool processTextInput(QHexCursor *cur, QKeyEvent *e);
    bool processAction(QHexCursor *cur, QKeyEvent *e);
    void adjustScrollBars();
    void renderLine(qsizetype line);
    qsizetype firstVisibleLine() const;
    qsizetype lastVisibleLine() const;
    qsizetype visibleLines() const;
    bool isLineVisible(qsizetype line) const;

    uchar hexChar2Value(const QChar &ch);
    int documentSizeFactor() const;
    QPoint absolutePosition(const QPoint &pos) const;

private:
    bool textInputActive() const;
    bool inputMethodEnabled() const;
    void updateInputMethod();
    void updateTextScroll(qsizetype offset, bool invalidate = false);
    void scrollText(int value);
    void scrollTextRows(int delta);
    void moveTextCursor(qsizetype offset, bool select);
    bool processTextKey(QKeyEvent *event);
    void paintPreedit(QPainter *painter);
    bool commitBytes(const QByteArray &bytes, TextCodec::Encoding encoding);
    bool commitText(const QString &text);
    bool editText(qsizetype start, qsizetype end, const QByteArray &bytes);
    TextCodec::Encoding textEncoding() const;

private:
    ViewMode m_viewMode = ViewMode::Hex;
    qsizetype m_textAnchor = -1;
    QString m_preedit;
    bool m_resettingInputMethod = false;

    bool m_viewReadOnly = false;
    QSharedPointer<QHexDocument> m_document;
    QHexCursor *m_cursor = nullptr;
    QHexRenderer *m_renderer;
    QTimer *m_blinktimer;

    qreal m_fontSize;
    qreal m_scaleRate = 1.0;

    qsizetype m_copylimit = 1; // MB
};

#endif // QHEXVIEW_H
