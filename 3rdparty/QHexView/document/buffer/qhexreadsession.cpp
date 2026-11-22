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

#include "qhexreadsession.h"

#include <algorithm>
#include <cstring>
#include <utility>

#include <QByteArrayMatcher>
#include <QLoggingCategory>
#include <QMutex>
#include <QThread>
#include <QWaitCondition>

Q_LOGGING_CATEGORY(lcQHexRead, "wing.qhexview.read")

namespace {
struct ReadRequest {
    QMutex mutex;
    QWaitCondition ready;
    QByteArray bytes;
    bool done = false;
    HexStorage::Error error = HexStorage::Error::None;
};

} // namespace

QHexReadSession::QHexReadSession(
    HexStorage::Root root, quint64 revision,
    std::shared_ptr<QObject> ownerContext,
    std::shared_ptr<const std::atomic_bool> cancelled,
    std::shared_ptr<const std::atomic_bool> taskCancelled)
    : m_root(std::move(root)), m_revision(revision),
      m_ownerContext(std::move(ownerContext)),
      m_cancelled(std::move(cancelled)),
      m_taskCancelled(std::move(taskCancelled)) {}

qint64 QHexReadSession::length() const { return HexStorage::length(m_root); }

quint64 QHexReadSession::revision() const { return m_revision; }

bool QHexReadSession::isCancelled() const {
    return m_cancelled->load() || (m_taskCancelled && m_taskCancelled->load());
}

QHexReadSession::ReadDevice::ReadDevice(
    std::shared_ptr<const QHexReadSession> session)
    : m_session(std::move(session)) {}

qint64 QHexReadSession::ReadDevice::size() const { return m_session->length(); }

bool QHexReadSession::ReadDevice::isSequential() const { return false; }

bool QHexReadSession::ReadDevice::seek(qint64 offset) {
    return offset >= 0 && offset <= size() && QIODevice::seek(offset);
}

qint64 QHexReadSession::ReadDevice::writeData(const char *, qint64) {
    return -1;
}

qint64 QHexReadSession::ReadDevice::readData(char *out, qint64 maximum) {
    const auto offset = pos();
    const auto &owner = m_session->m_ownerContext;
    auto count = std::min(maximum, size() - offset);
    auto error = HexStorage::Error::Cancelled;
    if (!m_session->isCancelled()) {
        if (owner && owner->thread() != QThread::currentThread()) {
            count = std::min(count, HexStorage::BlockSize);
            error = readOnOwnerThread(offset, out, count);
        } else {
            error = readInBlocks(offset, out, count);
        }
    }
    if (error != HexStorage::Error::None) {
        setErrorString(QStringLiteral("Could not read the source range (%1).")
                           .arg(int(error)));
        return -1;
    }
    return count;
}

HexStorage::Error QHexReadSession::ReadDevice::readOnOwnerThread(qint64 offset,
                                                                 char *out,
                                                                 qint64 count) {
    if (count == 0) {
        return HexStorage::Error::None;
    }
    const auto request = std::make_shared<ReadRequest>();
    const std::weak_ptr<const QHexReadSession> pendingSession = m_session;
    if (!QMetaObject::invokeMethod(
            m_session->m_ownerContext.get(),
            [request, pendingSession, offset, count] {
                const auto session = pendingSession.lock();
                QByteArray bytes;
                auto error = HexStorage::Error::Cancelled;
                if (session && !session->isCancelled()) {
                    bytes.resize(count);
                    error = HexStorage::read(session->m_root, offset,
                                             bytes.data(), count);
                }
                QMutexLocker lock(&request->mutex);
                request->bytes = std::move(bytes);
                request->error = error;
                request->done = true;
                request->ready.wakeAll();
            },
            Qt::QueuedConnection)) {
        return HexStorage::Error::InvalidDevice;
    }
    QMutexLocker lock(&request->mutex);
    while (!request->done && !m_session->isCancelled()) {
        request->ready.wait(&request->mutex, 20);
    }
    if (m_session->isCancelled()) {
        return HexStorage::Error::Cancelled;
    }
    if (request->error == HexStorage::Error::None) {
        std::memcpy(out, request->bytes.constData(), size_t(count));
    }
    return request->error;
}

