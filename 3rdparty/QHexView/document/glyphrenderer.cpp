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

#include "glyphrenderer.h"

#include <utility>

#include <QFontDatabase>
#include <QList>
#include <QPaintEngine>
#include <QPainter>
#include <QTransform>

namespace {
constexpr qreal OutlineWidth = 0.35;
constexpr qsizetype OutlineEntryCost = 16;
// Keep separate antialiased coverage at the edges of adjacent glyphs.
constexpr qreal GlyphGap = 1;
} // namespace

GlyphRenderer::Batch::Batch(QPainter *painter) : m_painter(painter) {
    const auto transform = painter->deviceTransform();
    const auto *engine = painter->paintEngine();
    m_enabled =
        engine && engine->type() == QPaintEngine::Raster &&
        painter->compositionMode() == QPainter::CompositionMode_SourceOver &&
        painter->opacity() == 1 && transform.type() <= QTransform::TxScale &&
        transform.m11() >= 1 && transform.m22() >= 1;
}

void GlyphRenderer::Batch::flush() {
    if (m_paths.isEmpty() && m_indexes.isEmpty()) {
        return;
    }

    m_painter->save();
    m_painter->setRenderHint(QPainter::Antialiasing);
    m_painter->setRenderHint(QPainter::TextAntialiasing);
    if (m_paths.isEmpty()) {
        QGlyphRun run;
        run.setRawFont(m_font);
        run.setRawData(m_indexes.constData(), m_positions.constData(),
                       m_indexes.size());
        m_painter->setPen(m_foreground);
        m_painter->drawGlyphRun(QPointF(), run);
    } else {
        m_painter->setPen(QPen(m_outlineColor, OutlineWidth));
        m_painter->setBrush(m_foreground);
        // Paint each outline independently so the rasterizer keeps its
        // original coverage and compositing order.
        for (const auto &path : std::as_const(m_paths)) {
            m_painter->drawPath(path);
        }
    }
    m_painter->restore();
    m_paths.clear();
    m_indexes.clear();
    m_positions.clear();
}

void GlyphRenderer::Batch::addGlyph(const QRawFont &font, quint32 index,
                                    const QPointF &origin, const QRectF &bounds,
                                    const QColor &foreground) {
    const auto left = origin.x() + bounds.left();
    if (!m_paths.isEmpty() || (!m_indexes.isEmpty() &&
                               (font != m_font || foreground != m_foreground ||
                                left < m_right + GlyphGap))) {
        flush();
    }
    if (m_indexes.isEmpty()) {
        m_font = font;
        m_foreground = foreground;
    }
    m_right = origin.x() + bounds.right();
    m_indexes.append(index);
    m_positions.append(origin);
}

void GlyphRenderer::Batch::addOutline(const QPainterPath &outline,
                                      const QPointF &origin,
                                      const GlyphStyle &style) {
    if (!m_indexes.isEmpty() || m_paths.size() == m_paths.capacity() ||
        (!m_paths.isEmpty() && (style.foreground != m_foreground ||
                                style.outline != m_outlineColor))) {
        flush();
    }
    if (m_paths.isEmpty()) {
        m_foreground = style.foreground;
        m_outlineColor = style.outline;
    }
    m_paths.append(outline.translated(origin));
}

void GlyphRenderer::clearCache() {
    m_outlines.clear();
    m_glyphs.clear();
    m_cellFonts.clear();
    m_scriptFamilies.clear();
}

QRawFont GlyphRenderer::fontForCharacter(const QFont &font,
                                         char32_t codepoint) const {
    const auto key = font.key();
    auto *fonts = m_cellFonts.object(key);
    if (!fonts) {
        fonts = new CellFonts;
        fonts->families.insert(QString(), QRawFont::fromFont(font));
        m_cellFonts.insert(key, fonts);
    }
    if (auto *cached = fonts->characters.object(codepoint)) {
        return *cached;
    }

    auto rawFont = fonts->families.value(QString());
    if (!rawFont.supportsCharacter(codepoint)) {
        rawFont = {};
        const auto script = QChar::script(codepoint);
        auto families = m_scriptFamilies.constFind(script);
        if (families == m_scriptFamilies.cend()) {
            QStringList candidates;
            // Qt exposes writing systems rather than a script-to-family API.
            // Derive the preferred groups from its Unicode sample strings.
            if (script != QChar::Script_Common &&
                script != QChar::Script_Inherited &&
                script != QChar::Script_Unknown) {
                for (auto system : QFontDatabase::writingSystems()) {
                    const auto sample =
                        QFontDatabase::writingSystemSample(system);
                    for (auto character : sample.toUcs4()) {
                        if (QChar::script(character) == script) {
                            candidates.append(QFontDatabase::families(system));
                            break;
                        }
                    }
                }
            }
            candidates.append(QFontDatabase::families());
            candidates.removeDuplicates();
            m_scriptFamilies.insert(script, candidates);
            families = m_scriptFamilies.constFind(script);
        }
        auto candidates = font.families();
        candidates.append(
            QFontDatabase::applicationFallbackFontFamilies(script));
        candidates.append(*families);
        for (const auto &family : candidates) {
            auto candidate = fonts->families.constFind(family);
            if (candidate == fonts->families.cend()) {
                auto fallback = font;
                fallback.setFamily(family);
                fallback.setStyleName(QString());
                fonts->families.insert(family, QRawFont::fromFont(fallback));
                candidate = fonts->families.constFind(family);
            }
            if (candidate->supportsCharacter(codepoint)) {
                rawFont = *candidate;
                break;
            }
        }
    }
    // Cache misses too: unsupported characters in binary data are common.
    fonts->characters.insert(codepoint, new QRawFont(rawFont));
    return rawFont;
}

