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

#ifndef TEXTCODEC_H
#define TEXTCODEC_H
#include <QByteArray>
#include <QStringConverter>
#include <QStringDecoder>

#include "qhexdocument.h"

class TextCodec {
public:
    using Encoding = QStringConverter::Encoding;

    struct Character {
        char32_t value = 0xfffd;
        int length = 1;
        bool valid = false;
    };

public:
    static Encoding resolve(QHexDocument *document, Encoding encoding);
    explicit TextCodec(Encoding encoding);
    Character decode(const QByteArray &data, qsizetype index, qsizetype offset);
    Character decodeUnit(const QByteArray &data, qsizetype index,
                         qsizetype offset);
    static qsizetype overwriteEnd(QHexDocument *doc, Encoding encoding,
                                  qsizetype start, const QByteArray &input);

private:
    int candidateLength(const char *bytes, qsizetype remaining,
                        qsizetype offset) const;

private:
    Encoding m_encoding;
    QStringDecoder m_decoder;
};
#endif // TEXTCODEC_H
