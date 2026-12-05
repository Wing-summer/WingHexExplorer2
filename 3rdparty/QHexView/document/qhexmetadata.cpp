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

#include "qhexmetadata.h"

#include <cmath>
#include <limits>
#include <utility>

#include "commands/meta/metaaddcommand.h"
#include "commands/meta/metaclearcommand.h"
#include "commands/meta/metaremovecommand.h"
#include "commands/meta/metaremoveposcommand.h"
#include "commands/meta/metareplacecommand.h"
#include "qhexcursor.h"

namespace {

constexpr auto LastOffset = std::numeric_limits<qsizetype>::max() - 1;

} // namespace

QHexMetadata::QHexMetadata(QUndoStack *undo, QObject *parent)
    : QObject(parent), m_lineWidth(DEFAULT_HEX_LINE_LENGTH), m_undo(undo) {}

QHexLineMetadata QHexMetadata::get(qsizetype line) const {
    QHexLineMetadata result;
    if (line < 0 || line > LastOffset / m_lineWidth) {
        return result;
    }

    const auto begin = line * m_lineWidth;
    const auto end =
        begin + qMin<qsizetype>(m_lineWidth - 1, LastOffset - begin);
    for (auto index = firstIntersectingIndex(begin); index < m_metadata.size();
         ++index) {
        const auto &item = m_metadata.at(index);
        if (item.begin > end) {
            break;
        }
        const auto start = qMax(begin, item.begin);
        result.append({start - begin, qMin(end, item.end) - start + 1,
                       item.foreground, item.background, item.comment});
    }
    return result;
}

/*==================================*/
// added by wingsummer

//----------undo redo wrapper----------

bool QHexMetadata::ModifyMetadata(const QHexMetadataItem &newmeta,
                                  const QHexMetadataItem &oldmeta) {
    auto cmd = MakeModifyMetadata(nullptr, newmeta, oldmeta);
    if (cmd) {
        m_undo->push(cmd);
        return true;
    }
    return false;
}

void QHexMetadata::RemoveMetadatas(const QList<QHexMetadataItem> &items) {
    if (items.isEmpty()) {
        return;
    }
    if (items.size() == 1) {
        RemoveMetadata(items.front());
    } else {
        m_undo->beginMacro(QStringLiteral("[M-G] {cnt: %1}").arg(items.size()));
        for (const auto &item : items) {
            RemoveMetadata(item);
        }
        m_undo->endMacro();
    }
}

bool QHexMetadata::RemoveMetadata(const QHexMetadataItem &item) {
    auto cmd = MakeRemoveMetadata(nullptr, item);
    if (cmd) {
        m_undo->push(cmd);
        return true;
    }
    return false;
}

bool QHexMetadata::RemoveMetadata(qsizetype offset) {
    auto cmd = MakeRemoveMetadata(nullptr, offset);
    if (cmd) {
        m_undo->push(cmd);
        return true;
    }
    return false;
}

bool QHexMetadata::Metadata(qsizetype begin, qsizetype end,
                            const QColor &fgcolor, const QColor &bgcolor,
                            const QString &comment) {
    auto cmd = MakeMetadata(nullptr, begin, end, fgcolor, bgcolor, comment);
    if (!cmd) {
        return false;
    }
    m_undo->push(cmd);
    return true;
}

bool QHexMetadata::Metadata(const QVector<QHexMetadataItem> &items) {
    if (items.size() == 1) {
        const auto &item = items.constFirst();
        return Metadata(item.begin, item.end, item.foreground, item.background,
                        item.comment);
    }
    if (items.isEmpty() || !metadataAfter(items)) {
        return false;
    }
    m_undo->push(new MetaAddCommand(this, items));
    return true;
}

void QHexMetadata::Clear() {
    auto cmd = MakeClear(nullptr);
    if (cmd) {
        m_undo->push(cmd);
    }
}

