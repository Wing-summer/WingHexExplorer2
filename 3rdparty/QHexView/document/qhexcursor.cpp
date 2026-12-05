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

#include "qhexcursor.h"

#include <cstdlib>

namespace {
void rebasePosition(QHexPosition &position, quint8 width) {
    const auto offset = position.offset();
    position.lineWidth = width;
    position.line = offset / width;
    position.column = int(offset % width);
}
} // namespace

QHexCursor::QHexCursor(QObject *parent)
    : QObject(parent), m_insertionmode(QHexCursor::OverwriteMode) {
    m_position.line = m_position.column = 0;

    m_selection.line = m_selection.column = 0;

    m_position.nibbleindex = m_selection.nibbleindex = 1;

    setLineWidth(DEFAULT_HEX_LINE_LENGTH);
}

const QHexPosition &QHexCursor::selectionStart(qsizetype index) const {
    return m_sels.at(index).begin;
}

const QHexPosition &QHexCursor::selectionEnd(qsizetype index) const {
    return m_sels.at(index).end;
}

const QHexPosition &QHexCursor::position() const { return m_selection; }

qsizetype QHexCursor::selectionCount() const { return m_sels.size(); }

const QHexSelection &QHexCursor::selection(qsizetype index) const {
    return m_sels.at(index);
}

QHexCursor::InsertionMode QHexCursor::insertionMode() const {
    return m_insertionmode;
}

qsizetype QHexCursor::firstSelectionIntersecting(qsizetype offset) const {
    QHexPosition position;
    position.line = offset / m_lineWidth;
    position.column = int(offset % m_lineWidth);
    position.lineWidth = m_lineWidth;
    return m_sels.firstIntersectingIndex(position);
}

qsizetype QHexCursor::selectionLength(qsizetype index) const {
    return m_sels.at(index).length();
}

qsizetype QHexCursor::currentSelectionLength() const {
    if (hasPreviewSelection() && m_preMode != SelectionRemove) {
        return qAbs(m_position - m_selection) + 1;
    }

    qsizetype len = 0;
    for (const auto &selection : m_sels) {
        len += selection.length();
    }
    return len;
}

qsizetype QHexCursor::currentLine() const { return m_selection.line; }

int QHexCursor::currentColumn() const { return m_selection.column; }

int QHexCursor::currentNibble() const { return m_selection.nibbleindex; }

bool QHexCursor::isLineSelected(qsizetype line) const {
    if (!this->hasSelection()) {
        return false;
    }

    if (isLineSelected(previewSelection(), line)) {
        return true;
    }

    for (const auto &sel : m_sels) {
        if (isLineSelected(sel, line)) {
            return true;
        }
    }

    return false;
}

bool QHexCursor::isSelected(const QHexPosition &pos) const {
    if (!this->hasSelection()) {
        return false;
    }

    if (previewSelection().contains(pos)) {
        return true;
    }

    for (const auto &sel : m_sels) {
        if (sel.contains(pos)) {
            return true;
        }
    }

    return false;
}

bool QHexCursor::hasSelection() const {
    return hasPreviewSelection() || hasInternalSelection();
}

bool QHexCursor::hasInternalSelection() const { return !m_sels.isEmpty(); }

void QHexCursor::clearPreviewSelection() {
    const bool positionChanged = hasPreviewSelection();
    m_selection = m_position;
    m_preMode = SelectionNormal;
    Q_EMIT sigOnSelectionChanged();
    if (positionChanged) {
        Q_EMIT sigOnPositionChanged();
    }
}

void QHexCursor::clearSelection() {
    if (m_sels.isEmpty()) {
        return;
    }
    m_sels.clear();
    Q_EMIT sigOnSelectionChanged();
}

void QHexCursor::moveTo(const QHexPosition &pos, bool clearSelection) {
    this->moveTo(pos.line, pos.column, pos.nibbleindex, clearSelection);
}

void QHexCursor::select(const QHexPosition &pos,
                        QHexCursor::SelectionModes mode) {
    this->select(pos.line, pos.column, pos.nibbleindex, mode);
}

void QHexCursor::moveTo(qsizetype line, int column, int nibbleindex,
                        bool clearSelection) {
    const bool hadPreview = hasPreviewSelection();
    m_position.line = qMax(0, line);
    m_position.column = qMax(0, column);
    m_position.nibbleindex = nibbleindex;
    m_selection = m_position;

    const bool clearInternal = clearSelection && !m_sels.isEmpty();
    if (clearInternal) {
        m_sels.clear();
    }
    if (hadPreview || clearInternal) {
        Q_EMIT sigOnSelectionChanged();
    }
    Q_EMIT sigOnPositionChanged();
}

