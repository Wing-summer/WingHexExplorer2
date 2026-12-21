/*==============================================================================
** Copyright (C) 2026-2029 WingSummer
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

#include "qhexrenderer.h"

#include <algorithm>
#include <cctype>

#include <QBitArray>
#include <QGuiApplication>
#include <QPainterPath>
#include <QPainterPathStroker>
#include <QTextLayout>

#include "textcodec.h"

constexpr char HEX_UNPRINTABLE_CHAR = '.';

constexpr qreal CONTRASTING_COLOR_BORDER = 0.35;

namespace {

constexpr qreal UNDERLINE_WIDTH = 1.0;
constexpr qreal UNDERLINE_OUTLINE_WIDTH =
    UNDERLINE_WIDTH + CONTRASTING_COLOR_BORDER * 2;
constexpr qreal MARKER_FRAME_WIDTH = 1.0;
constexpr qreal MARKER_FRAME_OUTLINE_WIDTH =
    MARKER_FRAME_WIDTH + CONTRASTING_COLOR_BORDER * 2;

qreal underlinePosition(qreal height) { return qMax(1.0, height - 2.0); }

QColor compositeColor(const QColor &color, const QColor &background) {
    const auto alpha = color.alphaF();
    return QColor::fromRgbF(
        color.redF() * alpha + background.redF() * (1 - alpha),
        color.greenF() * alpha + background.greenF() * (1 - alpha),
        color.blueF() * alpha + background.blueF() * (1 - alpha));
}

QColor withOpacity(QColor color, qreal opacity) {
    if (opacity != 1) {
        color.setAlphaF(color.alphaF() * opacity);
    }
    return color;
}

template <typename Formats, typename Matches>
qsizetype formatRunEnd(const Formats &formats, qsizetype start,
                       Matches matches) {
    auto end = start;
    while (end + 1 < formats.size() && matches(formats.at(end + 1))) {
        ++end;
    }
    return end;
}

} // namespace

bool QHexRenderer::stringVisible() { return m_asciiVisible; }

void QHexRenderer::setStringVisible(bool b) {
    if (m_asciiVisible == b) {
        return;
    }
    m_asciiVisible = b;
    Q_EMIT sigOnLayoutChanged();
}

bool QHexRenderer::headerVisible() { return m_headerVisible; }

void QHexRenderer::setHeaderVisible(bool b) {
    if (m_headerVisible == b) {
        return;
    }
    m_headerVisible = b;
    Q_EMIT sigOnLayoutChanged();
}

void QHexRenderer::setStringEncoding(QStringConverter::Encoding encoding) {
    if (m_stringEncoding == encoding) {
        return;
    }

    m_stringEncoding = encoding;
    Q_EMIT sigOnInputContextChanged();
    if (!m_textLayout.rows().isEmpty()) {
        Q_EMIT sigOnLayoutChanged();
    }
    m_lineCaches.clear();
    Q_EMIT sigOnRepaintRequested();
}

QStringConverter::Encoding QHexRenderer::stringEncoding() const {
    return m_stringEncoding;
}

QString QHexRenderer::stringEncodingName() const {
    switch (m_stringEncoding) {
    case QStringConverter::Encoding::Utf16:
        return QStringLiteral("UTF-16");
    case QStringConverter::Encoding::Utf16LE:
        return QStringLiteral("UTF-16LE");
    case QStringConverter::Encoding::Utf16BE:
        return QStringLiteral("UTF-16BE");
    case QStringConverter::Encoding::Utf32:
        return QStringLiteral("UTF-32");
    case QStringConverter::Encoding::Utf32LE:
        return QStringLiteral("UTF-32LE");
    case QStringConverter::Encoding::Utf32BE:
        return QStringLiteral("UTF-32BE");
    case QStringConverter::Encoding::Utf8:
        return QStringLiteral("UTF-8");
    case QStringConverter::Encoding::Latin1:
    default:
        return QStringLiteral("ASCII");
    }
}

bool QHexRenderer::addressVisible() { return m_addressVisible; }

void QHexRenderer::setAddressVisible(bool b) {
    if (m_addressVisible == b) {
        return;
    }
    m_addressVisible = b;
    Q_EMIT sigOnLayoutChanged();
}

void QHexRenderer::switchDoc(QHexDocument *doc) {
    if (doc) {
        m_document = doc;
        m_lineCaches.clear();
    }
}

QHexRenderer::QHexRenderer(QHexDocument *document, QHexCursor *cursor,
                           const QFontMetricsF &fontmetrics, QObject *parent)
    : QObject(parent), m_document(document), m_cursor(cursor),
      m_fontmetrics(fontmetrics) {
    connect(qGuiApp, &QGuiApplication::fontDatabaseChanged, this, [this] {
        m_glyphRenderer.clearCache();
        Q_EMIT sigOnRepaintRequested();
    });
}

void QHexRenderer::renderFrame(QPainter *painter) {
    QRect rect = painter->window();
    int hexx = this->getHexColumnX();
    int asciix = this->getAsciiColumnX();
    int endx = this->getEndColumnX();

    painter->setPen(m_borderColor);

    // x coordinates are in absolute space
    // y coordinates are in viewport space
    // see QHexView::paintEvent where the painter has been shifted horizontally

    auto h = this->headerLineCount() * this->lineHeight();

    if (m_headerVisible) {
        painter->drawLine(0, h, endx, h);
    }
    if (m_addressVisible) {
        painter->drawLine(hexx, rect.top(), hexx, rect.bottom());
    }

    painter->drawLine(asciix, rect.top(), asciix, rect.bottom());

    if (m_asciiVisible) {
        painter->drawLine(endx, rect.top(), endx, rect.bottom());
    }
}

void QHexRenderer::renderAdditonalFrame(QPainter *painter, bool top,
                                        bool left) {
    QRect rect = painter->window();
    int endx = this->getEndColumnX();
    painter->setPen(m_borderColor);
    if (top) {
        painter->drawLine(0, 0, endx, 0);
    }
    if (left) {
        painter->drawLine(0, 0, 0, rect.bottom());
    }
}

void QHexRenderer::render(QPainter *painter, qsizetype begin, qsizetype end,
                          qsizetype firstline) {
    if (m_headerVisible) {
        drawHeader(painter);
    }
    auto documentLines = this->documentLines();
    for (qsizetype line = begin; line < std::min(end, documentLines); line++) {
        auto linerect = getLineRect(line, firstline);
        const auto &base =
            line % 2 ? m_bytesBackground : m_bytesAlterBackground;
        painter->fillRect(linerect, base);

        if (m_addressVisible) {
            drawAddress(painter, linerect, line);
        }
        const auto fmts = buildUpLineFormats(line, base);
        const auto rawline = getLine(line);
        drawHex(painter, linerect, rawline, fmts, line);
        if (m_asciiVisible) {
            drawString(painter, linerect, rawline, fmts, line);
        }
    }
}

void QHexRenderer::updateMetrics(const QFontMetricsF &fm) {
    m_fontmetrics = fm;
    m_glyphRenderer.clearCache();
    Q_EMIT sigOnLayoutChanged();
}

void QHexRenderer::enableCursor(bool b) { m_cursorenabled = b; }

void QHexRenderer::selectArea(const QPoint &pt) {
    auto area = this->hitTestArea(pt);
    if (!this->editableArea(area)) {
        return;
    }

    if (m_selectedarea != area) {
        m_selectedarea = area;
        Q_EMIT sigOnInputContextChanged();
    }
}

void QHexRenderer::toggleArea() {
    if (m_selectedarea == Areas::AsciiArea) {
        m_selectedarea = Areas::HexArea;
    } else if (m_selectedarea == Areas::HexArea) {
        m_selectedarea = Areas::AsciiArea;
    } else {
        return;
    }
    Q_EMIT sigOnInputContextChanged();
}

bool QHexRenderer::hitTest(const QPoint &pt, QHexPosition *position,
                           qsizetype firstline, qsizetype lastline) const {
    auto area = this->hitTestArea(pt);
    if (!this->editableArea(area)) {
        return false;
    }

    const auto lineWidth = this->hexLineWidth();
    auto line = std::min(firstline + qsizetype(pt.y() / this->lineHeight()) -
                             headerLineCount(),
                         lastline);
    position->line = line;
    position->lineWidth = quint8(lineWidth);

    auto hspace = m_fontmetrics.horizontalAdvance(' ') / 2;

    if (area == Areas::HexArea) {
        auto relx =
            pt.x() - hspace - this->getHexColumnX() - this->borderSize();
        int column = int(relx / this->getCellWidth());
        position->column = column / 3;
        // first char is nibble 1, 2nd and space are 0
        if (line >= documentLastLine() &&
            position->column >= documentLastColumn()) {
            position->nibbleindex = 1;
        } else {
            position->nibbleindex = (column % 3 == 0) ? 1 : 0;
        }
    } else {
        auto relx =
            pt.x() - hspace - this->getAsciiColumnX() - this->borderSize();
        position->column = int(relx / this->getCellWidth());
        position->nibbleindex = 1;
    }

    // Check last line's columns
    if (position->line == this->documentLastLine()) {
        position->column =
            std::min(position->column, int(m_document->length() % lineWidth));
    } else {
        position->column = std::min(position->column, int(lineWidth - 1));
    }

    return true;
}

QHexRenderer::Areas QHexRenderer::hitTestArea(const QPoint &pt) const {
    if (pt.y() < headerLineCount() * lineHeight()) {
        return Areas::HeaderArea;
    }

    return hitTestColArea(pt);
}

QHexRenderer::Areas QHexRenderer::hitTestColArea(const QPoint &pt) const {
    if ((pt.x() >= this->borderSize()) &&
        (pt.x() <= (this->getHexColumnX() - this->borderSize()))) {
        return Areas::AddressArea;
    }

    if ((pt.x() > (this->getHexColumnX() + this->borderSize())) &&
        (pt.x() < (this->getAsciiColumnX() - this->borderSize()))) {
        return Areas::HexArea;
    }

    if ((pt.x() > (this->getAsciiColumnX() + this->borderSize())) &&
        (pt.x() < (this->getEndColumnX() - this->borderSize()))) {
        return Areas::AsciiArea;
    }

    return Areas::ExtraArea;
}

QHexRenderer::Areas QHexRenderer::selectedArea() const {
    return m_selectedarea;
}

bool QHexRenderer::editableArea(QHexRenderer::Areas area) const {
    return (area == Areas::HexArea || area == Areas::AsciiArea);
}

void QHexRenderer::setCacheLineCount(qsizetype count) {
    m_lineCaches.setMaxCost(count);
}

qsizetype QHexRenderer::documentLastLine() const {
    return this->documentLines() - 1;
}

qsizetype QHexRenderer::documentLastColumn() const {
    return this->rendererLength() % hexLineWidth() - 1;
}

qsizetype QHexRenderer::documentLines() const {
    auto r = std::lldiv(this->rendererLength(), hexLineWidth());
    return r.quot + (r.rem > 0 ? 1 : 0);
}

qreal QHexRenderer::documentWidth() const { return this->getEndColumnX(); }

qreal QHexRenderer::lineHeight() const { return m_fontmetrics.height(); }

QRectF QHexRenderer::getLineRect(qsizetype line, qsizetype firstline) const {
    return QRectF(0, (line - firstline + headerLineCount()) * lineHeight(),
                  this->getEndColumnX(), lineHeight());
}

int QHexRenderer::headerLineCount() const { return m_headerVisible ? 1 : 0; }

qreal QHexRenderer::borderSize() const {
    if (m_document) {
        return this->getNCellsWidth(m_document->areaIndent());
    }
    return this->getNCellsWidth(DEFAULT_AREA_IDENTATION);
}

int QHexRenderer::hexLineWidth() const {
    if (m_document) {
        return m_document->hexLineWidth();
    }
    return DEFAULT_HEX_LINE_LENGTH;
}

QByteArray QHexRenderer::getLine(qsizetype line) const {
    auto width = hexLineWidth();
    return m_document->read(line * width, width);
}

void QHexRenderer::blinkCursor() {
    m_cursorenabled = !m_cursorenabled;
    Q_EMIT sigOnRepaintRequested();
}

void QHexRenderer::setCursorVisible(bool visible) {
    m_cursorenabled = visible;
    Q_EMIT sigOnRepaintRequested();
}

qsizetype QHexRenderer::rendererLength() const {
    return m_document->length() + 1;
}

int QHexRenderer::getAddressWidth() const {
    auto base = m_document->baseAddress();
    quint64 maxAddr = base + quint64(this->rendererLength());
    if (base <= 0xFFFFFFFF && maxAddr <= 0xFFFFFFFF) {
        return 8;
    } else {
        return 16;
    }
}

qreal QHexRenderer::getHexColumnX() const {
    if (m_addressVisible) {
        return this->getNCellsWidth(this->getAddressWidth()) +
               2 * this->borderSize();
    }
    return 0;
}

qreal QHexRenderer::getAsciiColumnX() const {
    return this->getHexColumnX() + this->getNCellsWidth(hexLineWidth() * 3) +
           2 * this->borderSize();
}

qreal QHexRenderer::getEndColumnX() const {
    if (m_asciiVisible) {
        return this->getAsciiColumnX() + this->getNCellsWidth(hexLineWidth()) +
               2 * this->borderSize();
    }
    return this->getAsciiColumnX();
}

qreal QHexRenderer::getCellWidth() const {
    return m_fontmetrics.horizontalAdvance(' ');
}

qreal QHexRenderer::getNCellsWidth(int n) const { return n * getCellWidth(); }

void QHexRenderer::unprintableChars(QByteArray &ascii) const {
    for (char &ch : ascii) {
        if (std::isprint(static_cast<unsigned char>(ch))) {
            continue;
        }

        ch = HEX_UNPRINTABLE_CHAR;
    }
}

QChar QHexRenderer::toHexUpper(uint value) noexcept {
    return "0123456789ABCDEF"[value & 0xF];
}

QVector<QHexRenderer::AsciiCell>
QHexRenderer::buildAsciiCells(qsizetype line, const QByteArray &rawline) const {
    const auto encoding = TextCodec::resolve(m_document, m_stringEncoding);
    const auto key = qMakePair(line, encoding);
    if (auto *entry = m_lineCaches.object(key)) {
        if (entry->first == rawline) {
            return entry->second;
        }
        m_lineCaches.remove(key);
    }

    QVector<QHexRenderer::AsciiCell> ret;
    ret.reserve(rawline.size());
    using Encoding = QStringConverter::Encoding;
    TextCodec codec(encoding);
    const bool detectBom = m_stringEncoding == Encoding::Utf16 ||
                           m_stringEncoding == Encoding::Utf32;
    const int unit =
        encoding == Encoding::Utf16LE || encoding == Encoding::Utf16BE   ? 2
        : encoding == Encoding::Utf32LE || encoding == Encoding::Utf32BE ? 4
                                                                         : 1;
    for (int i = 0; i < rawline.size();) {
        const auto c = codec.decode(rawline, i, i);
        AsciiCell cell;
        cell.start = i;
        // Hex keeps malformed fixed-width units together within the byte row.
        cell.length =
            c.valid ? c.length : qMin<qsizetype>(unit, rawline.size() - i);
        const bool bom = detectBom && (c.value == 0xfeff || c.value == 0xfffe);
        cell.text = c.valid && !bom && c.value >= 0x20 && c.value != 0x7f
                        ? QString(QChar::fromUcs4(c.value))
                        : QString(HEX_UNPRINTABLE_CHAR);
        ret.append(cell);
        i += cell.length;
    }

    m_lineCaches.insert(
        key,
        new QPair<QByteArray, QVector<QHexRenderer::AsciiCell>>(rawline, ret));
    return ret;
}

QRectF QHexRenderer::hexVisualRect(qreal cellWidth, qreal height,
                                   int byteIndex) const {
    const auto x = byteIndex * 3.0 * cellWidth;
    const auto w = 3.0 * cellWidth;
    return QRectF(x, 0, w, height);
}

QRectF QHexRenderer::hexCoreRect(qreal cellWidth, qreal height,
                                 int byteIndex) const {
    const auto x = byteIndex * 3.0 * cellWidth + cellWidth / 2.0;
    const auto w = 2.0 * cellWidth;
    return QRectF(x, 0, w, height);
}

QRectF QHexRenderer::hexNibbleRect(qreal cellWidth, qreal height, int byteIndex,
                                   int nibble) const {
    const QRectF core = hexCoreRect(cellWidth, height, byteIndex);
    const auto half = core.width() / 2;
    if (nibble == 1) {
        return QRectF(core.left(), 0, half, height);
    }
    return QRectF(core.left() + half, 0, core.width() - half, height);
}

QVector<QHexRenderer::CellFormat>
QHexRenderer::buildUpLineFormats(qsizetype line, const QColor &base) const {
    const auto width = hexLineWidth();
    const auto firstByte = line * width;
    const auto opacity = metadataOpacity();
    CellFormat defaultFormat;
    defaultFormat.foreground = m_bytesColor;
    QVector<CellFormat> lineFormats(width, defaultFormat);
    QBitArray hasMetadata(width);

    const auto *metadata = m_document->metadata();
    for (auto index = metadata->firstIntersectingIndex(firstByte);
         index < metadata->size(); ++index) {
        const auto &item = metadata->at(index);
        const auto begin = qMax<qsizetype>(0, item.begin - firstByte);
        if (begin >= width) {
            break;
        }
        const auto end = qMin<qsizetype>(width, item.end - firstByte + 1);
        const auto format = cellFormat(base, item, opacity);
        std::fill(lineFormats.begin() + begin, lineFormats.begin() + end,
                  format);
        hasMetadata.fill(true, begin, end);
    }

    applyLineFormats(line, lineFormats);
    const auto selectionCount = m_cursor->selectionCount();
    auto selectionIndex =
        selectionCount ? m_cursor->firstSelectionIntersecting(firstByte) : 0;
    const auto *range = selectionIndex < selectionCount
                            ? &m_cursor->selection(selectionIndex)
                            : nullptr;
    const bool hasPreview = m_cursor->hasPreviewSelection();
    const auto preview =
        hasPreview ? m_cursor->previewSelection() : QHexSelection{};
    const auto previewMode = m_cursor->previewSelectionMode();
    const bool previewOnLine = hasPreview && preview.isLineSelected(line);
    const auto previewStart = previewOnLine ? preview.begin.offset() : 0;
    const auto previewEnd = previewOnLine ? preview.end.offset() : 0;
    for (int column = 0; column < width; ++column) {
        const auto offset = firstByte + column;
        while (range && range->end.offset() < offset) {
            ++selectionIndex;
            range = selectionIndex < selectionCount
                        ? &m_cursor->selection(selectionIndex)
                        : nullptr;
        }
        const bool internallySelected = range && range->isLineSelected(line) &&
                                        range->begin.offset() <= offset;
        auto selection = internallySelected ? SelectionStyle::Selected
                                            : SelectionStyle::None;
        if (previewOnLine && previewStart <= offset && offset <= previewEnd) {
            if (previewMode == QHexCursor::SelectionRemove) {
                selection = SelectionStyle::Removed;
            } else if (internallySelected &&
                       previewMode == QHexCursor::SelectionNormal) {
                selection = SelectionStyle::Overlap;
            } else {
                selection = SelectionStyle::Selected;
            }
        }
        finalizeCellFormat(lineFormats[column], base, selection,
                           hasMetadata.testBit(column));
    }
    return lineFormats;
}

QHexRenderer::CellFormat QHexRenderer::cellFormat(const QColor &base,
                                                  const QHexMetadataItem &meta,
                                                  qreal opacity) const {
    CellFormat fmt;
    fmt.foreground = m_bytesColor;
    if (m_document->metabgVisible() && meta.background.isValid() &&
        meta.background.alpha()) {
        fmt.background = withOpacity(meta.background, opacity);
        const auto displayed = compositeColor(meta.background, base);
        if (QHexMetadata::calculateContrastRatio(displayed, base) < 1.3) {
            fmt.backgroundOutline = withOpacity(
                QHexMetadata::generateContrastingColor(base), opacity);
        }
        fmt.fillBackground = true;
    }
    if (m_document->metafgVisible() && meta.foreground.isValid() &&
        meta.foreground.alpha()) {
        fmt.foreground =
            opacity == 1 ? meta.foreground
                         : compositeColor(withOpacity(meta.foreground, opacity),
                                          m_bytesColor);
    }
    if (m_document->metaCommentVisible() && !meta.comment.isEmpty()) {
        fmt.underline = true;
        fmt.underlineOpacity = qRound(opacity * 255);
    }
    return fmt;
}

void QHexRenderer::finalizeCellFormat(CellFormat &fmt, const QColor &base,
                                      SelectionStyle selection,
                                      bool hasMetadata) const {
    if (selection != SelectionStyle::None) {
        const bool strikeOut = selection == SelectionStyle::Removed;
        fmt.backgroundOutline = QColor();
        fmt.background = selection == SelectionStyle::Selected
                             ? m_selBackgroundColor
                             : m_selBackgroundColor.darker();
        fmt.foreground =
            strikeOut ? m_selectionColor.darker() : m_selectionColor;
        fmt.fillBackground = true;
        fmt.strikeOut = strikeOut;
        fmt.italic = hasMetadata || strikeOut;
    }

    const auto bg =
        fmt.fillBackground ? compositeColor(fmt.background, base) : base;
    if (!QHexMetadata::areColorsContrast(bg, fmt.foreground)) {
        fmt.bold = true;
        fmt.outline = QHexMetadata::generateContrastingColor(bg);
    }
}

void QHexRenderer::drawAddress(QPainter *painter, const QRectF &linerect,
                               qsizetype line) {
    auto addr = quintptr(line * hexLineWidth()) + m_document->baseAddress();
    QString addrStr =
        QString::number(addr, 16)
            .rightJustified(this->getAddressWidth(), QLatin1Char('0'))
            .toUpper();

    auto addressrect = linerect;
    addressrect.setWidth(this->getHexColumnX());

    painter->save();
    painter->setPen(m_addressColor);
    painter->drawText(addressrect, Qt::AlignHCenter | Qt::AlignVCenter,
                      addrStr);
    painter->restore();
}

void QHexRenderer::drawHex(QPainter *painter, const QRectF &linerect,
                           const QByteArray &rawline,
                           const QVector<CellFormat> &lineFormats,
                           qsizetype line) {
    auto hexrect = linerect;
    hexrect.setX(this->getHexColumnX() + this->borderSize());
    hexrect.setWidth(this->getNCellsWidth(hexLineWidth() * 3));

    painter->save();
    painter->translate(hexrect.topLeft());

    const auto cellWidth = getCellWidth();
    const auto height = lineHeight();

    drawBackgrounds(painter, lineFormats, [this, cellWidth, height](int i) {
        return hexVisualRect(cellWidth, height, i);
    });

    drawUnderLine(painter, lineFormats,
                  [this, cellWidth, height](qreal start, qreal end) {
                      const auto startRect =
                          hexVisualRect(cellWidth, height, start);
                      const auto endRect =
                          hexVisualRect(cellWidth, height, end);
                      auto x1 = startRect.left();
                      auto x2 = endRect.right();
                      return qMakePair(x1, x2);
                  });

    GlyphRenderer::Batch batch(painter);
    for (qsizetype i = 0; i < rawline.size(); ++i) {
        const auto baseFmt = lineFormats.at(i);
        const uchar value = static_cast<uchar>(rawline.at(i));
        const QString upperHex(toHexUpper(value >> 4));
        const QString lowerHex(toHexUpper(value & 0xf));
        const auto coreRect = hexCoreRect(cellWidth, height, i);
        if (hasBookmark(line, i)) {
            batch.flush();
            applyBookmark(painter, coreRect, m_bytesColor);
        }

        const int cursorNibble = m_cursor->currentNibble();
        const auto nibbleRect =
            hexNibbleRect(cellWidth, height, i, cursorNibble);

        if (Q_UNLIKELY(drawCursor(painter, nibbleRect,
                                  cursorNibble ? upperHex : lowerHex, line, i,
                                  Areas::HexArea, &batch))) {
            if (cursorNibble) {
                drawText(painter, hexNibbleRect(cellWidth, height, i, 0),
                         lowerHex, baseFmt, &batch);
            } else {
                drawText(painter, hexNibbleRect(cellWidth, height, i, 1),
                         upperHex, baseFmt, &batch);
            }
        } else {
            drawText(painter, hexNibbleRect(cellWidth, height, i, 1), upperHex,
                     baseFmt, &batch);
            drawText(painter, hexNibbleRect(cellWidth, height, i, 0), lowerHex,
                     baseFmt, &batch);
        }
    }

    batch.flush();

    // when the cursor sits on the virtual "next byte" slot, the loop above
    // has nothing to draw. This keeps the caret visible on the trailing blank
    // slot and on the extra wrap line.
    if (m_cursor->currentColumn() == rawline.size()) {
        const auto cursorColumn = m_cursor->currentColumn();
        const auto placeholderRect = hexNibbleRect(
            cellWidth, height, cursorColumn, m_cursor->currentNibble());
        drawCursor(painter, placeholderRect, {}, line, cursorColumn,
                   Areas::HexArea);
    }

    painter->restore();
}

bool QHexRenderer::hasBookmark(qsizetype line, int column) const {
    return m_document->bookMarkExists(line * hexLineWidth() + column);
}

QHexRenderer::CellFormat
QHexRenderer::mergeCellFormat(const QVector<CellFormat> &formats) const {
    auto merged = formats.constFirst();

    for (qsizetype i = 1; i < formats.size(); ++i) {
        const auto &fmt = formats.at(i);
        if (fmt.fillBackground) {
            merged.background = fmt.background;
            merged.fillBackground = true;
        }
        merged.foreground = fmt.foreground;
        merged.underline = merged.underline || fmt.underline;
        merged.bold = merged.bold || fmt.bold;
        merged.italic = merged.italic || fmt.italic;
        merged.strikeOut = merged.strikeOut || fmt.strikeOut;
        if (fmt.outline.isValid()) {
            merged.outline = fmt.outline;
        }
    }

    return merged;
}

bool QHexRenderer::asciiCellNeedsByteFallback(
    qsizetype line, const AsciiCell &cell,
    const QVector<CellFormat> &formats) const {
    if (cell.length <= 1) {
        return false;
    }

    const bool asciiCursorVisible =
        m_cursorSync || m_selectedarea == Areas::AsciiArea;
    const auto col = m_cursor->currentColumn();
    const bool cursorInsideCell =
        asciiCursorVisible && line == m_cursor->currentLine() &&
        col >= cell.start && col < (cell.start + cell.length);

    if (cursorInsideCell) {
        // Blink-off: keep the composed glyph (emoji, etc.).
        // Blink-on: show the byte fallback for this same cell.
        return m_cursorenabled;
    }

    if (formats.isEmpty()) {
        return false;
    }

    const auto &base = formats.constFirst();
    for (qsizetype i = 1; i < formats.size(); ++i) {
        const auto &fmt = formats.at(i);
        if (fmt.fillBackground != base.fillBackground ||
            fmt.background != base.background ||
            fmt.foreground != base.foreground || fmt.outline != base.outline ||
            fmt.underline != base.underline || fmt.bold != base.bold ||
            fmt.italic != base.italic || fmt.strikeOut != base.strikeOut) {
            return true;
        }
    }

    return false;
}

QRectF QHexRenderer::byteRectAt(qreal cellWidth, qreal height,
                                int byteIndex) const {
    const auto x = byteIndex * cellWidth;
    const auto w = ((byteIndex + 1) * cellWidth) - x;
    return QRectF(x, 0, w, height);
}

void QHexRenderer::applyBookmark(QPainter *painter, const QRectF &rect,
                                 const QColor &fallbackColor) const {
    auto markColor = fallbackColor.isValid() ? fallbackColor : m_bytesColor;
    markColor.setAlpha(180);
    painter->save();
    painter->setPen(QPen(markColor, 1, Qt::DotLine));
    painter->setBrush(Qt::NoBrush);
    painter->drawRect(rect);
    painter->restore();
}

void QHexRenderer::drawText(QPainter *painter, const QRectF &rect,
                            const QString &text, const CellFormat &fmt,
                            GlyphRenderer::Batch *batch) const {
    QFont font = painter->font();
    font.setBold(fmt.bold);
    font.setItalic(fmt.italic);
    font.setStrikeOut(fmt.strikeOut);
    font.setUnderline(false);

    auto displayText = text;
    const bool singleCodepoint =
        text.size() == 1 ||
        (text.size() == 2 && text.front().isHighSurrogate() &&
         text.back().isLowSurrogate());
    QRawFont rawFont;
    char32_t codepoint = 0;
    if (singleCodepoint) {
        codepoint = text.size() == 1
                        ? text.front().unicode()
                        : QChar::surrogateToUcs4(text.front(), text.back());
        if (QChar::isPrint(codepoint)) {
            rawFont = m_glyphRenderer.fontForCharacter(font, codepoint);
        }
        if (!rawFont.isValid()) {
            codepoint = HEX_UNPRINTABLE_CHAR;
            rawFont = m_glyphRenderer.fontForCharacter(font, codepoint);
            displayText = QString(HEX_UNPRINTABLE_CHAR);
        }
    }

    const GlyphStyle style{fmt.foreground, fmt.outline, fmt.strikeOut};
    if (batch && rawFont.isValid() &&
        m_glyphRenderer.queueGlyph(*batch, rect, rawFont, codepoint, style)) {
        return;
    }
    if (batch) {
        batch->flush();
    }

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setRenderHint(QPainter::TextAntialiasing);
    if (rawFont.isValid()) {
        m_glyphRenderer.drawGlyph(painter, rect, rawFont, codepoint, style);
        painter->restore();
        return;
    }

    QTextLayout layout(displayText, font);
    QVector<QTextLayout::FormatRange> formats;
    QTextLayout::FormatRange range;
    range.start = 0;
    range.length = layout.text().length();
    range.format.setFont(font);
    range.format.setForeground(fmt.foreground);

    if (fmt.outline.isValid()) {
        range.format.setTextOutline(
            QPen(fmt.outline, CONTRASTING_COLOR_BORDER));
    }
    formats.append(range);
    layout.setFormats(formats);

    QTextOption option;
    option.setAlignment(Qt::AlignLeft | Qt::AlignTop);
    layout.setTextOption(option);

    layout.beginLayout();
    layout.createLine();
    layout.endLayout();

    QRectF textRect = layout.boundingRect();
    qreal x = rect.x() + (rect.width() - textRect.width()) / 2.0;
    qreal y = rect.y() + (rect.height() - textRect.height()) / 2.0;
    layout.draw(painter, QPointF(x, y));
    painter->restore();
}

void QHexRenderer::drawBackgrounds(
    QPainter *painter, const QVector<CellFormat> &formats,
    const std::function<QRectF(int)> &rectAt) const {
    for (qsizetype i = 0; i < formats.size(); ++i) {
        if (formats.at(i).fillBackground) {
            painter->fillRect(rectAt(i), formats.at(i).background);
        }
    }
    painter->save();
    painter->setBrush(Qt::NoBrush);
    // Outline continuous color regions, avoiding a grid around every byte.
    for (qsizetype i = 0; i < formats.size();) {
        const auto &fmt = formats.at(i);
        if (!fmt.backgroundOutline.isValid()) {
            ++i;
            continue;
        }
        const auto end = formatRunEnd(formats, i, [&](const auto &next) {
            return next.background == fmt.background &&
                   next.backgroundOutline == fmt.backgroundOutline;
        });
        bool hasUnderline = false;
        for (auto column = i; column <= end; ++column) {
            hasUnderline = hasUnderline || formats.at(column).underline;
        }
        painter->setPen(QPen(fmt.backgroundOutline, 1));
        const auto rect =
            rectAt(i).united(rectAt(end)).adjusted(0.5, 0.5, -0.5, -0.5);
        if (hasUnderline) {
            // Keep a clear gap above the entire underline stroke (including
            // its contrast outline), and leave the bottom of the frame open.
            const auto bottom =
                qMax(rect.top(), underlinePosition(lineHeight()) -
                                     UNDERLINE_OUTLINE_WIDTH / 2 - 1.5);
            QPainterPath path;
            path.moveTo(rect.left(), bottom);
            path.lineTo(rect.topLeft());
            path.lineTo(rect.topRight());
            path.lineTo(rect.right(), bottom);
            painter->drawPath(path);
        } else {
            painter->drawRect(rect);
        }
        i = end + 1;
    }
    painter->restore();
}

void QHexRenderer::drawUnderLine(
    QPainter *painter, const QVector<CellFormat> &lineFormats,
    const std::function<QPair<qreal, qreal>(qreal, qreal)> &fn) {
    const auto underlineY = underlinePosition(lineHeight());
    const auto count = lineFormats.size();
    for (qsizetype i = 0; i < count;) {
        const auto fmt = lineFormats.at(i);
        if (!fmt.underline) {
            ++i;
            continue;
        }

        const QColor color = fmt.outline;
        qsizetype start = i;
        const auto end = formatRunEnd(lineFormats, i, [&](const auto &next) {
            return next.underline && next.outline == color &&
                   next.foreground == fmt.foreground &&
                   next.underlineOpacity == fmt.underlineOpacity;
        });

        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        const auto opacity = fmt.underlineOpacity / 255.0;
        const auto [startX, endX] = fn(start, end);
        QPainterPath linePath;
        linePath.moveTo(startX, underlineY);
        linePath.lineTo(endX, underlineY);

        if (color.isValid()) {
            // outline
            QPainterPathStroker stroker;
            stroker.setWidth(UNDERLINE_OUTLINE_WIDTH);
            painter->fillPath(stroker.createStroke(linePath),
                              withOpacity(color, opacity));
        }
        painter->setPen(
            QPen(withOpacity(fmt.foreground, opacity), UNDERLINE_WIDTH));
        painter->drawPath(linePath);
        painter->restore();
        i = end + 1;
    }
}

bool QHexRenderer::cursorSync() const { return m_cursorSync; }

void QHexRenderer::setCursorSync(bool newCursorSync) {
    if (m_cursorSync == newCursorSync) {
        return;
    }
    m_cursorSync = newCursorSync;
    Q_EMIT sigOnRepaintRequested();
}

void QHexRenderer::drawString(QPainter *painter, const QRectF &linerect,
                              const QByteArray &rawline,
                              const QVector<CellFormat> &lineFormats,
                              qsizetype line) {
    auto asciirect = linerect;
    asciirect.setX(this->getAsciiColumnX() + this->borderSize());
    asciirect.setWidth(this->getNCellsWidth(hexLineWidth()));

    painter->save();
    painter->translate(asciirect.topLeft());

    const auto cells = buildAsciiCells(line, rawline);
    const auto cellWidth = getCellWidth();
    const auto height = lineHeight();

    drawBackgrounds(painter, lineFormats, [this, cellWidth, height](int i) {
        return byteRectAt(cellWidth, height, i);
    });

    drawUnderLine(painter, lineFormats, [this](qreal start, qreal end) {
        const auto cellWidth = getCellWidth();
        const auto startX = start * cellWidth;
        const auto endX = (end + 1) * cellWidth;
        return qMakePair(startX, endX);
    });

    GlyphRenderer::Batch batch(painter);
    for (const auto &cell : cells) {
        const auto fmts = lineFormats.sliced(cell.start, cell.length);
        const auto startX = cell.start * cellWidth;
        const auto width = cell.length * cellWidth;
        const QRectF cellRect(startX, 0, width, height);

        if (asciiCellNeedsByteFallback(line, cell, fmts)) {
            for (qsizetype i = 0; i < cell.length; ++i) {
                const auto &fmt = fmts.at(i);
                const qsizetype col = cell.start + i;
                auto r = byteRectAt(cellWidth, height, col);
                if (hasBookmark(line, col)) {
                    batch.flush();
                    applyBookmark(painter, r, fmt.foreground);
                }

                drawCursorBlock(painter, r, cell, line, col, fmt, batch);
            }

            continue;
        }

        for (qsizetype i = 0; i < cell.length; ++i) {
            const qsizetype col = cell.start + i;
            if (!hasBookmark(line, col)) {
                continue;
            }
            auto byteRect = byteRectAt(cellWidth, height, col);
            batch.flush();
            applyBookmark(painter, byteRect, fmts.at(i).foreground);
        }

        drawCursorBlock(painter, cellRect, cell, line, -1,
                        mergeCellFormat(fmts), batch);
    }

    batch.flush();

    // when the cursor sits on the virtual "next byte" slot, the loop above
    // has nothing to draw. This keeps the caret visible on the trailing blank
    // slot and on the extra wrap line.
    if (line >= documentLastLine() &&
        m_cursor->currentColumn() >= documentLastColumn()) {
        const auto cursorColumn = m_cursor->currentColumn();
        const auto placeholderRect =
            byteRectAt(cellWidth, height, cursorColumn);
        drawCursor(painter, placeholderRect, {}, line, cursorColumn,
                   Areas::AsciiArea);
    }

    painter->restore();
}

void QHexRenderer::drawHeader(QPainter *painter) {
    QRect rect = QRect(0, 0, this->getEndColumnX(),
                       this->headerLineCount() * this->lineHeight());

    auto len = this->hexLineWidth();
    QString hexheader;
    hexheader.reserve(len * 3);
    for (int i = 0; i < len; i++) {
        hexheader.append(toHexUpper(i >> 4));
        hexheader.append(toHexUpper(i & 0xf));
        hexheader.append(' ');
    }

    auto font = painter->font();
    auto space = QFontMetricsF(font).horizontalAdvance(' ') / 2;

    QRect addressrect = rect;
    addressrect.setWidth(this->getHexColumnX());

    QRect hexrect = rect;

    hexrect.setX(m_addressVisible
                     ? (this->getHexColumnX() + this->borderSize() + space)
                     : this->borderSize());
    hexrect.setWidth(this->getNCellsWidth(hexLineWidth() * 3));

    QRect asciirect = rect;
    asciirect.setX(this->getAsciiColumnX());
    asciirect.setWidth(this->getEndColumnX() - this->getAsciiColumnX());

    painter->save();
    painter->setPen(m_headerColor);

    if (m_addressVisible) {
        painter->drawText(addressrect, Qt::AlignHCenter | Qt::AlignVCenter,
                          QStringLiteral("Offset"));
    }

    // align left for maximum consistency with drawHex() which prints from the
    // left. so hex and positions are aligned vertically
    painter->drawText(hexrect, Qt::AlignLeft | Qt::AlignVCenter, hexheader);

    if (m_asciiVisible) {
        painter->drawText(asciirect, Qt::AlignHCenter | Qt::AlignVCenter,
                          stringEncodingName());
    }
    painter->restore();
}

void QHexRenderer::drawCursorBlock(QPainter *painter, const QRectF &cursorRect,
                                   const AsciiCell &cell, qsizetype line,
                                   int col, const CellFormat &fmt,
                                   GlyphRenderer::Batch &batch) const {
    const auto text =
        cell.length == 1 || col < 0 ? cell.text : QString(HEX_UNPRINTABLE_CHAR);
    const auto column = cell.length == 1 ? cell.start : col;
    if (column < 0 || !drawCursor(painter, cursorRect, text, line, column,
                                  Areas::AsciiArea, &batch)) {
        drawText(painter, cursorRect, text, fmt, &batch);
    }
}

bool QHexRenderer::drawCursor(QPainter *painter, const QRectF &cursorRect,
                              const QString &cursorText, qsizetype line,
                              int col, Areas area,
                              GlyphRenderer::Batch *batch) const {
    if (!m_cursorenabled || !m_cursor) {
        return false;
    }

    if (!m_cursorSync && m_selectedarea != area) {
        return false;
    }

    if (line != m_cursor->currentLine() || col != m_cursor->currentColumn()) {
        return false;
    }

    if (batch) {
        batch->flush();
    }
    drawCursor(painter, cursorRect, cursorText);
    return true;
}

void QHexRenderer::drawCursor(QPainter *painter, const QRectF &cursorRect,
                              const QString &cursorText) const {
    const auto height = lineHeight();
    painter->save();
    const qreal underlineY = underlinePosition(height);
    painter->fillRect(cursorRect, m_bytesColor);
    drawText(painter, cursorRect, cursorText, {m_bytesBackground});
    if (m_cursor->insertionMode() != QHexCursor::OverwriteMode) {
        QPen pen(m_bytesBackground, 1);
        painter->setPen(pen);
        painter->drawLine(QPointF(cursorRect.left(), underlineY),
                          QPointF(cursorRect.right(), underlineY));
    }
    painter->restore();
}

void QHexRenderer::setBorderColor(const QColor &newBorderColor) {
    m_borderColor = newBorderColor;
}

QColor QHexRenderer::borderColor() const { return m_borderColor; }

QHexCursor *QHexRenderer::cursor() const { return m_cursor; }

void QHexRenderer::setCursor(QHexCursor *newCursor) { m_cursor = newCursor; }

QColor QHexRenderer::bytesColor() const { return m_bytesColor; }

void QHexRenderer::setBytesColor(const QColor &newBytesColor) {
    m_bytesColor = newBytesColor;
}

QColor QHexRenderer::selectionColor() const { return m_selectionColor; }

void QHexRenderer::setSelectionColor(const QColor &newSelectionColor) {
    m_selectionColor = newSelectionColor;
}

QColor QHexRenderer::selBackgroundColor() const { return m_selBackgroundColor; }

void QHexRenderer::setSelBackgroundColor(const QColor &newSelBackgroundColor) {
    m_selBackgroundColor = newSelBackgroundColor;
}

QColor QHexRenderer::bytesAlterBackground() const {
    return m_bytesAlterBackground;
}

void QHexRenderer::setBytesAlterBackground(
    const QColor &newBytesAlterBackground) {
    m_bytesAlterBackground = newBytesAlterBackground;
}

QColor QHexRenderer::bytesBackground() const { return m_bytesBackground; }

void QHexRenderer::setBytesBackground(const QColor &newBytesBackground) {
    m_bytesBackground = newBytesBackground;
}

QColor QHexRenderer::addressColor() const { return m_addressColor; }

void QHexRenderer::setAddressColor(const QColor &newAddressColor) {
    m_addressColor = newAddressColor;
}

QColor QHexRenderer::headerColor() const { return m_headerColor; }

void QHexRenderer::setHeaderColor(const QColor &newHeaderColor) {
    m_headerColor = newHeaderColor;
}

qreal QHexRenderer::metadataOpacity() const { return 1; }

void QHexRenderer::applyLineFormats(qsizetype, QVector<CellFormat> &) const {}

void QHexRenderer::copyVisualState(const QHexRenderer &other) {
    m_selectedarea = other.m_selectedarea;
    m_cursorenabled = other.m_cursorenabled;
    m_asciiVisible = other.m_asciiVisible;
    m_addressVisible = other.m_addressVisible;
    m_headerVisible = other.m_headerVisible;
    m_cursorSync = other.m_cursorSync;
    m_stringEncoding = other.m_stringEncoding;
    m_headerColor = other.m_headerColor;
    m_addressColor = other.m_addressColor;
    m_bytesBackground = other.m_bytesBackground;
    m_bytesAlterBackground = other.m_bytesAlterBackground;
    m_bytesColor = other.m_bytesColor;
    m_selectionColor = other.m_selectionColor;
    m_selBackgroundColor = other.m_selBackgroundColor;
    m_borderColor = other.m_borderColor;
    m_lineCaches.setMaxCost(other.m_lineCaches.maxCost());
}

qreal QHexRenderer::textMargin() const {
    return (getAddressWidth() + 5) * getCellWidth();
}

qreal QHexRenderer::textColumnWidth() const {
    // Reserve space between adjacent byte labels without shrinking the glyphs.
    return getCellWidth() * 1.15;
}

void QHexRenderer::layoutText(QSize size, qsizetype offset, bool invalidate) {
    const auto cols =
        qMax(1, int((size.width() - textMargin()) / textColumnWidth()));
    const auto page = qMax(1, int(size.height() / lineHeight()));
    auto row = m_textLayout.rowAt(offset);
    const auto &rows = m_textLayout.rows();
    if (invalidate || cols != m_textColumns || page != m_textPage || row < 0 ||
        (row + page >= rows.size() &&
         rows.last().end() < m_document->length()) ||
        (row <= page && rows.first().offset > 0)) {
        if (invalidate || cols != m_textColumns) {
            m_textLayout = TextLayout();
        }
        m_textColumns = cols;
        m_textPage = page;
        m_textLayout.build(m_document,
                           TextCodec::resolve(m_document, m_stringEncoding),
                           offset, cols, page + 2);
        row = m_textLayout.rowAt(offset);
    }
    m_firstTextRow = qBound(0, row, qMax(0, int(rows.size()) - page));
}

qsizetype QHexRenderer::textHit(const QPoint &point) const {
    const auto &rows = m_textLayout.rows();
    const auto index =
        qBound(0, m_firstTextRow + int(qFloor(point.y() / lineHeight())),
               int(rows.size()) - 1);
    return rows.at(index).hit(
        int((point.x() - textMargin()) / textColumnWidth()));
}

QRectF QHexRenderer::textCaret(qsizetype offset) const {
    const auto index = m_textLayout.rowAt(offset);
    if (index < 0) {
        return {};
    }
    const auto span = m_textLayout.rows().at(index).spanAt(offset);
    const auto unit = textColumnWidth();
    const auto height = lineHeight();
    return QRectF(textMargin() + span.column * unit,
                  (index - m_firstTextRow) * height, span.columns * unit,
                  height);
}

void QHexRenderer::renderText(QPainter *painter) {
    painter->fillRect(painter->viewport(), m_bytesBackground);
    const auto &rows = m_textLayout.rows();
    const auto margin = textMargin();
    const auto height = lineHeight();
    const auto digits = getAddressWidth();
    const auto unit = getCellWidth();
    const auto divider = margin - unit;
    const QRectF address(unit, 0, digits * unit, height);
    const QRectF indicator(address.right(), 0, divider - address.right(),
                           height);
    painter->setPen(m_borderColor);
    painter->drawLine(
        QLineF(divider, 0, divider, painter->viewport().height()));
    for (int i = m_firstTextRow;
         i < rows.size() && i <= m_firstTextRow + m_textPage; ++i) {
        const auto &row = rows.at(i);
        painter->save();
        painter->translate(0, (i - m_firstTextRow) * height);
        painter->setPen(m_addressColor);
        auto label = QStringLiteral("%1")
                         .arg(m_document->baseAddress() + quintptr(row.offset),
                              digits, 16, QLatin1Char('0'))
                         .toUpper();
        painter->drawText(address, Qt::AlignVCenter | Qt::AlignLeft, label);
        painter->drawText(indicator, Qt::AlignCenter,
                          row.continuation ? QStringLiteral("↪")
                                           : QStringLiteral("-"));
        painter->translate(margin, 0);
        drawTextRow(painter, row);
        painter->restore();
    }
    if (m_cursorenabled) {
        auto rect = textCaret(m_cursor->position().offset());
        if (rect.isValid()) {
            if (m_cursor->insertionMode() == QHexCursor::InsertMode) {
                rect.setWidth(2);
            } else {
                rect.setTop(rect.bottom() - 2);
            }
            painter->fillRect(rect, m_bytesColor);
        }
    }
}

namespace {
QString controlLabel(QChar symbol) {
    static const auto Names =
        QStringLiteral(
            "NUL SOH STX ETX EOT ENQ ACK BEL BS TAB LF VT FF CR SO SI "
            "DLE DC1 DC2 DC3 DC4 NAK SYN ETB CAN EM SUB ESC FS GS RS US")
            .split(QLatin1Char(' '));
    if (symbol.unicode() >= 0x80 && symbol.unicode() <= 0x9f) {
        static const auto C1Names =
            QStringLiteral(
                "PAD HOP BPH NBH IND NEL SSA ESA HTS HTJ VTS PLD PLU RI SS2 "
                "SS3 "
                "DCS PU1 PU2 STS CCH MW SPA EPA SOS SGC SCI CSI ST OSC PM APC")
                .split(QLatin1Char(' '));
        return C1Names.at(symbol.unicode() - 0x80);
    }
    if (symbol.unicode() == 0x2421) {
        return QStringLiteral("DEL");
    }
    const auto index = symbol.unicode() - 0x2400;
    if (index < 0 || index >= Names.size()) {
        return {};
    }
    return Names.at(index);
}
} // namespace

void QHexRenderer::drawTextRow(QPainter *painter, const TextLayout::Row &row) {
    const auto width = hexLineWidth();
    const auto unit = textColumnWidth();
    const auto height = lineHeight();
    QVector<CellFormat> formats;
    QVector<QRectF> rects;

    struct TextPart {
        QString text;
        TextLayout::Marker marker;
    };

    QVector<TextPart> parts;
    qsizetype cachedLine = -1;
    QVector<CellFormat> lineFormats;
    for (const auto &cell : row.cells) {
        // CRLF is one editing unit but its two visible controls may carry
        // different metadata.
        const bool pair = cell.newline && cell.text.size() == 2;
        const int count = cell.split ? cell.length : pair ? 2 : 1;
        for (int i = 0; i < count; ++i) {
            const auto offset = cell.offset + i * (cell.length / count);
            const auto line = offset / width;
            if (line != cachedLine) {
                lineFormats = buildUpLineFormats(line, m_bytesBackground);
                cachedLine = line;
            }
            formats.append(lineFormats.at(offset % width));
            const int span = cell.columns / count;
            rects.append(QRectF((cell.column + i * span) * unit, 0, span * unit,
                                height));
            auto text = cell.split ? QStringLiteral(".")
                        : pair     ? QString(cell.text.at(i))
                                   : cell.text;
            if (cell.marker == TextLayout::Marker::Control) {
                text = controlLabel(text.front());
            }
            parts.append(TextPart{text, cell.marker});
        }
    }
    drawBackgrounds(painter, formats, [&rects](int i) { return rects.at(i); });
    drawUnderLine(painter, formats, [&rects](qreal first, qreal last) {
        return qMakePair(rects.at(int(first)).left(),
                         rects.at(int(last)).right());
    });
    const bool dark = m_bytesBackground.lightnessF() < 0.5;
    const QColor markerBackground = dark ? Qt::white : Qt::black;
    CellFormat controlFormat;
    controlFormat.foreground = dark ? Qt::black : Qt::white;
    GlyphRenderer::Batch batch(painter);
    for (int i = 0; i < formats.size(); ++i) {
        const auto &part = parts.at(i);
        const auto &rect = rects.at(i);
        if (part.marker == TextLayout::Marker::None) {
            drawText(painter, rect, part.text, formats.at(i), &batch);
            continue;
        }
        batch.flush();
        painter->save();
        // Leave selection and metadata visible around the inverted label.
        const bool control = part.marker == TextLayout::Marker::Control;
        const auto gap = unit * 0.16 + (control ? 0 : 0.5);
        const auto box =
            rect.adjusted(gap, height * 0.18, -gap, -height * 0.18);
        const auto &markerFormat = control ? controlFormat : formats.at(i);
        if (control) {
            painter->setPen(Qt::NoPen);
            painter->setBrush(markerBackground);
        } else {
            if (markerFormat.outline.isValid()) {
                painter->setPen(
                    QPen(markerFormat.outline, MARKER_FRAME_OUTLINE_WIDTH));
                painter->setBrush(Qt::NoBrush);
                painter->setRenderHint(QPainter::Antialiasing);
                painter->drawRoundedRect(box, 1.5, 1.5);
            }
            painter->setPen(QPen(markerFormat.foreground, MARKER_FRAME_WIDTH));
            painter->setBrush(Qt::NoBrush);
        }
        painter->setRenderHint(QPainter::Antialiasing);
        painter->drawRoundedRect(box, 1.5, 1.5);
        painter->translate(box.center());
        painter->scale(part.text.size() == 2 ? 0.69 : 0.51, 0.72);
        const auto left = -unit * part.text.size() / 2;
        for (int j = 0; j < part.text.size(); ++j) {
            const QRectF letter(left + j * unit, -height / 2, unit, height);
            drawText(painter, letter, QString(part.text.at(j)), markerFormat);
        }
        painter->restore();
    }
    batch.flush();
}