const GlyphRenderer::PreparedGlyph &
GlyphRenderer::prepareGlyph(const GlyphKey &key) const {
    if (const auto *cached = m_glyphs.object(key)) {
        return *cached;
    }

    const auto &font = key.first;
    const auto codepoint = char32_t(key.second);
    const auto indexes =
        font.glyphIndexesForString(QString::fromUcs4(&codepoint, 1));
    const auto advances = font.advancesForGlyphIndexes(indexes);
    QList<QPointF> positions;
    positions.reserve(advances.size());
    auto *glyph = new PreparedGlyph;
    QPointF advance;
    for (const auto &offset : advances) {
        positions.append(advance);
        advance += offset;
    }
    if (indexes.size() == 1 && positions.size() == 1) {
        glyph->singleIndex = indexes.constFirst();
        glyph->bounds = font.boundingRect(*glyph->singleIndex);
    }

    glyph->run.setRawFont(font);
    glyph->run.setGlyphIndexes(indexes);
    glyph->run.setPositions(positions);
    glyph->size = QSizeF(advance.x(), font.ascent() + font.descent());
    glyph->baselineOffset = (font.ascent() - font.descent()) / 2;
    m_glyphs.insert(key, glyph);
    return *glyph;
}

QSizeF GlyphRenderer::glyphSize(const QRawFont &font,
                                char32_t codepoint) const {
    if (!font.isValid()) {
        return {0, 0};
    }
    return prepareGlyph({font, quint32(codepoint)}).size;
}

QPainterPath GlyphRenderer::glyphOutline(const GlyphKey &key,
                                         const QGlyphRun &run) const {
    if (const auto *cached = m_outlines.object(key)) {
        return *cached;
    }

    const auto indexes = run.glyphIndexes();
    const auto positions = run.positions();
    QPainterPath path;
    for (qsizetype i = 0; i < indexes.size(); ++i) {
        path.addPath(
            key.first.pathForGlyph(indexes.at(i)).translated(positions.at(i)));
    }
    const auto cost = OutlineEntryCost + path.elementCount();
    if (cost <= m_outlines.maxCost()) {
        m_outlines.insert(key, new QPainterPath(path), cost);
    }
    return path;
}

bool GlyphRenderer::queueGlyph(Batch &batch, const QRectF &rect,
                               const QRawFont &font, char32_t codepoint,
                               const GlyphStyle &style) const {
    if (!batch.m_enabled || style.strikeOut ||
        style.foreground.alpha() != 255 ||
        (style.outline.isValid() && style.outline.alpha() != 255)) {
        return false;
    }

    const GlyphKey key{font, quint32(codepoint)};
    const auto &glyph = prepareGlyph(key);
    const auto origin = glyph.origin(rect);
    if (style.outline.isValid()) {
        const auto outline = glyphOutline(key, glyph.run);
        if (!outline.isEmpty()) {
            batch.addOutline(outline, origin, style);
            return true;
        }
    }

    if (!glyph.singleIndex) {
        return false;
    }
    batch.addGlyph(font, *glyph.singleIndex, origin, glyph.bounds,
                   style.foreground);
    return true;
}

void GlyphRenderer::drawGlyph(QPainter *painter, const QRectF &rect,
                              const QRawFont &font, char32_t codepoint,
                              const GlyphStyle &fmt) const {
    if (!font.isValid()) {
        return;
    }
    const GlyphKey key{font, quint32(codepoint)};
    const auto &glyph = prepareGlyph(key);
    const auto width = glyph.size.width();
    const auto origin = glyph.origin(rect);
    if (fmt.outline.isValid()) {
        const auto outline = glyphOutline(key, glyph.run);
        // Bitmap and color fonts can require painting the native glyph run.
        if (!outline.isEmpty()) {
            auto path = outline.translated(origin);
            if (fmt.strikeOut) {
                path.addRect(origin.x(), origin.y() - font.ascent() / 3, width,
                             font.lineThickness());
            }
            painter->setPen(QPen(fmt.outline, OutlineWidth));
            painter->setBrush(fmt.foreground);
            painter->drawPath(path);
            return;
        }
    }

    painter->setPen(fmt.foreground);
    if (fmt.strikeOut) {
        auto run = glyph.run;
        run.setStrikeOut(true);
        painter->drawGlyphRun(origin, run);
    } else {
        painter->drawGlyphRun(origin, glyph.run);
    }
}