HexStorage::Error
QHexReadSession::ReadDevice::readInBlocks(qint64 offset, char *out,
                                          qint64 count) const {
    for (qint64 done = 0; done < count;) {
        if (m_session->isCancelled()) {
            return HexStorage::Error::Cancelled;
        }
        const auto block = std::min(HexStorage::BlockSize, count - done);
        const auto error = HexStorage::read(m_session->m_root, offset + done,
                                            out + done, block);
        if (error != HexStorage::Error::None) {
            return error;
        }
        done += block;
    }
    return HexStorage::Error::None;
}

bool QHexReadSession::sourceUnchanged() const {
    return !isCancelled() && HexStorage::unchanged(m_root);
}

QHexReadDeviceResult QHexReadSession::createDevice() const {
    if (isCancelled()) {
        return {{}, QHexReadError::Cancelled};
    }
    if (!sourceUnchanged()) {
        qCWarning(lcQHexRead)
            << "Cannot open read session: the source file changed.";
        return {{}, QHexReadError::SourceChanged};
    }
    auto device = std::make_unique<ReadDevice>(shared_from_this());
    if (!device->open(QIODevice::ReadOnly | QIODevice::Unbuffered)) {
        return {{}, QHexReadError::OpenFailed};
    }
    return {std::move(device), QHexReadError::None};
}

QHexReadSession::SearchResult QHexReadSession::findAll(qint64 begin, qint64 end,
                                                       const QByteArray &values,
                                                       const QByteArray &masks,
                                                       bool overlap,
                                                       qsizetype limit) const {
    SearchResult result;
    const auto size = length();
    if (end == -1) {
        end = size;
    }
    if (begin < 0 || end < begin || end > size || values.isEmpty() ||
        (!masks.isEmpty() && masks.size() != values.size()) || limit <= 0) {
        result.error = QHexReadError::InvalidMapping;
        return result;
    }
    auto opened = createDevice();
    if (!opened.device) {
        result.error = opened.error;
        return result;
    }
    auto &device = *opened.device;
    const auto width = qint64(values.size());
    const auto block = std::max(HexStorage::BlockSize, width);
    const auto masked = !masks.isEmpty();
    const QByteArrayMatcher matcher(masked ? QByteArray() : values);
    QByteArray bytes;
    qint64 next = begin;
    while (next <= end && width <= end - next) {
        if (isCancelled()) {
            result.error = QHexReadError::Cancelled;
            break;
        }
        const auto remaining = end - next;
        const auto wanted =
            remaining <= block ? remaining
                               : block + std::min(width - 1, remaining - block);
        if (!device.seek(next)) {
            result.error = QHexReadError::InvalidMapping;
            break;
        }
        bytes.resize(wanted);
        qint64 done = 0;
        while (done < wanted) {
            const auto n = device.read(bytes.data() + done, wanted - done);
            if (n <= 0) {
                result.error = isCancelled() ? QHexReadError::Cancelled
                                             : QHexReadError::InvalidDevice;
                break;
            }
            done += n;
        }
        if (result.error != QHexReadError::None) {
            break;
        }
        qsizetype local = 0;
        const auto starts = std::min(block, wanted - width + 1);
        while (local < starts) {
            if (isCancelled()) {
                result.error = QHexReadError::Cancelled;
                break;
            }
            qsizetype found = -1;
            if (!masked) {
                found = matcher.indexIn(bytes, local);
            } else {
                for (auto i = local; i < starts; ++i) {
                    bool match = true;
                    for (qsizetype j = 0; j < values.size(); ++j) {
                        if ((quint8(bytes[i + j]) & quint8(masks[j])) !=
                            quint8(values[j])) {
                            match = false;
                            break;
                        }
                    }
                    if (match) {
                        found = i;
                        break;
                    }
                    if ((i & 4095) == 0 && isCancelled()) {
                        break;
                    }
                }
            }
            if (found < 0 || found >= starts) {
                break;
            }
            result.offsets.append(next + found);
            if (result.offsets.size() >= limit) {
                return result;
            }
            local = found + (overlap ? 1 : width);
        }
        if (result.error != QHexReadError::None) {
            break;
        }
        next += std::min(remaining, std::max(qint64(local), block));
    }
    if (isCancelled()) {
        result.error = QHexReadError::Cancelled;
    }
    if (result.error != QHexReadError::None) {
        result.offsets.clear();
    }
    return result;
}
