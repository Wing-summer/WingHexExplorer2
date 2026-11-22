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

#include "insertcommand.h"

#include "document/commands/hex/replacecommand.h"

inline QString constructText(qsizetype offset, qsizetype length) {
    return QStringLiteral("[H+] {pos: %1-0x%2} {len: %3-0x%4}")
        .arg(QString::number(offset), QString::number(offset, 16).toUpper(),
             QString::number(length), QString::number(length, 16).toUpper());
}

InsertCommand::InsertCommand(QHexDocument *doc, QHexCursor *cursor,
                             qsizetype offset,
                             const QFileBuffer::Fragment &data, int nibbleindex,
                             QUndoCommand *parent)
    : HexCommand(constructText(offset, HexStorage::length(data)), doc, cursor,
                 nibbleindex, parent) {
    m_offset = offset;
    m_data = data;
    m_length = HexStorage::length(data);
}

void InsertCommand::undo() {
    m_doc->removeInternal(m_offset, m_length);
    m_doc->insertBookMarkAdjustRevert(m_offset, m_length);
    m_doc->metadata()->insertAdjustRevert(m_offset, m_length);
    m_cursor->setPos(m_offset, m_nibbleindex);
}

void InsertCommand::redo() {
    if (HexStorage::length(m_data) != m_length ||
        !m_doc->insertFragmentInternal(m_offset, m_data)) {
        setObsolete(true);
        return;
    }
    m_doc->insertBookMarkAdjust(m_offset, m_length);
    m_doc->metadata()->insertAdjust(m_offset, m_length);
    if (HexStorage::length(m_data) == 1 && m_nibbleindex) {
        m_cursor->setPos(m_offset, 0);
    } else {
        m_cursor->setPos(m_offset + m_length, m_nibbleindex);
    }
}

int InsertCommand::id() const { return UndoID_HexReplaceInsert; }

bool InsertCommand::mergeWith(const QUndoCommand *other) {
    auto ucmd = dynamic_cast<const InsertCommand *>(other);
    if (ucmd) {
        if (this->m_offset + this->m_length == ucmd->m_offset) {
            this->m_length += ucmd->m_length;
            this->m_data = HexStorage::concat(this->m_data, ucmd->m_data);
            setText(constructText(this->m_offset, this->m_length));
            return true;
        }
    } else {
        auto ucmd = dynamic_cast<const ReplaceCommand *>(other);
        if (ucmd) {
            if (this->m_offset + this->m_length - 1 == ucmd->m_offset &&
                ucmd->m_length == 1 && this->m_nibbleindex == 1 &&
                ucmd->m_nibbleindex == 0) {
                this->m_data = HexStorage::splice(
                    this->m_data, this->m_length - 1, 1, ucmd->m_data);
                return true;
            }
        }
    }
    return false;
}
