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
**
** The original License is MIT from Dax89/QHexView. I have modified a lot so I
** decide to change the Open Source License. You can use the original library
** under MIT. Thanks for Dax89's efforts.
** =============================================================================
*/

#ifndef HEXCOMMAND_H
#define HEXCOMMAND_H

#include "document/commands/undocommandbase.h"
#include "document/qhexcursor.h"
#include "document/qhexdocument.h"

class HexCommand : public UndoCommandBase {
public:
    explicit HexCommand(const QString &text, QHexDocument *doc,
                        QHexCursor *cursor, int nibbleindex,
                        QUndoCommand *parent = nullptr);

protected:
    void captureMetadata();
    void restoreMetadata();

    QHexDocument *m_doc;
    QHexCursor *m_cursor;

    qsizetype m_offset;
    qsizetype m_length;
    QFileBuffer::Fragment m_data;

    int m_nibbleindex;

private:
    QVector<QHexMetadataItem> m_metadataBefore;
};

#endif // HEXCOMMAND_H
