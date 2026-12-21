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

#ifndef BINARYPATTERNEDIT_H
#define BINARYPATTERNEDIT_H
#include <QColor>
#include <QEvent>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QSyntaxHighlighter>
#include <QTextCursor>

class BinaryPatternEdit;

class BinaryPatternHighlighter final : public QSyntaxHighlighter {
public:
    explicit BinaryPatternHighlighter(BinaryPatternEdit *editor);

protected:
    void highlightBlock(const QString &text) override;

private:
    BinaryPatternEdit *m_editor;
};

class BinaryPatternEdit final : public QPlainTextEdit {
    Q_OBJECT
    Q_PROPERTY(QColor hexColor READ hexColor WRITE setHexColor)
    Q_PROPERTY(QColor wildcardColor READ wildcardColor WRITE setWildcardColor)
    Q_PROPERTY(QColor groupColor READ groupColor WRITE setGroupColor)
    Q_PROPERTY(QColor repeatColor READ repeatColor WRITE setRepeatColor)
public:
    explicit BinaryPatternEdit(QWidget *parent = nullptr);

    inline QColor hexColor() const { return m_hexColor; }

    void setHexColor(const QColor &color);

    inline QColor wildcardColor() const { return m_wildcardColor; }

    void setWildcardColor(const QColor &color);

    inline QColor groupColor() const { return m_groupColor; }

    void setGroupColor(const QColor &color);

    inline QColor repeatColor() const { return m_repeatColor; }

    void setRepeatColor(const QColor &color);
    void markError(qsizetype offset, const QColor &color);
signals:
    void sigOnInvalidPatternInput();

protected:
    void keyPressEvent(QKeyEvent *event) override;
    void insertFromMimeData(const QMimeData *source) override;
    void inputMethodEvent(QInputMethodEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    void updateColor(QColor &current, const QColor &color);
    bool allowed(const QString &text);
    void formatIncremental(int startPosition, int endPosition);
    void keyPressAndFormat(QKeyEvent *event);

    template <typename Edit>
    inline void editAndFormat(Edit &&edit) {
        auto cursor = textCursor();
        const int start = cursor.selectionStart();
        cursor.beginEditBlock();
        edit();
        const auto after = textCursor();
        formatIncremental(start, after.selectionEnd());
        cursor.endEditBlock();
    }

private:
    BinaryPatternHighlighter *m_highlighter;

    QColor m_hexColor;
    QColor m_wildcardColor;
    QColor m_groupColor;
    QColor m_repeatColor;
};
#endif // BINARYPATTERNEDIT_H
