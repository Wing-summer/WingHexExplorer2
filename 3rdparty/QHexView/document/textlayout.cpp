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

#include "textlayout.h"

#include <algorithm>

#include <QChar>

#include "qhexmetadata.h"

namespace {
using Encoding = TextCodec::Encoding;

bool wide(char32_t c) {
    return (c >= 0x1100 && c <= 0x115f) || (c >= 0x2e80 && c <= 0xa4cf) ||
           (c >= 0xac00 && c <= 0xd7a3) || (c >= 0xf900 && c <= 0xfaff) ||
           (c >= 0xfe10 && c <= 0xfe19) || (c >= 0xfe30 && c <= 0xfe6f) ||
           (c >= 0xff01 && c <= 0xff60) || (c >= 0xffe0 && c <= 0xffe6) ||
           (c >= 0x1f300 && c <= 0x1faff) || (c >= 0x20000 && c <= 0x3fffd);
}

QString display(char32_t c) {
    if (c < 32) {
        return QString(QChar(ushort(0x2400 + c)));
    }
    if (c == 127) {
        return QString(QChar(0x2421));
    }
    if (c >= 0x80 && c <= 0x9f) {
        return QString(QChar(ushort(c)));
    }
    if (!QChar::isPrint(c) || c == 0x2028 || c == 0x2029) {
        return QStringLiteral("\\u") +
               QString::number(c, 16).toUpper().rightJustified(
                   4, QLatin1Char('0'));
    }
    return QString::fromUcs4(&c, 1);
}

bool splitMetadata(QHexDocument *doc, qsizetype offset, int length) {
    const auto *meta = doc->metadata();
    if (length < 2 || meta->size() == 0) {
        return false;
    }
    const auto first = meta->getIndex(offset);
    for (int i = 1; i < length; ++i) {
        const auto other = meta->getIndex(offset + i);
        if (other == first) {
            continue;
        }
        const QHexMetadataItem empty;
        const auto &a = first < 0 ? empty : meta->at(first);
        const auto &b = other < 0 ? empty : meta->at(other);
        if ((doc->metafgVisible() && a.foreground != b.foreground) ||
            (doc->metabgVisible() && a.background != b.background) ||
            (doc->metaCommentVisible() &&
             a.comment.isEmpty() != b.comment.isEmpty())) {
            return true;
        }
    }
    return false;
}
} // namespace

const QVector<TextLayout::Row> &TextLayout::rows() const { return m_rows; }

qsizetype TextLayout::Row::end() const {
    if (cells.isEmpty()) {
        return offset;
    }
    const auto &last = cells.last();
    return last.offset + (last.newline ? 0 : last.length);
}

qsizetype TextLayout::Row::hit(int column) const {
    for (const auto &cell : cells) {
        if (column < cell.column + cell.columns) {
            return cell.offset;
        }
    }
    return end();
}

int TextLayout::rowAt(qsizetype offset) const {
    if (m_rows.isEmpty() || offset < m_rows.first().offset || offset > m_end) {
        return -1;
    }
    const auto it = std::upper_bound(
        m_rows.cbegin(), m_rows.cend(), offset,
        [](qsizetype pos, const Row &row) { return pos < row.offset; });
    return int(it - m_rows.cbegin()) - 1;
}

TextLayout::ColumnSpan TextLayout::Row::spanAt(qsizetype position) const {
    for (const auto &cell : cells) {
        if (position < cell.offset + cell.length) {
            return {cell.column, cell.columns};
        }
    }
    // The insertion position after the last character occupies one column.
    if (cells.isEmpty()) {
        return {0, 1};
    }
    const auto &last = cells.last();
    return {last.column + last.columns, 1};
}

// Include both sides of a UTF-32 CRLF, the longest editing unit.
qsizetype TextLayout::boundary(QHexDocument *doc, Encoding encoding,
                               qsizetype offset, bool after) {
    Q_ASSERT(doc);
    TextCodec codec(encoding);
    offset = qBound(qsizetype(0), offset, doc->length());
    if (!offset || offset == doc->length()) {
        return offset;
    }
    const auto start = qMax<qsizetype>(0, offset - 7);
    const auto data = doc->read(start, offset - start + 8);
    for (qsizetype i = 0; i < data.size() && start + i < offset;) {
        auto c = codec.decodeUnit(data, i, start + i);
        if (start + i + c.length > offset) {
            return after ? start + i + c.length : start + i;
        }
        i += c.length;
    }
    return offset;
}

