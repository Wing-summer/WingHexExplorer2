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

#ifndef QHEXREADSESSION_H
#define QHEXREADSESSION_H

#include <atomic>
#include <memory>

#include <QByteArray>
#include <QIODevice>
#include <QList>
#include <QObject>
#include <QtTypes>

#include "qhexstorage.h"

enum class QHexReadError {
    None,
    InvalidDevice,
    OwnerThreadRequired,
    BudgetExceeded,
    SourceChanged,
    OpenFailed,
    InvalidMapping,
    Cancelled
};

struct QHexReadDeviceResult {
    std::unique_ptr<QIODevice> device;
    QHexReadError error = QHexReadError::None;
};

// Immutable tree view. Each consumer constructs its own QIODevice.
class QHexReadSession : public std::enable_shared_from_this<QHexReadSession> {
public:
    Q_DISABLE_COPY_MOVE(QHexReadSession)

    qint64 length() const;
    quint64 revision() const;

    struct SearchResult {
        QList<qint64> offsets;
        QHexReadError error = QHexReadError::None;
    };

    SearchResult findAll(qint64 begin, qint64 end, const QByteArray &values,
                         const QByteArray &masks = {}, bool overlap = false,
                         qsizetype limit = 1000) const;
    bool sourceUnchanged() const;
    QHexReadDeviceResult createDevice() const;

private:
    friend class QFileBuffer;

    bool isCancelled() const;

    QHexReadSession(HexStorage::Root root, quint64 revision,
                    std::shared_ptr<QObject> ownerContext,
                    std::shared_ptr<const std::atomic_bool> cancelled,
                    std::shared_ptr<const std::atomic_bool> taskCancelled);

    class ReadDevice final : public QIODevice {
    public:
        explicit ReadDevice(std::shared_ptr<const QHexReadSession> session);
        virtual qint64 size() const override;
        virtual bool isSequential() const override;
        virtual bool seek(qint64 offset) override;

    protected:
        virtual qint64 readData(char *out, qint64 maximum) override;
        virtual qint64 writeData(const char *, qint64) override;

    private:
        HexStorage::Error readOnOwnerThread(qint64 offset, char *out,
                                            qint64 count);
        HexStorage::Error readInBlocks(qint64 offset, char *out,
                                       qint64 count) const;

        const std::shared_ptr<const QHexReadSession> m_session;
    };

    const HexStorage::Root m_root;
    const quint64 m_revision;
    const std::shared_ptr<QObject> m_ownerContext;
    const std::shared_ptr<const std::atomic_bool> m_cancelled;
    const std::shared_ptr<const std::atomic_bool> m_taskCancelled;
};

struct QHexReadSessionResult {
    std::shared_ptr<const QHexReadSession> session;
    QHexReadError error = QHexReadError::None;
};

#endif // QHEXREADSESSION_H