QUndoCommand *
QHexMetadata::MakeModifyMetadata(QUndoCommand *parent,
                                 const QHexMetadataItem &newmeta,
                                 const QHexMetadataItem &oldmeta) {
    if (m_metadata.contains(oldmeta) && checkValidMetadata(newmeta) &&
        (parent || canApply(newmeta, &oldmeta))) {
        return new MetaReplaceCommand(this, newmeta, oldmeta, parent);
    }
    return nullptr;
}

QUndoCommand *QHexMetadata::MakeRemoveMetadata(QUndoCommand *parent,
                                               const QHexMetadataItem &item) {
    if (m_metadata.contains(item)) {
        return new MetaRemoveCommand(this, item, parent);
    }
    return nullptr;
}

QUndoCommand *QHexMetadata::MakeRemoveMetadata(QUndoCommand *parent,
                                               qsizetype offset) {
    return new MetaRemovePosCommand(this, offset, parent);
}

QUndoCommand *QHexMetadata::MakeMetadata(QUndoCommand *parent, qsizetype begin,
                                         qsizetype end, const QColor &fgcolor,
                                         const QColor &bgcolor,
                                         const QString &comment) {
    if (checkValidMetadata(begin, end, fgcolor, bgcolor, comment)) {
        QHexMetadataItem absi(begin, end, fgcolor, bgcolor, comment);
        if (parent || canApply(absi)) {
            return new MetaAddCommand(this, absi, parent);
        }
    }
    return nullptr;
}

QUndoCommand *QHexMetadata::MakeClear(QUndoCommand *parent) {
    auto metas = this->getAllMetadata();
    if (metas.isEmpty()) {
        return nullptr;
    }
    return new MetaClearCommand(this, metas, parent);
}

//-------- the real function-----------

bool QHexMetadata::modifyMetadata(const QHexMetadataItem &newmeta,
                                  const QHexMetadataItem &oldmeta) {
    auto result = metadataAfter({newmeta}, &oldmeta);
    if (!result) {
        return false;
    }
    setMetadata(std::move(*result));
    return true;
}

bool QHexMetadata::removeMetadata(const QHexMetadataItem &item) {
    const auto index = getIndex(item.begin);
    if (index < 0 || !(m_metadata.at(index) == item)) {
        return false;
    }
    m_metadata.removeAt(index);
    Q_EMIT sigOnMetadataChanged();
    return true;
}

bool QHexMetadata::removeMetadata(qsizetype begin, qsizetype end) {
    const auto first = firstIntersectingIndex(begin);
    auto last = first;
    while (last < m_metadata.size() && m_metadata.at(last).begin <= end) {
        ++last;
    }
    if (begin > end || first == last) {
        return false;
    }
    m_metadata.remove(first, last - first);
    Q_EMIT sigOnMetadataChanged();
    return true;
}

bool QHexMetadata::removeMetadata(qsizetype offset) {
    const auto index = getIndex(offset);
    if (index < 0) {
        return false;
    }
    m_metadata.removeAt(index);
    Q_EMIT sigOnMetadataChanged();
    return true;
}

const QHexMetadataItem &QHexMetadata::at(qsizetype index) const {
    return m_metadata.at(index);
}

const QVector<QHexMetadataItem> &QHexMetadata::getAllMetadata() const {
    return m_metadata;
}

qsizetype QHexMetadata::firstIntersectingIndex(qsizetype begin) const {
    return m_metadata.firstIntersectingIndex(begin);
}

qsizetype QHexMetadata::getIndex(qsizetype offset) const {
    const auto index = firstIntersectingIndex(offset);
    return index < m_metadata.size() && m_metadata.at(index).begin <= offset
               ? index
               : -1;
}

QHexLineMetadata QHexMetadata::gets(qsizetype line) { return get(line); }

QVector<QHexMetadata::MetaInfo> QHexMetadata::getRealMetaRange(qsizetype begin,
                                                               qsizetype end) {
    Q_ASSERT(begin <= end);
    QVector<MetaInfo> result;
    for (auto index = firstIntersectingIndex(begin); index < m_metadata.size();
         ++index) {
        const auto &item = m_metadata.at(index);
        if (item.begin > end) {
            break;
        }
        result.emplaceBack(qMax(begin, item.begin), qMin(end, item.end),
                           item.foreground, item.background, item.comment);
    }
    return result;
}

