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

#include "qfilebuffer.h"

#include <algorithm>
#include <limits>
#include <utility>

#include <QAtomicInteger>
#include <QFile>
#include <QFileInfo>
#include <QReadLocker>
#include <QSaveFile>
#include <QThread>
#include <QWriteLocker>
#include <QtConcurrent/QtConcurrentRun>

namespace {
quint64 nextRevision() {
    // Revisions must remain distinct even when a document swaps its buffer.
    static QAtomicInteger<quint64> counter{0};
    return counter.fetchAndAddRelaxed(1) + 1;
}

bool samePath(const QFileInfo &first, const QFileInfo &second) {
    if (first.absoluteFilePath() == second.absoluteFilePath()) {
        return true;
    }
    const auto canonical = first.canonicalFilePath();
    return !canonical.isEmpty() && canonical == second.canonicalFilePath();
}

bool outputBytes(QIODevice &output, const char *bytes, qint64 count) {
    qint64 done = 0;
    while (done < count) {
        const auto written = output.write(bytes + done, count - done);
        if (written <= 0) {
            return false;
        }
        done += written;
    }
    return true;
}

bool writeRoot(const HexStorage::Root &root, QIODevice *output, qint64 offset,
               qint64 count,
               const std::shared_ptr<std::atomic_bool> &cancel = {}) {
    if (!output || output->thread() != QThread::currentThread() ||
        !output->isWritable() || offset < 0 ||
        offset > HexStorage::length(root)) {
        return false;
    }
    if (count == -1) {
        count = HexStorage::length(root) - offset;
    }
    if (count < 0 || count > HexStorage::length(root) - offset) {
        return false;
    }
    QByteArray bytes(HexStorage::BlockSize, Qt::Uninitialized);
    while (count) {
        if (cancel && cancel->load()) {
            return false;
        }
        const auto n = std::min(count, qint64(bytes.size()));
        if (HexStorage::read(root, offset, bytes.data(), n) !=
                HexStorage::Error::None ||
            !outputBytes(*output, bytes.constData(), n)) {
            return false;
        }
        count -= n;
        offset += n;
    }
    return true;
}
} // namespace

QFileBuffer::QFileBuffer(int memoryMiB)
    : m_memoryMiB(qBound(HexStorage::MinimumMemoryMiB, memoryMiB,
                         HexStorage::MaximumMemoryMiB)) {}

QFileBuffer::~QFileBuffer() { close(); }

bool QFileBuffer::ownerThread() const {
    return m_device && m_device->thread() == QThread::currentThread();
}

bool QFileBuffer::open(bool readonly) {
    if (isOpened()) {
        return false;
    }
    auto buffer = std::make_unique<QBuffer>();
    if (!open(buffer.get(), readonly)) {
        return false;
    }
    m_buffer = std::move(buffer);
    return true;
}

bool QFileBuffer::open(QIODevice *iodevice, bool readonly) {
    QWriteLocker lock(&m_mutex);
    if (m_device || !iodevice || iodevice->isOpen() ||
        iodevice->isSequential() ||
        iodevice->thread() != QThread::currentThread()) {
        return false;
    }
    const auto mode = readonly ? QIODevice::ReadOnly : QIODevice::ReadWrite;
    if (!iodevice->open(mode)) {
        return false;
    }
    if (iodevice->size() < 0) {
        iodevice->close();
        return false;
    }
    m_device = iodevice;
    m_mode = mode;
    m_store = std::make_shared<HexStorage::Store>(m_memoryMiB);
    m_source = m_store->source(iodevice);
    if (!m_source->independent()) {
        m_ownerContext = std::shared_ptr<QObject>(
            new QObject, [](QObject *context) { context->deleteLater(); });
    }
    m_sourceLength = m_source->length;
    m_sourceModified = m_source->modified;
    m_root = HexStorage::leaf({m_source, 0, m_source->length});
    m_cancelled = std::make_shared<std::atomic_bool>(false);
    m_revision = nextRevision();
    return true;
}

bool QFileBuffer::close() {
    QWriteLocker lock(&m_mutex);
    if (m_device && !ownerThread()) {
        return false;
    }
    if (m_cancelled) {
        m_cancelled->store(true);
    }
    // The host remains responsible for closing external/plugin devices.
    m_root.reset();
    m_source.reset();
    m_store.reset();
    m_device.clear();
    m_ownerContext.reset();
    m_mode = QIODevice::NotOpen;
    m_buffer.reset();
    m_revision = nextRevision();
    return true;
}

