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

#include "textcodec.h"

#include <QByteArrayView>
#include <QChar>
#include <QSysInfo>
#include <QtEndian>

TextCodec::TextCodec(Encoding encoding)
    : m_encoding(encoding),
      m_decoder(encoding, QStringConverter::Flag::Stateless |
                              QStringConverter::Flag::ConvertInitialBom) {}

TextCodec::Encoding TextCodec::resolve(QHexDocument *document,
                                       Encoding encoding) {
    Q_ASSERT(document);
    if (encoding != Encoding::Utf16 && encoding != Encoding::Utf32) {
        return encoding;
    }
    const bool shortUnit = encoding == Encoding::Utf16;
    const int size = shortUnit ? 2 : 4;
    auto bytes = document->read(0, size);
    bool little = QSysInfo::ByteOrder == QSysInfo::LittleEndian;
    if (bytes.size() == size) {
        auto marker = shortUnit ? qFromLittleEndian<quint16>(bytes.constData())
                                : qFromLittleEndian<quint32>(bytes.constData());
        if (marker == 0xfeff) {
            little = true;
        } else if (marker == (shortUnit ? 0xfffeu : 0xfffe0000u)) {
            little = false;
        }
    }
    if (shortUnit) {
        return little ? Encoding::Utf16LE : Encoding::Utf16BE;
    }
    return little ? Encoding::Utf32LE : Encoding::Utf32BE;
}

// Determine the byte span before conversion. A failed candidate consumes only
// one byte in Text mode so that each undecodable byte remains addressable.
int TextCodec::candidateLength(const char *bytes, qsizetype remaining,
                               qsizetype offset) const {
    const auto first = uchar(*bytes);
    switch (m_encoding) {
    case Encoding::Utf8:
        if (first < 0x80) {
            return 1;
        }
        if (first < 0xc2 || first > 0xf4) {
            return 0;
        }
        return first < 0xe0 ? 2 : first < 0xf0 ? 3 : 4;
    case Encoding::Utf16LE:
    case Encoding::Utf16BE: {
        if (offset % 2 || remaining < 2) {
            return 0;
        }
        const auto unit = m_encoding == Encoding::Utf16LE
                              ? qFromLittleEndian<quint16>(bytes)
                              : qFromBigEndian<quint16>(bytes);
        return QChar::isHighSurrogate(unit) ? 4 : 2;
    }
    case Encoding::Utf32LE:
    case Encoding::Utf32BE: {
        if (offset % 4 || remaining < 4) {
            return 0;
        }
        // Qt can replace an out-of-range scalar without reporting an error.
        const auto value = m_encoding == Encoding::Utf32LE
                               ? qFromLittleEndian<quint32>(bytes)
                               : qFromBigEndian<quint32>(bytes);
        return value <= 0x10ffff ? 4 : 0;
    }
    default:
        // The Latin1 setting represents the editor's ASCII view.
        return first < 0x80 ? 1 : 0;
    }
}

TextCodec::Character TextCodec::decode(const QByteArray &data, qsizetype index,
                                       qsizetype offset) {
    if (index < 0 || index >= data.size()) {
        return {};
    }
    const auto bytes = data.constData() + index;
    const auto remaining = data.size() - index;
    const int length = candidateLength(bytes, remaining, offset);
    if (!length || length > remaining) {
        return {};
    }
    // One UTF-8 candidate may yield up to four UTF-16 units on error.
    QChar units[8];
    const auto end =
        m_decoder.appendToBuffer(units, QByteArrayView(bytes, length));
    if (m_decoder.hasError()) {
        m_decoder.resetState();
        return {};
    }
    if (end == units + 1 && !units[0].isSurrogate()) {
        return {units[0].unicode(), length, true};
    }
    if (end == units + 2 && units[0].isHighSurrogate() &&
        units[1].isLowSurrogate()) {
        return {QChar::surrogateToUcs4(units[0], units[1]), length, true};
    }
    return {};
}

// CRLF occupies one editing position even when its two scalars straddle a read.
TextCodec::Character TextCodec::decodeUnit(const QByteArray &data,
                                           qsizetype index, qsizetype offset) {
    auto c = decode(data, index, offset);
    if (c.value == '\r' && index + c.length < data.size()) {
        const auto next = decode(data, index + c.length, offset + c.length);
        if (next.value == '\n') {
            c.length += next.length;
            c.value = '\n';
        }
    }
    return c;
}

qsizetype TextCodec::overwriteEnd(QHexDocument *doc, Encoding encoding,
                                  qsizetype start, const QByteArray &input) {
    Q_ASSERT(doc);
    const auto length = doc->length();
    TextCodec codec(encoding);
    qsizetype end = start;
    qsizetype i = 0;
    while (i < input.size() && end < length) {
        // Never read a whole selection or a large paste in a single allocation.
        constexpr qsizetype chunk = 65536;
        const auto count =
            qMin(length - end, qMin(chunk, input.size() - i) * 8 + 8);
        const auto data = doc->read(end, count);
        if (data.size() != count) {
            return -1;
        }
        qsizetype j = 0;
        while (i < input.size() && j < count &&
               (end + count == length || j + 8 <= count)) {
            i += codec.decodeUnit(input, i, i).length;
            j += codec.decodeUnit(data, j, end + j).length;
        }
        end += j;
    }
    return end;
}