void QHexMetadata::applyMetas(const QVector<QHexMetadataItem> &metas) {
    if (metas.size() > RangeLimit) {
        return;
    }

    auto result = m_metadata;
    for (const auto &item : metas) {
        if (item.begin < 0 || item.begin > item.end || item.end > LastOffset) {
            return;
        }
        result.mergeAdd(item);
    }
    if (result.size() <= RangeLimit) {
        setMetadata(std::move(result));
    }
}

bool QHexMetadata::hasMetadata() const { return m_metadata.count() > 0; }

QColor QHexMetadata::generateContrastingColor(const QColor &backgroundColor) {
    // Invert RGB values
    QColor invertedColor(255 - backgroundColor.red(),
                         255 - backgroundColor.green(),
                         255 - backgroundColor.blue());

    // Ensure it meets contrast ratio criteria
    double contrastRatio =
        calculateContrastRatio(backgroundColor, invertedColor);
    if (contrastRatio >= 4.5) {
        return invertedColor;
    }

    // If contrast is still too low, adjust brightness or saturation
    int luminance = (backgroundColor.red() + backgroundColor.green() +
                     backgroundColor.blue()) /
                    3;
    return (luminance < 128) ? QColor(255, 255, 255)
                             : QColor(0, 0, 0); // Use black or white
}

/*==================================*/

bool QHexMetadata::lineHasMetadata(qsizetype line) const {
    if (line < 0 || line > LastOffset / m_lineWidth) {
        return false;
    }
    const auto begin = line * m_lineWidth;
    const auto index = firstIntersectingIndex(begin);
    return index < m_metadata.size() &&
           m_metadata.at(index).begin / m_lineWidth <= line;
}

qsizetype QHexMetadata::size() const { return m_metadata.size(); }

void QHexMetadata::beginMarco(const QString &text) { m_undo->beginMacro(text); }

void QHexMetadata::endMarco() { m_undo->endMacro(); }

void QHexMetadata::setMetadata(QVector<QHexMetadataItem> metas) {
    if (m_metadata != metas) {
        m_metadata.swap(metas);
        Q_EMIT sigOnMetadataChanged();
    }
}

void QHexMetadata::clear() { setMetadata({}); }

bool QHexMetadata::canApply(const QHexMetadataItem &item,
                            const QHexMetadataItem *replaced) const {
    return m_metadata.size() <= RangeLimit - 2 ||
           metadataAfter({item}, replaced).has_value();
}

bool QHexMetadata::metadata(qsizetype begin, qsizetype end,
                            const QColor &fgcolor, const QColor &bgcolor,
                            const QString &comment) {
    auto result = metadataAfter(
        {QHexMetadataItem(begin, end, fgcolor, bgcolor, comment)});
    if (!result) {
        return false;
    }
    setMetadata(std::move(*result));
    return true;
}

std::optional<QHexMetadata::MetadataRanges>
QHexMetadata::metadataAfter(const QVector<QHexMetadataItem> &items,
                            const QHexMetadataItem *replaced) const {
    auto result = m_metadata;
    if (replaced) {
        const auto index = getIndex(replaced->begin);
        if (index < 0 || !(m_metadata.at(index) == *replaced)) {
            return std::nullopt;
        }
        result.removeAt(index);
    }
    for (const auto &item : items) {
        if (!checkValidMetadata(item)) {
            return std::nullopt;
        }
        result.mergeAdd(item);
    }
    if (result.size() > RangeLimit) {
        return std::nullopt;
    }
    return result;
}

void QHexMetadata::setLineWidth(quint8 width) {
    if (width && width != m_lineWidth) {
        m_lineWidth = width;
        Q_EMIT sigOnMetadataChanged();
    }
}

