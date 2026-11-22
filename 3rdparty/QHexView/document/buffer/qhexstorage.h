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

#ifndef QHEXSTORAGE_H
#define QHEXSTORAGE_H

#include <atomic>
#include <memory>

#include <QByteArray>
#include <QCache>
#include <QDateTime>
#include <QIODevice>
#include <QMap>
#include <QMutex>
#include <QPair>
#include <QPointer>
#include <QString>
#include <QtTypes>

namespace HexStorage {
inline constexpr int MinimumMemoryMiB = 1;
inline constexpr int DefaultMemoryMiB = 16;
inline constexpr int MaximumMemoryMiB = 1024;
inline constexpr qint64 MiB = 1024 * 1024;
inline constexpr qint64 BlockSize = 64 * 1024;

enum class Error {
    None,
    InvalidRange,
    InvalidDevice,
    OwnerThreadRequired,
    IoFailure,
    SourceChanged,
    Cancelled,
    Conflict,
    PermissionDenied
};

struct Cache {
    QMutex mutex;
    QCache<QPair<quint64, qint64>, QByteArray> pages{16 * MiB};
};

struct Budget {
    explicit inline Budget(qint64 maximum) : maximum(maximum) {}

    const qint64 maximum;
    std::atomic<qint64> used{0};
};

// A source owns bytes, never the caller's QObject. Appended ranges are
// immutable.
class Source {
public:
    ~Source();
    Error read(qint64 offset, char *out, qint64 count) const;
    Error preserve(const std::shared_ptr<std::atomic_bool> &cancel = {});
    bool unchanged() const;
    bool independent() const;

    QByteArray memory;
    QString fileName;
    QDateTime modified;
    qint64 length = 0;
    bool temporary = false;
    QPointer<QIODevice> device;
    std::shared_ptr<Budget> budget;
    std::shared_ptr<Cache> cache;
    quint64 id = 0;
    mutable QMutex mutex;

private:
    QMutex m_preserveMutex;
};

struct Piece {
    std::shared_ptr<Source> source;
    qint64 offset = 0;
    qint64 length = 0;
};

struct Node {
    Piece piece;
    std::shared_ptr<const Node> left;
    std::shared_ptr<const Node> right;
    qint64 length = 0;
    quint64 nodes = 1;
    int height = 1;
    bool independent = true;
};

using Root = std::shared_ptr<const Node>;

qint64 length(const Root &root);
Root leaf(Piece piece);
Root concat(const Root &left, const Root &right);
Root slice(const Root &root, qint64 offset, qint64 count);
Root splice(const Root &root, qint64 offset, qint64 count, const Root &added);
Error read(const Root &root, qint64 offset, char *out, qint64 count);
bool independent(const Root &root);
bool unchanged(const Root &root);

struct PayloadResult {
    Root root;
    Error error = Error::None;
};

class Store {
public:
    explicit Store(int memoryMiB);
    PayloadResult append(const QByteArray &bytes);
    PayloadResult append(QIODevice *input, qint64 count,
                         const std::shared_ptr<std::atomic_bool> &cancel = {});
    std::shared_ptr<Source> source(QIODevice *device);
    qint64 memoryUsed() const;

private:
    std::shared_ptr<Source> newSource();
    std::shared_ptr<Budget> m_budget;
    std::shared_ptr<Cache> m_cache;
    QMutex m_mutex;
    QMap<quint64, std::weak_ptr<Source>> m_segments;
    quint64 m_appendSourceId = 0;
    quint64 m_nextId = 0;
};
} // namespace HexStorage
#endif // QHEXSTORAGE_H
