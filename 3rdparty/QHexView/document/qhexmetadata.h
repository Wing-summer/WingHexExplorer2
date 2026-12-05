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

#ifndef QHEXMETADATA_H
#define QHEXMETADATA_H

#include <optional>

#include <QColor>
#include <QList>
#include <QObject>
#include <QString>
#include <QUndoStack>
#include <QVector>

#include "qhexregionobject.h"

struct QHexMetadataItem final : QHexRegionObject<qsizetype, QHexMetadataItem> {
    QColor foreground, background;
    QString comment;

    inline QHexMetadataItem() {
        this->begin = -1;
        this->end = -1;
    }

    explicit inline QHexMetadataItem(qsizetype begin, qsizetype end,
                                     const QColor &foreground,
                                     const QColor &background,
                                     const QString &comment)
        : foreground(foreground), background(background), comment(comment) {
        this->begin = begin;
        this->end = end;
    }

    inline bool hasSamePayload(const QHexMetadataItem &item) const {
        return foreground == item.foreground && background == item.background &&
               comment == item.comment;
    }

    // added by wingsummer
    inline bool operator==(const QHexMetadataItem &item) const {
        return begin == item.begin && end == item.end && hasSamePayload(item);
    }
};

// only for rendering
struct QHexLineMetadataItem {
    qsizetype start = -1, length = 0;
    QColor foreground, background;
    QString comment;
    QHexMetadataItem *parent = nullptr;
};

typedef QList<QHexLineMetadataItem> QHexLineMetadata;

class QHexMetadata : public QObject {
    Q_OBJECT

public:
    struct MetaInfo final : QHexRegionObject<qsizetype, MetaInfo> {
        QColor foreground;
        QColor background;
        QString comment;

        explicit inline MetaInfo() {
            this->begin = -1;
            this->end = -1;
        }

        explicit inline MetaInfo(qsizetype begin, qsizetype end) {
            this->begin = begin;
            this->end = end;
        }

        explicit inline MetaInfo(qsizetype begin, qsizetype end,
                                 QColor foreground, QColor background,
                                 QString comment)
            : foreground(foreground), background(background), comment(comment) {
            this->begin = begin;
            this->end = end;
        }
    };

public:
    static constexpr qsizetype RangeLimit = 1599;

    explicit QHexMetadata(QUndoStack *undo, QObject *parent = nullptr);
    QHexLineMetadata get(qsizetype line) const;
    bool lineHasMetadata(qsizetype line) const; // modified by wingsummer

    qsizetype size() const;

    /*============================*/
    // added by wingsummer

    void beginMarco(const QString &text);
    void endMarco();

    bool ModifyMetadata(const QHexMetadataItem &newmeta,
                        const QHexMetadataItem &oldmeta);
    void RemoveMetadatas(const QList<QHexMetadataItem> &items);
    bool RemoveMetadata(const QHexMetadataItem &item);
    bool RemoveMetadata(qsizetype offset);
    bool Metadata(qsizetype begin, qsizetype end, const QColor &fgcolor,
                  const QColor &bgcolor, const QString &comment);
    bool Metadata(const QVector<QHexMetadataItem> &items);
    void Clear();

    QUndoCommand *MakeModifyMetadata(QUndoCommand *parent,
                                     const QHexMetadataItem &newmeta,
                                     const QHexMetadataItem &oldmeta);
    QUndoCommand *MakeRemoveMetadata(QUndoCommand *parent,
                                     const QHexMetadataItem &item);
    QUndoCommand *MakeRemoveMetadata(QUndoCommand *parent, qsizetype offset);
    QUndoCommand *MakeMetadata(QUndoCommand *parent, qsizetype begin,
                               qsizetype end, const QColor &fgcolor,
                               const QColor &bgcolor, const QString &comment);
    QUndoCommand *MakeClear(QUndoCommand *parent);

    //---------------------------------------------------------

    bool modifyMetadata(const QHexMetadataItem &newmeta,
                        const QHexMetadataItem &oldmeta);
    bool removeMetadata(const QHexMetadataItem &item);
    bool removeMetadata(qsizetype begin, qsizetype end);
    bool removeMetadata(qsizetype offset);

    const QHexMetadataItem &at(qsizetype index) const;
    const QVector<QHexMetadataItem> &getAllMetadata() const;

    qsizetype getIndex(qsizetype offset) const;
    qsizetype firstIntersectingIndex(qsizetype begin) const;
    QHexLineMetadata gets(qsizetype line);
    QVector<MetaInfo> getRealMetaRange(qsizetype begin, qsizetype end);

    void applyMetas(const QVector<QHexMetadataItem> &metas);

    bool hasMetadata() const;

public:
    static QColor generateContrastingColor(const QColor &backgroundColor);

    static bool areColorsContrast(const QColor &color1, const QColor &color2);

    // Function to calculate relative luminance
    static double calculateLuminance(const QColor &color);

    // Function to calculate contrast ratio
    static double calculateContrastRatio(const QColor &color1,
                                         const QColor &color2);

    /*============================*/

public:
    void clear();
    void setLineWidth(quint8 width);

    void insertAdjust(qsizetype offset, qsizetype length);
    void removeAdjust(qsizetype offset, qsizetype length);

public:
    // new interface with begin, end
    bool metadata(qsizetype begin, qsizetype end, const QColor &fgcolor,
                  const QColor &bgcolor, const QString &comment);

    bool color(qsizetype begin, qsizetype end, const QColor &fgcolor,
               const QColor &bgcolor);
    bool foreground(qsizetype begin, qsizetype end, const QColor &fgcolor);
    bool background(qsizetype begin, qsizetype end, const QColor &bgcolor);
    bool comment(qsizetype begin, qsizetype end, const QString &comment);

private:
    friend class HexCommand;
    friend class MetaCommand;

    void setMetadata(QVector<QHexMetadataItem> metas);
    using MetadataRanges = QHexRegionObjectList<qsizetype, QHexMetadataItem>;

    std::optional<MetadataRanges>
    metadataAfter(const QVector<QHexMetadataItem> &items,
                  const QHexMetadataItem *replaced = nullptr) const;
    bool canApply(const QHexMetadataItem &item,
                  const QHexMetadataItem *replaced = nullptr) const;

    bool checkValidMetadata(const QHexMetadataItem &mi) const;
    bool checkValidMetadata(qsizetype begin, qsizetype end,
                            const QColor &fgcolor, const QColor &bgcolor,
                            const QString &comment) const;

signals:
    void sigOnMetadataChanged();

private:
    quint8 m_lineWidth;
    MetadataRanges m_metadata;

    QUndoStack *m_undo = nullptr; // added by wingsummer
};

#endif // QHEXMETADATA_H