QFileBuffer::Fragment QFileBuffer::root() const {
    QReadLocker lock(&m_mutex);
    return m_root;
}

QFileBuffer::Fragment QFileBuffer::fragment(qint64 offset, qint64 count) const {
    const auto snapshot = root();
    const auto size = HexStorage::length(snapshot);
    if (offset < 0 || count < 0 || offset > size || count > size - offset) {
        return {};
    }
    return HexStorage::slice(snapshot, offset, count);
}

QFileBuffer::PreparedEdit QFileBuffer::prepare(const QByteArray &bytes) const {
    std::shared_ptr<HexStorage::Store> store;
    {
        QReadLocker lock(&m_mutex);
        store = m_store;
    }
    if (!store) {
        return {{}, Error::InvalidDevice};
    }
    auto result = store->append(bytes);
    return {std::move(result.root), result.error};
}

QFileBuffer::PreparedEdit
QFileBuffer::prepare(QIODevice *input, qint64 count,
                     const std::shared_ptr<std::atomic_bool> &cancel) const {
    std::shared_ptr<HexStorage::Store> store;
    {
        QReadLocker lock(&m_mutex);
        store = m_store;
    }
    if (!store) {
        return {{}, Error::InvalidDevice};
    }
    auto result = store->append(input, count, cancel);
    return {std::move(result.root), result.error};
}

bool QFileBuffer::splice(qint64 offset, qint64 count, const Fragment &data) {
    QWriteLocker lock(&m_mutex);
    const auto size = HexStorage::length(m_root);
    const auto added = HexStorage::length(data);
    if (!ownerThread() || !(m_mode & QIODevice::WriteOnly) || offset < 0 ||
        count < 0 || offset > size || count > size - offset ||
        added > std::numeric_limits<qint64>::max() - (size - count)) {
        return false;
    }
    if (!count && !added) {
        return true;
    }
    auto previous =
        std::exchange(m_root, HexStorage::splice(m_root, offset, count, data));
    m_revision = nextRevision();
    lock.unlock();
    // A large deletion can release many nodes and temporary sources.
    previous.reset();
    return true;
}

bool QFileBuffer::insert(qsizetype offset, const QByteArray &data) {
    const auto added = prepare(data);
    return added.error == Error::None && splice(offset, 0, added.data);
}

bool QFileBuffer::remove(qsizetype offset, qsizetype count) {
    return splice(offset, count, {});
}

bool QFileBuffer::replace(qsizetype offset, const QByteArray &data) {
    const auto added = prepare(data);
    return added.error == Error::None &&
           splice(offset, data.size(), added.data);
}

QByteArray QFileBuffer::read(qsizetype offset, qsizetype count) const {
    const auto snapshot = root();
    const auto size = HexStorage::length(snapshot);
    if (offset < 0 || offset > size || count < -1) {
        return {};
    }
    count =
        count == -1 ? size - offset : std::min(qint64(count), size - offset);
    if (!count) {
        return {};
    }
    QByteArray bytes(count, Qt::Uninitialized);
    if (HexStorage::read(snapshot, offset, bytes.data(), count) !=
        Error::None) {
        return {};
    }
    return bytes;
}

uchar QFileBuffer::at(qsizetype idx) const {
    char value = 0;
    return HexStorage::read(root(), idx, &value, 1) == Error::None
               ? uchar(value)
               : 0;
}

uchar QFileBuffer::operator[](qsizetype pos) const { return at(pos); }

qsizetype QFileBuffer::length() const { return HexStorage::length(root()); }

bool QFileBuffer::isEmpty() const { return !length(); }

QIODevice *QFileBuffer::ioDevice() const {
    QReadLocker lock(&m_mutex);
    return m_device;
}

QIODevice::OpenMode QFileBuffer::openMode() const {
    QReadLocker lock(&m_mutex);
    return m_device ? m_mode : QIODevice::NotOpen;
}

bool QFileBuffer::isOpened() const { return openMode() != QIODevice::NotOpen; }

bool QFileBuffer::isReadable() const {
    return openMode() & QIODevice::ReadOnly;
}

bool QFileBuffer::isWritable() const {
    return openMode() & QIODevice::WriteOnly;
}

quint64 QFileBuffer::revision() const {
    QReadLocker lock(&m_mutex);
    return m_revision;
}

