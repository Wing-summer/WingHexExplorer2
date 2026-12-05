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

#include "metacommand.h"

#include <algorithm>
#include <utility>

MetaCommand::MetaCommand(const QString &text, QHexMetadata *hexmeta,
                         const QHexMetadataItem &meta, QUndoCommand *parent)
    : UndoCommandBase(text, parent), m_hexmeta(hexmeta), m_meta(meta) {}

void MetaCommand::redoOverlay(const QVector<QHexMetadataItem> &items,
                              const QHexMetadataItem *replaced) {
    if (isObsolete()) {
        return;
    }
    if (m_firstChanged >= 0) {
        replaceRanges(m_before, m_after);
        return;
    }

    const auto &before = m_hexmeta->getAllMetadata();
    auto after = m_hexmeta->metadataAfter(items, replaced);
    if (!after || before == *after) {
        setObsolete(true);
        return;
    }

    qsizetype first = 0;
    auto beforeEnd = before.size();
    auto afterEnd = after->size();
    while (first < beforeEnd && first < afterEnd &&
           before.at(first) == after->at(first)) {
        ++first;
    }
    while (first < beforeEnd && first < afterEnd &&
           before.at(beforeEnd - 1) == after->at(afterEnd - 1)) {
        --beforeEnd;
        --afterEnd;
    }
    m_firstChanged = first;
    m_before = before.sliced(first, beforeEnd - first);
    m_after = after->sliced(first, afterEnd - first);
    m_hexmeta->setMetadata(std::move(*after));
}

void MetaCommand::undoOverlay() {
    if (m_firstChanged >= 0) {
        replaceRanges(m_after, m_before);
    }
}

void MetaCommand::replaceRanges(const QVector<QHexMetadataItem> &removed,
                                const QVector<QHexMetadataItem> &inserted) {
    const auto &current = m_hexmeta->getAllMetadata();
    const auto last = m_firstChanged + removed.size();
    if (last > current.size() ||
        !std::equal(removed.cbegin(), removed.cend(),
                    current.cbegin() + m_firstChanged)) {
        setObsolete(true);
        return;
    }
    if (!inserted.isEmpty() &&
        ((m_firstChanged > 0 &&
          current.at(m_firstChanged - 1).end >= inserted.constFirst().begin) ||
         (last < current.size() &&
          current.at(last).begin <= inserted.constLast().end))) {
        setObsolete(true);
        return;
    }
    auto ranges = current.first(m_firstChanged);
    ranges.reserve(current.size() - removed.size() + inserted.size());
    ranges.append(inserted);
    for (auto i = last; i < current.size(); ++i) {
        ranges.append(current.at(i));
    }
    m_hexmeta->setMetadata(std::move(ranges));
}
