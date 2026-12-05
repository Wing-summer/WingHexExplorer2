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

#ifndef GLYPHRENDERER_H
#define GLYPHRENDERER_H

#include <optional>

#include <QCache>
#include <QColor>
#include <QFont>
#include <QGlyphRun>
#include <QHash>
#include <QPainterPath>
#include <QPair>
#include <QPointF>
#include <QRawFont>
#include <QRectF>
#include <QSizeF>
#include <QStringList>
#include <QVarLengthArray>

class QPainter;

struct GlyphStyle {
    QColor foreground;
    QColor outline;
    bool strikeOut = false;
};

// Isolated glyphs for binary-data previews, not natural-language text layout.
// Owned by a GUI-thread view/delegate; QRawFont caches stay on that thread.
class GlyphRenderer {
public:
    // Flush before changing painter state or interleaving other drawing.
    class Batch {
        Q_DISABLE_COPY_MOVE(Batch)

    public:
        explicit Batch(QPainter *painter);

        void flush();

    private:
        friend class GlyphRenderer;

        void addGlyph(const QRawFont &font, quint32 index,
                      const QPointF &origin, const QRectF &bounds,
                      const QColor &foreground);
        void addOutline(const QPainterPath &outline, const QPointF &origin,
                        const GlyphStyle &style);

        QPainter *m_painter;
        bool m_enabled;
        QRawFont m_font;
        QColor m_foreground;
        QColor m_outlineColor;
        qreal m_right = 0;
        QVarLengthArray<quint32, 64> m_indexes;
        QVarLengthArray<QPointF, 64> m_positions;
        QVarLengthArray<QPainterPath, 64> m_paths;
    };

    void clearCache();
    QRawFont fontForCharacter(const QFont &font, char32_t codepoint) const;
    QSizeF glyphSize(const QRawFont &font, char32_t codepoint) const;
    bool queueGlyph(Batch &batch, const QRectF &rect, const QRawFont &font,
                    char32_t codepoint, const GlyphStyle &style) const;
    void drawGlyph(QPainter *painter, const QRectF &rect, const QRawFont &font,
                   char32_t codepoint, const GlyphStyle &style) const;

private:
    struct CellFonts {
        QHash<QString, QRawFont> families;
        QCache<quint32, QRawFont> characters{1024};
    };

    using GlyphKey = QPair<QRawFont, quint32>;

    struct PreparedGlyph {
        QGlyphRun run;
        QSizeF size;
        QRectF bounds;
        std::optional<quint32> singleIndex;
        qreal baselineOffset = 0;

        inline QPointF origin(const QRectF &rect) const {
            return {rect.center().x() - size.width() / 2,
                    rect.center().y() + baselineOffset};
        }
    };

    const PreparedGlyph &prepareGlyph(const GlyphKey &key) const;
    QPainterPath glyphOutline(const GlyphKey &key, const QGlyphRun &run) const;

    mutable QCache<GlyphKey, PreparedGlyph> m_glyphs{2048};
    // Budgeted by path elements plus per-entry overhead, including empty paths.
    mutable QCache<GlyphKey, QPainterPath> m_outlines{32 * 1024};
    mutable QCache<QString, CellFonts> m_cellFonts{8};
    mutable QHash<int, QStringList> m_scriptFamilies;
};

#endif // GLYPHRENDERER_H
