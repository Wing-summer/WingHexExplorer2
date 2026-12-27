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
** =============================================================================
*/

#ifndef FINDRESULTMODEL_H
#define FINDRESULTMODEL_H

#include <QAbstractTableModel>

#include "class/search.h"
#include "utilities.h"

class FindResultModel : public QAbstractTableModel {
    Q_OBJECT

public:
    enum DataRole { SortValueRole = Qt::UserRole + 100, PlainTextRole };

    enum Column {
        Line,
        Col,
        Offset,
        Value,
        DecodedText,
        Length,
        Extra,
        CompactColumnCount = Extra,
        FullColumnCount
    };

    struct FindInfo {
        QByteArray cheader;
        QByteArray hbuffer;
        QByteArray tbuffer;
        QByteArray ctailer;

        inline QString generateRange() const {
            auto buffer = cheader.toHex(' ').toUpper();
            if (!hbuffer.isEmpty()) {
                buffer += hbuffer.toHex(' ').toUpper();
                if (!tbuffer.isEmpty()) {
                    buffer += QByteArrayLiteral(" .. ");
                }
            }
            buffer +=
                tbuffer.toHex(' ').toUpper() + ctailer.toHex(' ').toUpper();
            return QString::fromLatin1(buffer);
        }

        inline QString
        generateDecoding(const QStringConverter::Encoding &encoding) const {
            QString buffer = Utilities::decodingString(cheader, encoding);
            if (!hbuffer.isEmpty()) {
                buffer += Utilities::decodingString(hbuffer);
                if (!tbuffer.isEmpty()) {
                    buffer += QStringLiteral(" ... ");
                }
            }

            buffer += Utilities::decodingString(tbuffer) +
                      Utilities::decodingString(ctailer);

            return buffer;
        }
    };

    struct FindResult : WingHex::SearchMatch {
        qsizetype line = -1;
        qsizetype col = -1;
    };

    struct FindData {
        QList<FindResult> results;
        QList<FindInfo> findData;
        SearchPattern pattern = WingHex::BinaryPatternQuery{};
        qsizetype skipped = 0;

        inline bool hasEncodings() const {
            return std::holds_alternative<WingHex::StringsQuery>(pattern) ||
                   std::holds_alternative<WingHex::RegexQuery>(pattern);
        }

        inline bool numeric() const {
            return std::holds_alternative<WingHex::NumericQuery>(pattern);
        }

        QStringConverter::Encoding encoding =
            QStringConverter::Encoding::Latin1;

        inline void clear() {
            results.clear();
            findData.clear();
            skipped = 0;
        }

        inline QString generateRange(qsizetype idx) const {
            return findData.at(idx).generateRange();
        }

        inline QString generateDecoding(qsizetype idx) const {
            return findData.at(idx).generateDecoding(encoding);
        }
    };

public:
    explicit FindResultModel(QObject *parent = nullptr);

    bool isValid() const;
    void updateData(FindData &data);
    void reset();
    void clear();
    void refresh();

    QString copyContent(const QModelIndex &index) const;

    // QAbstractItemModel interface
public:
    virtual int rowCount(const QModelIndex &parent) const override;
    virtual int columnCount(const QModelIndex &parent) const override;
    virtual QVariant data(const QModelIndex &index, int role) const override;
    virtual QVariant headerData(int section, Qt::Orientation orientation,
                                int role) const override;

    QStringConverter::Encoding encoding() const;
    void setEncoding(const QStringConverter::Encoding &newEncoding);

private:
    FindData *m_data = nullptr;
};

#endif // FINDRESULTMODEL_H
