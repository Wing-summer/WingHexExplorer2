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

#ifndef METACOMMAND_H
#define METACOMMAND_H

#include "../../qhexmetadata.h"
#include "../undocommandbase.h"

// this class is newed by wingsummer

class MetaCommand : public UndoCommandBase {
public:
    explicit MetaCommand(const QString &text, QHexMetadata *hexmeta,
                         const QHexMetadataItem &meta,
                         QUndoCommand *parent = nullptr);

protected:
    void redoOverlay(const QVector<QHexMetadataItem> &items,
                     const QHexMetadataItem *replaced = nullptr);
    void undoOverlay();

    QHexMetadata *m_hexmeta;
    QHexMetadataItem m_meta;

private:
    void replaceRanges(const QVector<QHexMetadataItem> &removed,
                       const QVector<QHexMetadataItem> &inserted);

    qsizetype m_firstChanged = -1;
    QVector<QHexMetadataItem> m_before;
    QVector<QHexMetadataItem> m_after;
};

#endif // METACOMMAND_H