void QHexMetadata::insertAdjust(qsizetype offset, qsizetype length) {
    if (length <= 0 || offset < 0 ||
        firstIntersectingIndex(offset) == m_metadata.size()) {
        return;
    }
    MetadataRanges result;
    result.reserve(m_metadata.size());
    for (auto item : std::as_const(m_metadata)) {
        if (item.end >= offset) {
            if (item.begin > offset) {
                if (item.begin > LastOffset - length) {
                    break;
                }
                item.begin += length;
            }
            item.end = qMin(item.end, LastOffset - length) + length;
        }
        result.mergeAdd(item);
    }
    setMetadata(std::move(result));
}

void QHexMetadata::removeAdjust(qsizetype offset, qsizetype length) {
    if (length <= 0 || offset < 0 ||
        firstIntersectingIndex(offset) == m_metadata.size()) {
        return;
    }
    const auto lastRemoved = offset + qMin(length - 1, LastOffset - offset);
    MetadataRanges result;
    result.reserve(m_metadata.size());
    for (auto item : std::as_const(m_metadata)) {
        if (item.end >= offset) {
            if (item.begin >= offset && item.end <= lastRemoved) {
                continue;
            }
            if (item.end <= lastRemoved) {
                item.end = offset - 1;
            } else {
                item.end -= length;
            }
            if (item.begin >= offset) {
                item.begin = qMax(item.begin, lastRemoved + 1) - length;
            }
        }
        result.mergeAdd(item);
    }
    setMetadata(std::move(result));
}

bool QHexMetadata::areColorsContrast(const QColor &color1,
                                     const QColor &color2) {
    return calculateContrastRatio(color1, color2) >= 4.5;
}

double QHexMetadata::calculateLuminance(const QColor &color) {
    // Normalize RGB values to [0, 1]
    double r = color.redF();
    double g = color.greenF();
    double b = color.blueF();

    // Apply gamma correction
    static constexpr auto gammaCorrect = [](double value) {
        return (value <= 0.03928) ? (value / 12.92)
                                  : std::pow((value + 0.055) / 1.055, 2.4);
    };

    r = gammaCorrect(r);
    g = gammaCorrect(g);
    b = gammaCorrect(b);

    // Calculate relative luminance
    return 0.2126 * r + 0.7152 * g + 0.0722 * b;
}

double QHexMetadata::calculateContrastRatio(const QColor &color1,
                                            const QColor &color2) {
    double luminance1 = calculateLuminance(color1);
    double luminance2 = calculateLuminance(color2);

    // Ensure luminance1 is the lighter one
    if (luminance1 < luminance2) {
        std::swap(luminance1, luminance2);
    }

    return (luminance1 + 0.05) / (luminance2 + 0.05);
}

bool QHexMetadata::color(qsizetype begin, qsizetype end, const QColor &fgcolor,
                         const QColor &bgcolor) {
    return this->metadata(begin, end, fgcolor, bgcolor, QString());
}

bool QHexMetadata::foreground(qsizetype begin, qsizetype end,
                              const QColor &fgcolor) {
    return this->color(begin, end, fgcolor, QColor());
}

bool QHexMetadata::background(qsizetype begin, qsizetype end,
                              const QColor &bgcolor) {
    return this->color(begin, end, QColor(), bgcolor);
}

bool QHexMetadata::comment(qsizetype begin, qsizetype end,
                           const QString &comment) {
    return this->metadata(begin, end, QColor(), QColor(), comment);
}

bool QHexMetadata::checkValidMetadata(const QHexMetadataItem &mi) const {
    return checkValidMetadata(mi.begin, mi.end, mi.foreground, mi.background,
                              mi.comment);
}

bool QHexMetadata::checkValidMetadata(qsizetype begin, qsizetype end,
                                      const QColor &fgcolor,
                                      const QColor &bgcolor,
                                      const QString &comment) const {
    if (begin > end || begin < 0 || end > LastOffset ||
        comment.size() > QHEXVIEW_COMMENT_LIMIT) {
        return false;
    }

    return (fgcolor.isValid() && fgcolor.alpha() > 0) ||
           (bgcolor.isValid() && bgcolor.alpha() > 0) || !comment.isEmpty();
}
