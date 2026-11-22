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

#include "removecommand.h"

inline QString constructText(qsizetype offset, qsizetype length) {
    return QStringLiteral("[H-] {pos: %1-0x%2} {len: %3-0x%4}")
        .arg(QString::number(offset), QString::number(offset, 16).toUpper(),
             QString::number(length), QString::number(length, 16).toUpper());
}

RemoveCommand::RemoveCommand(QHexDocument *doc, qsizetype offset,
                             qsizetype length, QHexCursor *cursor,
                             int nibbleindex, QUndoCommand *parent)
    : HexCommand(constructText(offset, length), doc, cursor, nibbleindex,
                 parent) {
    m_offset = offset;
    m_length = length;
}

void RemoveCommand::undo() {
    m_doc->insertFragmentInternal(m_offset, m_data);
    m_doc->removeBookMarkAdjustRevert(m_rmbms, m_offset, m_length);
    m_doc->metadata()->removeAdjustRevert(m_rmMetas, m_offset, m_length);
    if (m_length > 1) {
        m_cursor->setPos(m_offset + m_length - 1, 1);
    } else {
        if (m_nibbleindex) {
            m_cursor->setPos(m_offset + 1, 1);
        } else {
            m_cursor->setPos(m_offset, 0);
        }
    }
}

void RemoveCommand::redo() {
    if (m_length && !m_data) {
        m_data = m_doc->buffer()->fragment(m_offset, m_length);
        if (!m_data) {
            setObsolete(true);
            return;
        }
    }
    m_cursor->setPos(m_offset, m_nibbleindex);
    if (!m_doc->removeInternal(m_offset, m_length)) {
        setObsolete(true);
        return;
    }
    m_rmbms = m_doc->removeBookMarkAdjust(m_offset, m_length);
    m_rmMetas = m_doc->metadata()->removeAdjust(m_offset, m_length);
}

int RemoveCommand::id() const { return UndoID_HexRemove; }

bool RemoveCommand::mergeWith(const QUndoCommand *other) {
    auto ucmd = static_cast<const RemoveCommand *>(other);
    if (ucmd) {
        if (this->m_offset == ucmd->m_offset) {
            this->m_data = HexStorage::concat(this->m_data, ucmd->m_data);
            auto bms = ucmd->m_rmbms;
            for (const auto &&b : bms.asKeyValueRange()) {
                this->m_rmbms.insert(b.first + this->m_length, b.second);
            }
            auto metas = ucmd->m_rmMetas;
            for (auto &m : metas) {
                m.begin += this->m_length;
                m.end += this->m_length;
            }
            this->m_rmMetas.append(ucmd->m_rmMetas);
            this->m_length += ucmd->m_length;
            setText(constructText(this->m_offset, this->m_length));
            return true;
        }
    }
    return false;
}