QString TextLayout::newlineNear(QHexDocument *doc, Encoding encoding,
                                qsizetype offset) {
    Q_ASSERT(doc);
    TextCodec codec(encoding);
    constexpr int radius = 4096;
    const auto start = qMax<qsizetype>(0, offset - radius);
    const auto bytes = doc->read(start, 2 * radius + 4);
    QString result = QStringLiteral("\n");
    qsizetype best = radius + 1;
    for (qsizetype i = 0; i < bytes.size();) {
        const auto c = codec.decode(bytes, i, start + i);
        const auto distance = qAbs(start + i - offset);
        i += c.length;
        if (c.value != '\r' && c.value != '\n') {
            continue;
        }
        const bool pair = c.value == '\r' && i < bytes.size() &&
                          codec.decode(bytes, i, start + i).value == '\n';
        if (distance < best) {
            best = distance;
            result =
                pair ? QStringLiteral("\r\n") : QString(QChar(ushort(c.value)));
        }
        if (pair) {
            i += c.length;
        }
    }
    return result;
}

void TextLayout::build(QHexDocument *doc, Encoding encoding, qsizetype target,
                       int columns, int rows) {
    Q_ASSERT(doc);
    TextCodec codec(encoding);
    Q_ASSERT(columns > 0 && rows > 0);
    // Reuse a known wrap boundary when extending an existing window.
    const int previous = rowAt(target);
    const auto anchor =
        previous > 0 ? m_rows.at(qMax(0, previous - rows)).offset : -1;
    m_rows.clear();
    const auto length = doc->length();
    target = qBound(qsizetype(0), target, length);
    const qsizetype budget = qsizetype(columns) * rows * 4;
    const auto start =
        anchor > 0 && anchor < target
            ? anchor
            : boundary(doc, encoding, qMax<qsizetype>(0, target - budget),
                       false);
    // One page of lookbehind and two pages ahead, including CRLF lookahead.
    const auto bytes = doc->read(start, target - start + budget * 2 + 16);
    m_rows.append(Row{start, start != 0, {}});
    int col = 0;
    qsizetype i = 0;
    int targetRow = -1;
    while (i < bytes.size()) {
        const auto pos = start + i;
        auto c = codec.decode(bytes, i, pos);
        const bool newline = c.value == '\r' || c.value == '\n';
        const bool control =
            c.valid && QChar::category(c.value) == QChar::Other_Control;
        auto text = c.valid ? display(c.value)
                            : QString::number(uchar(bytes.at(i)), 16)
                                  .toUpper()
                                  .rightJustified(2, QLatin1Char('0'));
        if (c.value == '\r' && i + c.length < bytes.size()) {
            const auto next = codec.decode(bytes, i + c.length, pos + c.length);
            if (next.value == '\n') {
                c.length += next.length;
                text += QChar(0x240a);
            }
        }
        const bool split = !newline && splitMetadata(doc, pos, c.length);
        int width = 1;
        auto marker = Marker::None;
        if (split) {
            width = c.length;
        } else if (!c.valid) {
            marker = Marker::InvalidByte;
            width = 2;
        } else if (control) {
            marker = Marker::Control;
            // Each control label spans two columns, including both halves of
            // CRLF.
            width = 2 * int(text.size());
        } else if (text.startsWith(QLatin1Char('\\'))) {
            width = int(text.size());
        } else if (wide(c.value)) {
            width = 2;
        }
        if (col && col + width > columns) {
            m_rows.append(Row{pos, true, {}});
            col = 0;
        }
        if (targetRow < 0 && pos + c.length > target) {
            targetRow = int(m_rows.size()) - 1;
        }
        if (targetRow >= 0 && m_rows.size() > targetRow + rows * 2) {
            break;
        }
        if (targetRow < 0 && m_rows.size() > rows * 2) {
            m_rows.remove(0, rows);
        }
        m_rows.last().cells.append(
            Cell{pos, c.length, col, width, text, split, newline, marker});
        col += width;
        i += c.length;
        if (newline) {
            m_rows.append(Row{start + i, false, {}});
            col = 0;
        }
    }
    m_end = start + i;
    if (m_end == length && col >= columns) {
        m_rows.append(Row{length, true, {}});
    }
}