int QFileBuffer::memoryMiB() const { return m_memoryMiB; }

qint64 QFileBuffer::memoryUsed() const {
    QReadLocker lock(&m_mutex);
    return m_store ? m_store->memoryUsed() : 0;
}

qsizetype QFileBuffer::indexOf(const QByteArray &needle, qsizetype from) const {
    const auto snapshot = root();
    const auto size = HexStorage::length(snapshot);
    if (from < 0 || from > size) {
        return -1;
    }
    if (needle.isEmpty()) {
        return from;
    }
    if (needle.size() > size - from) {
        return -1;
    }
    const auto block = std::max(qint64(needle.size()), HexStorage::BlockSize);
    for (qint64 offset = from; offset <= size - needle.size();) {
        const auto remaining = size - offset;
        const auto count = remaining <= block
                               ? remaining
                               : block + std::min(remaining - block,
                                                  qint64(needle.size() - 1));
        QByteArray bytes(count, Qt::Uninitialized);
        if (HexStorage::read(snapshot, offset, bytes.data(), count) !=
            Error::None) {
            return -1;
        }
        const auto found = bytes.indexOf(needle);
        if (found >= 0) {
            return offset + found;
        }
        if (size - offset <= block) {
            break;
        }
        offset += block;
    }
    return -1;
}

qsizetype QFileBuffer::lastIndexOf(const QByteArray &needle,
                                   qsizetype from) const {
    const auto snapshot = root();
    const auto size = HexStorage::length(snapshot);
    if (from < 0) {
        return -1;
    }
    from = std::min(qint64(from), size);
    if (needle.isEmpty()) {
        return from;
    }
    // Keep the existing API's exclusive end-position convention.
    const auto block = std::max(qint64(needle.size()), HexStorage::BlockSize);
    for (qint64 end = from; end >= needle.size();) {
        const auto starts = std::min(block, end - needle.size() + 1);
        const auto start = end - needle.size() - starts + 1;
        QByteArray bytes(end - start, Qt::Uninitialized);
        if (HexStorage::read(snapshot, start, bytes.data(), bytes.size()) !=
            Error::None) {
            return -1;
        }
        const auto found = bytes.lastIndexOf(needle);
        if (found >= 0) {
            return start + found;
        }
        if (!start || end <= block) {
            break;
        }
        end -= block;
    }
    return -1;
}

QHexReadSessionResult QFileBuffer::readSession(
    quint64 budget, bool allowOwnerReads,
    std::shared_ptr<const std::atomic_bool> taskCancelled) const {
    QReadLocker lock(&m_mutex);
    if (!m_device) {
        return {{}, QHexReadError::InvalidDevice};
    }
    const auto independent = HexStorage::independent(m_root);
    if (!independent && (!allowOwnerReads || !m_ownerContext)) {
        return {{}, QHexReadError::OwnerThreadRequired};
    }
    const auto retained = quint64(m_store->memoryUsed());
    const auto nodes = m_root ? m_root->nodes : 0;
    if (retained > budget ||
        nodes > (budget - retained) / sizeof(HexStorage::Node)) {
        return {{}, QHexReadError::BudgetExceeded};
    }
    return {std::shared_ptr<const QHexReadSession>(new QHexReadSession(
                m_root, m_revision, independent ? nullptr : m_ownerContext,
                m_cancelled, std::move(taskCancelled))),
            QHexReadError::None};
}

bool QFileBuffer::write(QIODevice *output, qint64 offset, qint64 count) const {
    return writeRoot(root(), output, offset, count);
}

void QFileBuffer::cancelReaders() {
    QWriteLocker lock(&m_mutex);
    if (m_cancelled) {
        m_cancelled->store(true);
    }
    m_cancelled = std::make_shared<std::atomic_bool>(false);
}

bool QFileBuffer::preserveSource() {
    std::shared_ptr<HexStorage::Source> source;
    {
        QReadLocker lock(&m_mutex);
        source = m_source;
    }
    return source && source->preserve() == Error::None;
}

bool QFileBuffer::rebase() {
    QWriteLocker lock(&m_mutex);
    if (!m_device) {
        return false;
    }
    m_source = m_store->source(m_device);
    m_sourceLength = m_source->length;
    m_sourceModified = m_source->modified;
    m_root = HexStorage::leaf({m_source, 0, m_source->length});
    m_revision = nextRevision();
    return true;
}

