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

#include "replacecommand.h"

#include "document/qhexdocument.h"

inline QString constructText(qsizetype offset, qsizetype length) {
    return QStringLiteral("[H*] {pos: %1-0x%2} {len: %3-0x%4}")
        .arg(QString::number(offset), QString::number(offset, 16).toUpper(),
             QString::number(length), QString::number(length, 16).toUpper());
}

ReplaceCommand::ReplaceCommand(QHexDocument *doc, qsizetype offset,
                               const QFileBuffer::Fragment &data,
                               QHexCursor *cursor, int nibbleindex,
                               QUndoCommand *parent)
    : HexCommand(constructText(offset, HexStorage::length(data)), doc, cursor,
                 nibbleindex, parent) {
    m_offset = offset;
    m_data = data;
    m_length = HexStorage::length(data);
}

void ReplaceCommand::undo() {
    m_doc->replaceFragmentInternal(m_offset, m_olddata);
    m_cursor->setPos(m_offset, m_nibbleindex);
}

void ReplaceCommand::redo() {
    if (m_length && !m_olddata) {
        m_olddata = m_doc->buffer()->fragment(m_offset, m_length);
        if (!m_olddata) {
            setObsolete(true);
            return;
        }
    }
    if (HexStorage::length(m_data) != m_length ||
        !m_doc->replaceFragmentInternal(m_offset, m_data)) {
        setObsolete(true);
        return;
    }
    if (HexStorage::length(m_data) == 1 && m_nibbleindex) {
        m_cursor->setPos(m_offset, 0);
    } else {
        m_cursor->setPos(m_offset + m_length, !m_nibbleindex);
    }
}

int ReplaceCommand::id() const { return UndoID_HexReplaceInsert; }

bool ReplaceCommand::mergeWith(const QUndoCommand *other) {
    auto ucmd = dynamic_cast<const ReplaceCommand *>(other);
    if (ucmd) {
        if (ucmd->m_nibbleindex == 0 &&
            this->m_offset + this->m_length - 1 == ucmd->m_offset) {
            char last = 0;
            char front = 0;
            if (HexStorage::read(this->m_data, this->m_length - 1, &last, 1) !=
                    HexStorage::Error::None ||
                HexStorage::read(ucmd->m_data, 0, &front, 1) !=
                    HexStorage::Error::None) {
                return false;
            }
            const auto byte = char((last & 0xF0) | (front & 0x0F));
            const auto prepared = m_doc->buffer()->prepare(QByteArray(1, byte));
            if (prepared.error != QFileBuffer::Error::None) {
                return false;
            }
            this->m_data = HexStorage::splice(this->m_data, this->m_length - 1,
                                              1, prepared.data);

            if (HexStorage::length(ucmd->m_data) > 1) {
                this->m_data = HexStorage::concat(
                    this->m_data,
                    HexStorage::slice(ucmd->m_data, 1, ucmd->m_length - 1));
                this->m_olddata = HexStorage::concat(
                    this->m_olddata,
                    HexStorage::slice(ucmd->m_olddata, 1, ucmd->m_length - 1));
                this->m_length = HexStorage::length(this->m_data);
                setText(constructText(this->m_offset, this->m_length));
            }
            return true;
        }

        if (this->m_offset == ucmd->m_offset) {
            if (this->m_length <= ucmd->m_length) {
                this->m_olddata = HexStorage::concat(
                    this->m_olddata,
                    HexStorage::slice(ucmd->m_olddata, this->m_length,
                                      ucmd->m_length - this->m_length));
                this->m_data = ucmd->m_data;
                this->m_length = ucmd->m_length;
            } else {
                this->m_data = HexStorage::splice(this->m_data, 0,
                                                  ucmd->m_length, ucmd->m_data);
            }
            setText(constructText(this->m_offset, this->m_length));
            return true;
        }

        if (this->m_offset + this->m_length == ucmd->m_offset) {
            this->m_length += ucmd->m_length;
            this->m_data = HexStorage::concat(this->m_data, ucmd->m_data);
            this->m_olddata =
                HexStorage::concat(this->m_olddata, ucmd->m_olddata);
            this->m_nibbleindex = ucmd->m_nibbleindex;
            setText(constructText(this->m_offset, this->m_length));
            return true;
        }

        if (this->m_offset <= ucmd->m_offset &&
            this->m_offset + m_length >= ucmd->m_offset + ucmd->m_length) {
            auto dis = ucmd->m_offset - this->m_offset;
            this->m_data = HexStorage::splice(this->m_data, dis, ucmd->m_length,
                                              ucmd->m_data);
            setText(constructText(this->m_offset, this->m_length));
            return true;
        }
        if (this->m_offset >= ucmd->m_offset &&
            this->m_offset + m_length <= ucmd->m_offset + ucmd->m_length) {
            this->m_olddata = HexStorage::splice(
                ucmd->m_olddata, this->m_offset - ucmd->m_offset,
                this->m_length, this->m_olddata);
            this->m_offset = ucmd->m_offset;
            this->m_data = ucmd->m_data;
            this->m_length = ucmd->m_length;
            this->m_nibbleindex = ucmd->m_nibbleindex;
            setText(constructText(this->m_offset, this->m_length));
            return true;
        }
    }
    return false;
}
