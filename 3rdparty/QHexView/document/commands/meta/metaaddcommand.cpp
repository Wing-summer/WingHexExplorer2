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

#include "metaaddcommand.h"

namespace {
inline QString constructText(const QHexMetadataItem &meta) {
    auto buffer = QStringLiteral("[M+] {pos: %1-0x%2} {len: %3-0x%4} ")
                      .arg(QString::number(meta.begin),
                           QString::number(meta.begin, 16).toUpper(),
                           QString::number(meta.length()),
                           QString::number(meta.length(), 16).toUtf8());
    if (meta.foreground.isValid()) {
        buffer.append('F');
    }
    if (meta.background.isValid()) {
        buffer.append('B');
    }
    if (!meta.comment.isEmpty()) {
        buffer.append('C');
    }
    return buffer;
}
} // namespace

MetaAddCommand::MetaAddCommand(QHexMetadata *hexmeta,
                               const QHexMetadataItem &meta,
                               QUndoCommand *parent)
    : MetaCommand(constructText(meta), hexmeta, meta, parent), m_items{meta} {}

MetaAddCommand::MetaAddCommand(QHexMetadata *hexmeta,
                               const QVector<QHexMetadataItem> &items,
                               QUndoCommand *parent)
    : MetaCommand(QStringLiteral("[M+G] {cnt: %1}").arg(items.size()), hexmeta,
                  {}, parent),
      m_items(items) {}

void MetaAddCommand::redo() {
    redoOverlay(m_items);
    m_items.clear();
}

int MetaAddCommand::id() const { return UndoID_MetaAdd; }

void MetaAddCommand::undo() { undoOverlay(); }