bool QFileBuffer::adoptSavedFile(QFile *file) {
    if (!file || !ownerThread() || file->thread() != QThread::currentThread() ||
        !file->isReadable() || !file->isWritable() ||
        file->size() != length()) {
        return false;
    }
    // Undo ranges may still refer to the source being replaced. Preserve it
    // before the caller can close the device or remove the original file.
    const auto previous = ioDevice();
    if (!qobject_cast<QBuffer *>(previous) && !preserveSource()) {
        return false;
    }
    cancelReaders();
    QWriteLocker lock(&m_mutex);
    m_device = file;
    m_ownerContext.reset();
    m_mode = file->openMode();
    m_source = m_store->source(file);
    m_sourceLength = m_source->length;
    m_sourceModified = m_source->modified;
    m_root = HexStorage::leaf({m_source, 0, m_sourceLength});
    m_buffer.reset();
    m_revision = nextRevision();
    return true;
}

bool QFileBuffer::save(QIODevice *target) {
    if (!ownerThread()) {
        return false;
    }
    auto device = ioDevice();
    if (!device) {
        return false;
    }
    auto inputFile = qobject_cast<QFile *>(device);
    if (target && target->thread() != QThread::currentThread()) {
        return false;
    }
    auto outputFile = qobject_cast<QFile *>(target);
    if (outputFile && outputFile != inputFile && outputFile->isOpen()) {
        outputFile->close();
    }
    const auto sameFile = inputFile && outputFile &&
                          samePath(QFileInfo(inputFile->fileName()),
                                   QFileInfo(outputFile->fileName()));
    const auto inplace = !target || target == device || sameFile;
    const auto savedRevision = revision();
    const auto snapshot = root();
    const auto sourceLength = m_sourceLength;
    const auto sourceModified = m_sourceModified;
    if (inplace && inputFile) {
        const QFileInfo info(inputFile->fileName());
        if (info.size() != sourceLength ||
            info.lastModified() != sourceModified) {
            return false;
        }
    }
    if (inplace) {
        if (!isWritable()) {
            return false;
        }
        cancelReaders();
        if (inputFile || m_ownerContext) {
            if (!preserveSource()) {
                return false;
            }
        }
    }
    const auto file = inplace ? inputFile : outputFile;
    if (file) {
        QSaveFile output(file->fileName());
        output.setDirectWriteFallback(false);
        if (!output.open(QIODevice::WriteOnly) ||
            !writeRoot(snapshot, &output, 0, -1) ||
            revision() != savedRevision) {
            output.cancelWriting();
            return false;
        }
        if (inplace) {
            const QFileInfo info(inputFile->fileName());
            if (info.size() != sourceLength ||
                info.lastModified() != sourceModified) {
                output.cancelWriting();
                return false;
            }
            cancelReaders();
        }
        const auto mode = device->openMode();
        if (inplace) {
            device->close();
        }
        const auto committed = output.commit();
        const auto reopened = !inplace || device->open(mode);
        if (!committed || !reopened) {
            return false;
        }
        return !inplace || rebase();
    }
    auto output = inplace ? device : target;
    if (!output || output->thread() != QThread::currentThread()) {
        return false;
    }
    if (inplace) {
        // Custom devices may represent fixed-size resources. Never truncate or
        // reopen them just to save; their seek/write contract remains in force.
        const auto memory = qobject_cast<QBuffer *>(device);
        if (device->size() != HexStorage::length(snapshot) && !memory) {
            return false;
        }
        if (!output->seek(0) || !writeRoot(snapshot, output, 0, -1)) {
            return false;
        }
        if (memory) {
            memory->buffer().resize(HexStorage::length(snapshot));
        }
        return rebase();
    }
    if (output->isOpen()) {
        output->close();
    }
    const auto mode = output->isSequential()
                          ? QIODevice::WriteOnly
                          : QIODevice::WriteOnly | QIODevice::Truncate;
    if (!output->open(mode)) {
        return false;
    }
    const auto ok = writeRoot(snapshot, output, 0, -1);
    output->close();
    return ok;
}