void QHexCursor::select(qsizetype line, int column, int nibbleindex,
                        SelectionModes modes) {
    const auto previousPosition = m_selection;
    if (modes.testFlag(SelectionPreview)) {
        m_selection.line = qMax(0, line);
        m_selection.column = qMax(0, column); // fix the bug by wingsummer
        m_selection.lineWidth = m_position.lineWidth;
        m_selection.nibbleindex = nibbleindex;
        modes.setFlag(SelectionPreview, false);
    } else {
        QHexSelection sel;
        sel.begin = m_position;

        sel.end.line = line;
        sel.end.column = column;
        sel.end.lineWidth = m_position.lineWidth;
        sel.end.nibbleindex = nibbleindex;

        sel.normalize();

        switch (modes) {
        case SelectionAdd:
            m_sels.mergeAdd(sel);
            break;
        case SelectionNormal:
            m_sels.clear();
            m_sels.append(sel);
            break;
        case SelectionRemove:
            m_sels.mergeRemove(sel);
            break;
        }
    }

    m_preMode = SelectionMode(int(modes));
    const bool positionChanged = m_selection != previousPosition;
    Q_EMIT sigOnSelectionChanged();
    if (positionChanged) {
        Q_EMIT sigOnPositionChanged();
    }
}

void QHexCursor::moveTo(qsizetype offset, bool clearSelection) {
    auto line = offset / m_lineWidth;
    this->moveTo(line, int(offset - (line * m_lineWidth)), 1, clearSelection);
}

void QHexCursor::setPos(qsizetype offset, int nibbleindex,
                        bool clearSelection) {
    auto line = offset / m_lineWidth;
    this->moveTo(line, int(offset - (line * m_lineWidth)), nibbleindex,
                 clearSelection);
}

void QHexCursor::select(qsizetype length, QHexCursor::SelectionModes mode) {
    auto div = std::div(qsizetype(m_position.column + length - 1),
                        qsizetype(m_lineWidth));
    this->select(m_position.line + div.quot, div.rem, 1, mode);
}

void QHexCursor::setInsertionMode(QHexCursor::InsertionMode mode) {
    if (m_insertionmode != mode) {
        m_insertionmode = mode;
        Q_EMIT sigOnInsertionModeChanged();
    }
}

void QHexCursor::setLineWidth(quint8 width) {
    if (!width || width == m_lineWidth) {
        return;
    }
    m_lineWidth = width;
    rebasePosition(m_position, width);
    rebasePosition(m_selection, width);
    for (auto &selection : m_sels) {
        rebasePosition(selection.begin, width);
        rebasePosition(selection.end, width);
    }
}

void QHexCursor::switchInsertionMode() {
    setInsertionMode(m_insertionmode == OverwriteMode ? InsertMode
                                                      : OverwriteMode);
}

bool QHexCursor::hasPreviewSelection() const {
    return m_selection != m_position;
}

bool QHexCursor::isLineSelected(const QHexSelection &sel,
                                qsizetype line) const {
    Q_ASSERT(sel.isNormalized());

    if ((line >= sel.begin.line) && (line <= sel.end.line)) {
        return true;
    }

    return false;
}

QHexSelection QHexCursor::previewSelection() const {
    QHexSelection sel;
    sel.begin = m_position;
    sel.end = m_selection;
    return sel.normalized();
}

void QHexCursor::setPreviewSelectionMode(SelectionMode mode) {
    m_preMode = mode;
}

QHexCursor::SelectionMode QHexCursor::previewSelectionMode() const {
    return m_preMode;
}

void QHexCursor::mergePreviewSelection() {
    auto ss = previewSelection();
    switch (m_preMode) {
    case SelectionNormal:
        if (m_sels.isEmpty()) {
            m_sels.append(ss);
        }
        break;
    case SelectionAdd:
        m_sels.mergeAdd(ss);
        break;
    case SelectionRemove:
        m_sels.mergeRemove(ss);
        break;
    case SelectionSingle:
        m_sels.clear();
        m_sels.append(ss);
        break;
    case SelectionPreview:
        // should not go here
        break;
    }
    clearPreviewSelection();
}
