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

#include "qhexstorage.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <optional>

#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QIODevice>
#include <QMutexLocker>
#include <QTemporaryFile>
#include <QThread>

namespace HexStorage {
namespace {
int height(const Root &root) { return root ? root->height : 0; }

Root branch(const Root &left, const Root &right) {
    if (!left) {
        return right;
    }
    if (!right) {
        return left;
    }
    auto result = std::make_shared<Node>();
    result->left = left;
    result->right = right;
    result->length = left->length + right->length;
    result->height = 1 + std::max(left->height, right->height);
    result->nodes = 1 + left->nodes + right->nodes;
    result->independent = left->independent && right->independent;
    return result;
}

Root balance(const Root &left, const Root &right) {
    if (height(left) > height(right) + 1) {
        if (height(left->left) >= height(left->right)) {
            return branch(left->left, branch(left->right, right));
        }
        return branch(branch(left->left, left->right->left),
                      branch(left->right->right, right));
    }
    if (height(right) > height(left) + 1) {
        if (height(right->right) >= height(right->left)) {
            return branch(branch(left, right->left), right->right);
        }
        return branch(branch(left, right->left->left),
                      branch(right->left->right, right->right));
    }
    return branch(left, right);
}

Root join(const Root &left, const Root &right) {
    if (!left) {
        return right;
    }
    if (!right) {
        return left;
    }
    if (height(left) > height(right) + 1) {
        return balance(left->left, join(left->right, right));
    }
    if (height(right) > height(left) + 1) {
        return balance(join(left, right->left), right->right);
    }
    return branch(left, right);
}

std::pair<Root, Root> split(const Root &root, qint64 offset) {
    if (!root) {
        return {};
    }
    if (offset <= 0) {
        return {{}, root};
    }
    if (offset >= root->length) {
        return {root, {}};
    }
    if (root->piece.source) {
        const auto &piece = root->piece;
        return {
            leaf({piece.source, piece.offset, offset}),
            leaf({piece.source, piece.offset + offset, piece.length - offset})};
    }
    const auto leftLength = length(root->left);
    if (offset < leftLength) {
        auto parts = split(root->left, offset);
        return {parts.first, join(parts.second, root->right)};
    }
    auto parts = split(root->right, offset - leftLength);
    return {join(root->left, parts.first), parts.second};
}

const Piece &edge(const Root &root, bool first) {
    auto node = root.get();
    while (!node->piece.source) {
        node = (first ? node->left : node->right).get();
    }
    return node->piece;
}

bool writeAll(QIODevice &device, const char *bytes, qint64 count) {
    qint64 done = 0;
    while (done < count) {
        const auto n = device.write(bytes + done, count - done);
        if (n <= 0) {
            return false;
        }
        done += n;
    }
    return true;
}

QString temporaryPath() {
    QTemporaryFile file(QDir::tempPath() +
                        QStringLiteral("/winghex-pieces-XXXXXX"));
    if (!file.open()) {
        return {};
    }
    file.setAutoRemove(false);
    return file.fileName();
}
} // namespace

qint64 length(const Root &root) { return root ? root->length : 0; }

Root leaf(Piece piece) {
    if (!piece.length) {
        return {};
    }
    auto result = std::make_shared<Node>();
    result->length = piece.length;
    result->independent = piece.source->independent();
    result->piece = std::move(piece);
    return result;
}

Root concat(const Root &left, const Root &right) {
    if (!left || !right) {
        return join(left, right);
    }
    const auto &a = edge(left, false);
    const auto &b = edge(right, true);
    if (a.source == b.source && a.offset + a.length == b.offset) {
        auto first = split(left, left->length - a.length).first;
        auto last = split(right, b.length).second;
        return join(
            join(first, leaf({a.source, a.offset, a.length + b.length})), last);
    }
    return join(left, right);
}

Root slice(const Root &root, qint64 offset, qint64 count) {
    return split(split(root, offset).second, count).first;
}

Root splice(const Root &root, qint64 offset, qint64 count, const Root &added) {
    auto parts = split(root, offset);
    return concat(concat(parts.first, added),
                  split(parts.second, count).second);
}

Error read(const Root &root, qint64 offset, char *out, qint64 count) {
    if (offset < 0 || count < 0 || offset > length(root) ||
        count > length(root) - offset) {
        return Error::InvalidRange;
    }
    if (!count) {
        return Error::None;
    }
    if (root->piece.source) {
        return root->piece.source->read(root->piece.offset + offset, out,
                                        count);
    }
    const auto leftLength = length(root->left);
    if (offset >= leftLength) {
        return read(root->right, offset - leftLength, out, count);
    }
    const auto first = std::min(count, leftLength - offset);
    const auto error = read(root->left, offset, out, first);
    if (error != Error::None || first == count) {
        return error;
    }
    return read(root->right, 0, out + first, count - first);
}

bool independent(const Root &root) { return !root || root->independent; }

bool unchanged(const Root &root) {
    if (!root) {
        return true;
    }
    if (root->piece.source) {
        return root->piece.source->unchanged();
    }
    return unchanged(root->left) && unchanged(root->right);
}

Source::~Source() {
    if (budget) {
        budget->used.fetch_sub(memory.size());
    }
    if (temporary) {
        QFile::remove(fileName);
    }
}

bool Source::independent() const {
    QMutexLocker lock(&mutex);
    return !fileName.isEmpty() || device.isNull();
}

bool Source::unchanged() const {
    QMutexLocker lock(&mutex);
    if (fileName.isEmpty() || temporary) {
        return true;
    }
    const QFileInfo info(fileName);
    return info.isFile() && info.size() == length &&
           info.lastModified() == modified;
}

Error Source::read(qint64 offset, char *out, qint64 count) const {
    QMutexLocker lock(&mutex);
    if (offset < 0 || count < 0 || offset > length || count > length - offset) {
        return Error::InvalidRange;
    }
    if (!count) {
        return Error::None;
    }
    if (fileName.isEmpty() && device.isNull()) {
        if (offset > memory.size() || count > memory.size() - offset) {
            return Error::InvalidDevice;
        }
        std::memcpy(out, memory.constData() + offset, size_t(count));
        return Error::None;
    }
    if (fileName.isEmpty()) {
        auto input = device.data();
        if (!input || input->thread() != QThread::currentThread()) {
            return Error::OwnerThreadRequired;
        }
        const auto oldPos = input->pos();
        bool ok = input->seek(offset);
        qint64 done = 0;
        while (ok && done < count) {
            const auto n = input->read(out + done, count - done);
            if (n <= 0) {
                ok = false;
            } else {
                done += n;
            }
        }
        const auto restored = input->seek(oldPos);
        return ok && restored ? Error::None : Error::IoFailure;
    }
    if (!temporary) {
        const QFileInfo info(fileName);
        if (!info.isFile() || info.size() != length ||
            info.lastModified() != modified) {
            return Error::SourceChanged;
        }
    }
    std::optional<QFile> file;
    qint64 done = 0;
    while (done < count) {
        const auto pageOffset = (offset + done) / BlockSize * BlockSize;
        const auto within = offset + done - pageOffset;
        const auto key = qMakePair(id, pageOffset);
        QByteArray page;
        {
            QMutexLocker cacheLock(&cache->mutex);
            if (const auto cached = cache->pages.object(key)) {
                page = *cached;
            }
        }
        if (page.isEmpty()) {
            if (!file) {
                file.emplace(fileName);
                if (!file->open(QIODevice::ReadOnly)) {
                    return Error::IoFailure;
                }
            }
            if (!file->seek(pageOffset)) {
                return Error::IoFailure;
            }
            const auto wanted = std::min(BlockSize, length - pageOffset);
            page = file->read(wanted);
            if (page.size() != wanted) {
                return Error::IoFailure;
            }
            QMutexLocker cacheLock(&cache->mutex);
            cache->pages.insert(key, new QByteArray(page), page.size());
        }
        const auto n = std::min(count - done, qint64(page.size()) - within);
        if (n <= 0) {
            return Error::IoFailure;
        }
        std::memcpy(out + done, page.constData() + within, size_t(n));
        done += n;
    }
    return Error::None;
}

Error Source::preserve(const std::shared_ptr<std::atomic_bool> &cancel) {
    QMutexLocker preservation(&m_preserveMutex);
    // Called on the device owner before destructive saving. Existing pieces
    // keep their source offsets, while the bytes move to an owned backing file.
    {
        QMutexLocker lock(&mutex);
        if (temporary) {
            return Error::None;
        }
    }
    const auto path = temporaryPath();
    if (path.isEmpty()) {
        return Error::IoFailure;
    }
    QFile output(path);
    QFile input(fileName);
    const auto isFile = !fileName.isEmpty();
    if (isFile && !unchanged()) {
        QFile::remove(path);
        return Error::SourceChanged;
    }
    if ((isFile && !input.open(QIODevice::ReadOnly)) ||
        !output.open(QIODevice::WriteOnly)) {
        QFile::remove(path);
        return Error::IoFailure;
    }
    // Preservation is a sequential copy. Keep the file open and leave the
    // editor's random-access cache available for interactive reads.
    QByteArray bytes(MiB, Qt::Uninitialized);
    Error result = Error::None;
    for (qint64 offset = 0; offset < length;) {
        if (cancel && cancel->load()) {
            result = Error::Cancelled;
            break;
        }
        const auto count = std::min(qint64(bytes.size()), length - offset);
        if (isFile) {
            qint64 done = 0;
            while (done < count) {
                const auto n = input.read(bytes.data() + done, count - done);
                if (n <= 0) {
                    result = Error::IoFailure;
                    break;
                }
                done += n;
            }
        } else {
            result = read(offset, bytes.data(), count);
        }
        if (result != Error::None ||
            !writeAll(output, bytes.constData(), count)) {
            if (result == Error::None) {
                result = Error::IoFailure;
            }
            break;
        }
        offset += count;
    }
    if (result == Error::None && isFile && !unchanged()) {
        result = Error::SourceChanged;
    }
    if (result != Error::None) {
        output.close();
        QFile::remove(path);
        return result;
    }
    if (!output.flush()) {
        output.close();
        QFile::remove(path);
        return Error::IoFailure;
    }
    output.close();
    QMutexLocker lock(&mutex);
    fileName = path;
    temporary = true;
    device.clear();
    if (budget) {
        budget->used.fetch_sub(memory.size());
        budget.reset();
    }
    memory.clear();
    QMutexLocker cacheLock(&cache->mutex);
    cache->pages.clear();
    return Error::None;
}

Store::Store(int memoryMiB)
    : m_budget(std::make_shared<Budget>(
          qBound(MinimumMemoryMiB, memoryMiB, MaximumMemoryMiB) * MiB)),
      m_cache(std::make_shared<Cache>()) {}

std::shared_ptr<Source> Store::newSource() {
    auto result = std::make_shared<Source>();
    result->cache = m_cache;
    result->id = ++m_nextId;
    return result;
}

std::shared_ptr<Source> Store::source(QIODevice *device) {
    QMutexLocker lock(&m_mutex);
    auto result = newSource();
    result->length = device->size();
    if (auto file = qobject_cast<QFile *>(device);
        file && QFileInfo(file->fileName()).isFile()) {
        const QFileInfo info(file->fileName());
        result->fileName = info.absoluteFilePath();
        result->modified = info.lastModified();
    } else if (auto buffer = qobject_cast<QBuffer *>(device)) {
        result->memory = buffer->data();
    } else {
        result->device = device;
    }
    return result;
}

PayloadResult Store::append(const QByteArray &bytes) {
    if (bytes.isEmpty()) {
        return {};
    }
    QMutexLocker lock(&m_mutex);
    const auto used = m_budget->used.load();
    if (bytes.size() <= m_budget->maximum - used) {
        auto result = newSource();
        result->memory = QByteArray(bytes.constData(), bytes.size());
        result->length = bytes.size();
        result->budget = m_budget;
        m_budget->used.fetch_add(bytes.size());
        return {leaf({result, 0, bytes.size()}), Error::None};
    }
    auto result = m_segments.value(m_appendSourceId).lock();
    if (!result || result->length >= 8 * MiB) {
        result = newSource();
        result->fileName = temporaryPath();
        if (result->fileName.isEmpty()) {
            return {{}, Error::IoFailure};
        }
        result->temporary = true;
        m_appendSourceId = result->id;
        m_segments.insert(result->id, result);
        for (auto it = m_segments.begin(); it != m_segments.end();) {
            if (it.value().expired()) {
                it = m_segments.erase(it);
            } else {
                ++it;
            }
        }
    }
    QMutexLocker sourceLock(&result->mutex);
    QFile output(result->fileName);
    if (!output.open(QIODevice::WriteOnly | QIODevice::Append)) {
        return {{}, Error::IoFailure};
    }
    const auto offset = result->length;
    if (!writeAll(output, bytes.constData(), bytes.size()) || !output.flush()) {
        output.resize(offset);
        m_appendSourceId = 0;
        return {{}, Error::IoFailure};
    }
    result->length += bytes.size();
    {
        QMutexLocker cacheLock(&m_cache->mutex);
        m_cache->pages.remove(
            qMakePair(result->id, offset / BlockSize * BlockSize));
    }
    sourceLock.unlock();
    return {leaf({result, offset, bytes.size()}), Error::None};
}

PayloadResult Store::append(QIODevice *input, qint64 count,
                            const std::shared_ptr<std::atomic_bool> &cancel) {
    if (!input || !input->isReadable() ||
        input->thread() != QThread::currentThread()) {
        return {{}, Error::InvalidDevice};
    }
    if (count < 0) {
        return {{}, Error::InvalidRange};
    }
    Root root;
    while (count) {
        if (cancel && cancel->load()) {
            return {{}, Error::Cancelled};
        }
        const auto bytes = input->read(std::min(count, MiB));
        if (bytes.isEmpty()) {
            return {{}, Error::IoFailure};
        }
        auto added = append(bytes);
        if (added.error != Error::None) {
            return added;
        }
        root = concat(root, added.root);
        count -= bytes.size();
    }
    return {root, Error::None};
}

qint64 Store::memoryUsed() const { return m_budget->used.load(); }

} // namespace HexStorage
