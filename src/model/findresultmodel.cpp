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
** =============================================================================
*/

#include "findresultmodel.h"

#include "utilities.h"

FindResultModel::FindResultModel(QObject *parent)
    : QAbstractTableModel(parent) {}

bool FindResultModel::isValid() const { return m_data; }

void FindResultModel::updateData(FindData &data) {
    beginResetModel();
    m_data = &data;
    endResetModel();
}

void FindResultModel::reset() {
    beginResetModel();
    m_data = nullptr;
    endResetModel();
}

int FindResultModel::rowCount(const QModelIndex &parent) const {
    Q_UNUSED(parent);
    if (m_data) {
        return m_data->results.size();
    }
    return 0;
}

int FindResultModel::columnCount(const QModelIndex &parent) const {
    Q_UNUSED(parent);
    return m_data && (m_data->hasEncodings() || m_data->numeric())
               ? FullColumnCount
               : CompactColumnCount;
}

QVariant FindResultModel::data(const QModelIndex &index, int role) const {
    if (!m_data || !index.isValid() || index.row() < 0 ||
        index.row() >= m_data->results.size()) {
        return {};
    }
    if (role == SortValueRole) {
        const auto &result = m_data->results.at(index.row());
        switch (index.column()) {
        case Line:
            return result.line;
        case Col:
            return result.col;
        case Offset:
            return result.offset;
        case Length:
            return result.length;
        default:
            return {};
        }
    }
    if (role == PlainTextRole) {
        return copyContent(index);
    }
    switch (role) {
    case Qt::DisplayRole: {
        auto row = index.row();
        const auto &r = m_data->results.at(row);
        switch (index.column()) {
        case Line:
            return r.line;
        case Col:
            return r.col;
        case Offset:
            return QString(QStringLiteral("0x") +
                           QString::number(r.offset, 16).toUpper());
        case Value: {
            // range
            auto data = m_data->findData.at(row);
            QString buffer =
                QString::fromLatin1(data.cheader.toHex(' ').toUpper()) +
                QStringLiteral(" <b>");
            if (!data.hbuffer.isEmpty()) {
                buffer +=
                    QString::fromLatin1(data.hbuffer.toHex(' ').toUpper());
                if (!data.tbuffer.isEmpty()) {
                    buffer += QStringLiteral(" .. ");
                }
            }

            buffer += QString::fromLatin1(data.tbuffer.toHex(' ').toUpper()) +
                      QStringLiteral("</b> ") +
                      QString::fromLatin1(data.ctailer.toHex(' ').toUpper());

            return buffer;
        }
        case DecodedText: {
            if (r.encodings) {
                return QStringLiteral("<b>%1</b>").arg(r.value.toHtmlEscaped());
            }
            auto data = m_data->findData.at(row);
            QString buffer =
                Utilities::decodingString(data.cheader, m_data->encoding)
                    .toHtmlEscaped() +
                QStringLiteral(" <b>");
            if (!data.hbuffer.isEmpty()) {
                buffer +=
                    Utilities::decodingString(data.hbuffer).toHtmlEscaped();
                if (!data.tbuffer.isEmpty()) {
                    buffer += QStringLiteral(" ... ");
                }
            }

            buffer += Utilities::decodingString(data.tbuffer).toHtmlEscaped() +
                      QStringLiteral("</b> ") +
                      Utilities::decodingString(data.ctailer).toHtmlEscaped();

            return buffer;
        }
        case Length:
            return r.length;
        case Extra:
            return m_data->numeric() ? r.value
                                     : Search::encodingNames(r.encodings)
                                           .join(QStringLiteral(", "));
        }
        return QVariant();
    }
    case Qt::TextAlignmentRole:
        switch (index.column()) {
        case Value:
        case DecodedText:
            return Qt::AlignLeft;
        default:
            return Qt::AlignCenter;
        }
    }
    return QVariant();
}

QVariant FindResultModel::headerData(int section, Qt::Orientation orientation,
                                     int role) const {
    if (role == Qt::DisplayRole) {
        if (orientation == Qt::Horizontal) {
            switch (section) {
            case Line:
                return tr("Line");
            case Col:
                return tr("Column");
            case Offset:
                return tr("Offset");
            case Value:
                return tr("Value");
            case DecodedText:
                return tr("Decoded text");
            case Length:
                return tr("Length");
            case Extra:
                return m_data && m_data->numeric() ? tr("Number")
                                                   : tr("Encodings");
            }
        } else {
            return section + 1;
        }
    } else if (role == Qt::UserRole) {
        if (orientation == Qt::Horizontal) {
            switch (section) {
            case Line:
                return QStringLiteral("line");
            case Col:
                return QStringLiteral("col");
            case Offset:
                return QStringLiteral("offset");
            case Value:
                return QStringLiteral("value");
            case DecodedText:
                return QStringLiteral("encoding");
            case Length:
                return QStringLiteral("length");
            case Extra:
                return m_data && m_data->numeric()
                           ? QStringLiteral("number")
                           : QStringLiteral("encodings");
            }
        }
    }
    return QVariant();
}

QStringConverter::Encoding FindResultModel::encoding() const {
    return m_data ? m_data->encoding : QStringConverter::Encoding::Latin1;
}

void FindResultModel::setEncoding(
    const QStringConverter::Encoding &newEncoding) {
    if (m_data && m_data->encoding != newEncoding) {
        m_data->encoding = newEncoding;
        const int rows = rowCount(QModelIndex());
        if (rows > 0) {
            Q_EMIT dataChanged(index(0, DecodedText),
                               index(rows - 1, DecodedText));
        }
    }
}

void FindResultModel::clear() {
    if (m_data) {
        beginResetModel();
        m_data->clear();
        endResetModel();
    }
}

void FindResultModel::refresh() {
    beginResetModel();
    endResetModel();
}

QString FindResultModel::copyContent(const QModelIndex &index) const {
    if (m_data && index.isValid() && index.row() < m_data->results.size()) {
        auto row = index.row();
        auto r = m_data->results.at(row);
        switch (index.column()) {
        case Line:
            return QString::number(r.line);
        case Col:
            return QString::number(r.col);
        case Offset:
            return QStringLiteral("0x") +
                   QString::number(r.offset, 16).toUpper();
        case Value: {
            // range
            auto data = m_data->findData.at(row);
            return data.generateRange();
        }
        case DecodedText: {
            if (r.encodings) {
                return r.value;
            }
            auto data = m_data->findData.at(row);
            return data.generateDecoding(m_data->encoding);
        }
        case Length:
            return QString::number(r.length);
        case Extra:
            return this->data(index, Qt::DisplayRole).toString();
        }
    }
    return {};
}
