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

#include "numshowmodel.h"

static const auto UnknownNum = QStringLiteral("-");

static const QStringList NumHeader{
    "byte",  "char",    "ushort",   "short", "uint32", "int32",  "uint64",
    "int64", "float32", "double64", "ASCII", "UTF-8",  "UTF-16", "UTF-32"};

NumShowModel::NumShowModel(QObject *parent) : QAbstractTableModel(parent) {
    m_num.fill(QString(), BuiltinRowCount);
}

void NumShowModel::setNumData(int row, const QString &data) {
    Q_ASSERT(row >= 0 && row < m_num.size());
    const auto value = data.isEmpty() ? UnknownNum : data;
    if (m_num.at(row) == value) {
        return;
    }
    m_num[row] = value;
    const auto cell = index(row, 0);
    Q_EMIT dataChanged(cell, cell);
}

QString NumShowModel::numData(int row) const {
    Q_ASSERT(row >= 0 && row < m_num.size());
    return m_num.at(row);
}

void NumShowModel::appendCustomRows(const QStringList &headers) {
    if (headers.isEmpty()) {
        return;
    }
    const int first = BuiltinRowCount + int(m_customHeaders.size());
    const int addedCount = int(headers.size());
    const int last = first + addedCount - 1;
    beginInsertRows({}, first, last);
    m_customHeaders.append(headers);
    m_num.resize(last + 1);
    endInsertRows();
}

void NumShowModel::removeCustomRows(int first, int count) {
    Q_ASSERT(first >= 0);
    Q_ASSERT(count > 0);
    Q_ASSERT(first + count <= int(m_customHeaders.size()));

    const int firstRow = BuiltinRowCount + first;
    const int lastRow = firstRow + count - 1;
    beginRemoveRows({}, firstRow, lastRow);
    m_customHeaders.remove(first, count);
    m_num.remove(firstRow, count);
    endRemoveRows();
}

void NumShowModel::setCustomNumData(int index, const QString &data) {
    Q_ASSERT(index >= 0 && index < m_customHeaders.size());
    setNumData(BuiltinRowCount + index, data);
}

void NumShowModel::clear() {
    beginResetModel();
    m_num.fill(QString());
    endResetModel();
}

int NumShowModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : int(m_num.size());
}

int NumShowModel::columnCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : 1;
}

QVariant NumShowModel::data(const QModelIndex &index, int role) const {
    switch (role) {
    case Qt::DisplayRole: {
        if (index.column() == 0) {
            const auto r = numData(index.row());
            return r.isEmpty() ? UnknownNum : r;
        }
        return QVariant();
    }
    case Qt::TextAlignmentRole:
        return int(Qt::AlignCenter);
    }
    return QVariant();
}

QVariant NumShowModel::headerData(int section, Qt::Orientation orientation,
                                  int role) const {
    if (role == Qt::DisplayRole) {
        if (orientation == Qt::Horizontal) {
            return tr("Value");
        } else {
            if (section < BuiltinRowCount) {
                return NumHeader.at(section);
            }
            return m_customHeaders.at(section - BuiltinRowCount);
        }
    }
    return QVariant();
}
