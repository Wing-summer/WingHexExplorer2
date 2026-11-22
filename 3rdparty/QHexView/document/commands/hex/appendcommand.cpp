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

#include "appendcommand.h"

inline QString constructText(qsizetype length) {
    return QStringLiteral("[H<] {len: %1-0x%2} ")
        .arg(QString::number(length), QString::number(length, 16).toUpper());
}

AppendCommand::AppendCommand(QHexDocument *doc, QHexCursor *cursor,
                             const QByteArray &data, int nibbleindex,
                             QUndoCommand *parent)
    : HexCommand(constructText(data.length()), doc, cursor, nibbleindex,
                 parent) {
    m_offset = -1;
    m_data = doc->buffer()->prepare(data).data;
    m_length = data.length();
}

void AppendCommand::undo() {
    auto offset = m_doc->length() - m_length;
    m_doc->removeInternal(offset, m_length);
    m_doc->insertBookMarkAdjustRevert(offset, m_length);
    m_doc->metadata()->insertAdjustRevert(offset, m_length);
    m_cursor->setPos(offset, m_nibbleindex);
}

void AppendCommand::redo() {
    auto offset = m_doc->length();
    if (HexStorage::length(m_data) != m_length ||
        !m_doc->insertFragmentInternal(offset, m_data)) {
        setObsolete(true);
        return;
    }
    m_doc->insertBookMarkAdjust(offset, m_length);
    m_doc->metadata()->insertAdjust(offset, m_length);
    if (HexStorage::length(m_data) == 1 && m_nibbleindex) {
        m_cursor->setPos(offset, 0);
    } else {
        m_cursor->setPos(offset + m_length, m_nibbleindex);
    }
}

int AppendCommand::id() const { return UndoID_HexAppend; }

bool AppendCommand::mergeWith(const QUndoCommand *other) {
    auto ucmd = static_cast<const AppendCommand *>(other);
    if (ucmd) {
        this->m_data = HexStorage::concat(this->m_data, ucmd->m_data);
        m_length = HexStorage::length(m_data);
        setText(constructText(m_length));
        return true;
    }
    return false;
}