QFuture<QFileBuffer::PreparedEdit> QFileBuffer::prepareAsync(
    const QByteArray &bytes,
    const std::shared_ptr<std::atomic_bool> &cancel) const {
    std::shared_ptr<HexStorage::Store> store;
    {
        QReadLocker lock(&m_mutex);
        store = m_store;
    }
    return QtConcurrent::run([store, bytes, cancel]() -> PreparedEdit {
        if (cancel && cancel->load()) {
            return {{}, Error::Cancelled};
        }
        if (!store) {
            return {{}, Error::InvalidDevice};
        }
        QBuffer input;
        input.setData(bytes);
        if (!input.open(QIODevice::ReadOnly)) {
            return {{}, Error::IoFailure};
        }
        const auto result = store->append(&input, bytes.size(), cancel);
        if (cancel && cancel->load()) {
            return {{}, Error::Cancelled};
        }
        return {result.root, result.error};
    });
}

QFuture<QFileBuffer::SaveCandidate>
QFileBuffer::prepareSave(const QString &path,
                         const std::shared_ptr<std::atomic_bool> &cancel) {
    SaveCandidate candidate;
    candidate.cancel =
        cancel ? cancel : std::make_shared<std::atomic_bool>(false);
    auto device = ioDevice();
    auto file = qobject_cast<QFile *>(device);
    auto owner = QThread::currentThread();
    if (!ownerThread() || !file) {
        candidate.error = Error::OwnerThreadRequired;
        return QtFuture::makeReadyValueFuture(candidate);
    }
    const QFileInfo info(file->fileName());
    candidate.sourcePath = info.absoluteFilePath();
    candidate.sourceModified = m_sourceModified;
    candidate.sourceLength = m_sourceLength;
    const auto target = path.isEmpty() ? candidate.sourcePath
                                       : QFileInfo(path).absoluteFilePath();
    candidate.inplace = samePath(info, QFileInfo(target));
    if (candidate.inplace && !isWritable()) {
        candidate.error = Error::PermissionDenied;
        return QtFuture::makeReadyValueFuture(candidate);
    }
    if (candidate.inplace) {
        cancelReaders();
    }
    Fragment snapshot;
    std::shared_ptr<HexStorage::Source> source;
    {
        QReadLocker lock(&m_mutex);
        candidate.revision = m_revision;
        snapshot = m_root;
        source = m_source;
    }
    return QtConcurrent::run(
        [candidate, target, snapshot, source, owner]() mutable {
            if (candidate.cancel->load()) {
                candidate.error = Error::Cancelled;
                return candidate;
            }
            if (candidate.inplace) {
                candidate.error = source->preserve(candidate.cancel);
                if (candidate.error != Error::None) {
                    return candidate;
                }
            }
            candidate.file = std::shared_ptr<QSaveFile>(
                new QSaveFile(target), [](QSaveFile *file) {
                    if (file->thread() == QThread::currentThread()) {
                        delete file;
                    } else {
                        QMetaObject::invokeMethod(file, &QObject::deleteLater,
                                                  Qt::QueuedConnection);
                    }
                });
            candidate.file->setDirectWriteFallback(false);
            if (!candidate.file->open(QIODevice::WriteOnly) ||
                !writeRoot(snapshot, candidate.file.get(), 0, -1,
                           candidate.cancel)) {
                candidate.file->cancelWriting();
                candidate.error = candidate.cancel->load() ? Error::Cancelled
                                                           : Error::IoFailure;
            }
            candidate.file->moveToThread(owner);
            return candidate;
        });
}

QFileBuffer::Error QFileBuffer::commitSave(const SaveCandidate &candidate) {
    if (candidate.error != Error::None) {
        return candidate.error;
    }
    if (!ownerThread() || !candidate.file ||
        candidate.file->thread() != QThread::currentThread()) {
        return Error::OwnerThreadRequired;
    }
    if (candidate.cancel->load()) {
        return Error::Cancelled;
    }
    {
        QReadLocker lock(&m_mutex);
        if (m_revision != candidate.revision) {
            return Error::Conflict;
        }
    }
    const QFileInfo source(candidate.sourcePath);
    if (!source.exists() || source.size() != candidate.sourceLength ||
        source.lastModified() != candidate.sourceModified) {
        return Error::SourceChanged;
    }
    auto device = ioDevice();
    const auto mode = device->openMode();
    if (candidate.inplace) {
        cancelReaders();
        device->close();
    }
    const auto ok = candidate.file->commit();
    const auto reopened = !candidate.inplace || device->open(mode);
    if (!ok || !reopened) {
        return Error::IoFailure;
    }
    if (candidate.inplace && !rebase()) {
        return Error::IoFailure;
    }
    return Error::None;
}
