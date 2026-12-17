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

#ifndef TEXTLAYOUT_H
#define TEXTLAYOUT_H
#include <QString>
#include <QVector>

#include "textcodec.h"

class TextLayout {
public:
    enum class Marker { None, Control, InvalidByte };

    struct Cell {
        qsizetype offset;
        int length;
        int column;
        int columns;
        QString text;
        bool split = false;
        bool newline = false;
        Marker marker = Marker::None;
    };

    struct ColumnSpan {
        int column;
        int columns;
    };

    struct Row {
        qsizetype offset;
        bool continuation;
        QVector<Cell> cells;
        qsizetype hit(int column) const;
        ColumnSpan spanAt(qsizetype position) const;
        qsizetype end() const;
    };

public:
    void build(QHexDocument *doc, TextCodec::Encoding encoding,
               qsizetype target, int columns, int rows);
    int rowAt(qsizetype offset) const;

    const QVector<Row> &rows() const;

public:
    static qsizetype boundary(QHexDocument *doc, TextCodec::Encoding encoding,
                              qsizetype offset, bool after);
    static QString newlineNear(QHexDocument *doc, TextCodec::Encoding encoding,
                               qsizetype offset);

private:
    QVector<Row> m_rows;
    qsizetype m_end = 0;
};
#endif // TEXTLAYOUT_H
