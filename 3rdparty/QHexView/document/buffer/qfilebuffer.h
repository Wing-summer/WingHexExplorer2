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

#ifndef QFILEBUFFER_H
#define QFILEBUFFER_H

#include <atomic>
#include <memory>

#include <QBuffer>
#include <QByteArray>
#include <QDateTime>
#include <QFile>
#include <QFuture>
#include <QIODevice>
#include <QObject>
#include <QPointer>
#include <QReadWriteLock>
#include <QSaveFile>
#include <QString>
#include <QtTypes>

#include "qhexreadsession.h"

class QFileBuffer {
public:
    using Fragment = HexStorage::Root;
    using Error = HexStorage::Error;

    struct PreparedEdit {
        Fragment data;
        Error error = Error::None;
    };

    struct SaveCandidate {
        std::shared_ptr<QSaveFile> file;
        std::shared_ptr<std::atomic_bool> cancel;
        QString sourcePath;
        QDateTime sourceModified;
        qint64 sourceLength = 0;
        quint64 revision = 0;
        bool inplace = false;
        Error error = Error::None;
    };

public:
    explicit QFileBuffer(int memoryMiB = HexStorage::DefaultMemoryMiB);
    virtual ~QFileBuffer();

public:
    QFuture<SaveCandidate>
    prepareSave(const QString &path,
                const std::shared_ptr<std::atomic_bool> &cancel = {});
    Error commitSave(const SaveCandidate &candidate);

public:
    // External devices keep their existing host/plugin ownership.
    bool open(QIODevice *iodevice, bool readonly);
    bool open(bool readonly);
    bool close();
    bool save(QIODevice *iodevice);
    bool adoptSavedFile(QFile *file);
    bool write(QIODevice *output, qint64 offset = 0, qint64 count = -1) const;
    QHexReadSessionResult readSession(
        quint64 budget, bool allowOwnerReads = false,
        std::shared_ptr<const std::atomic_bool> taskCancelled = {}) const;
    QFuture<PreparedEdit>
    prepareAsync(const QByteArray &bytes,
                 const std::shared_ptr<std::atomic_bool> &cancel = {}) const;

    uchar at(qsizetype idx) const;
    uchar operator[](qsizetype pos) const;
    QIODevice *ioDevice() const;
    bool isOpened() const;
    bool isReadable() const;
    bool isWritable() const;
    QIODevice::OpenMode openMode() const;
    bool isEmpty() const;
    qsizetype length() const;
    QByteArray read(qsizetype offset, qsizetype length) const;
    bool insert(qsizetype offset, const QByteArray &data);
    bool remove(qsizetype offset, qsizetype length);
    bool replace(qsizetype offset, const QByteArray &data);
    qsizetype indexOf(const QByteArray &ba, qsizetype from) const;
    qsizetype lastIndexOf(const QByteArray &ba, qsizetype from) const;

    Fragment fragment(qint64 offset, qint64 count) const;
    PreparedEdit prepare(const QByteArray &bytes) const;
    PreparedEdit
    prepare(QIODevice *input, qint64 count,
            const std::shared_ptr<std::atomic_bool> &cancel = {}) const;
    bool splice(qint64 offset, qint64 count, const Fragment &data);
    quint64 revision() const;
    int memoryMiB() const;
    qint64 memoryUsed() const;

private:
    bool ownerThread() const;
    void cancelReaders();
    bool preserveSource();
    bool rebase();
    Fragment root() const;

private:
    const int m_memoryMiB;
    mutable QReadWriteLock m_mutex;
    QPointer<QIODevice> m_device;
    std::unique_ptr<QBuffer> m_buffer;
    std::shared_ptr<QObject> m_ownerContext;
    std::shared_ptr<HexStorage::Store> m_store;
    std::shared_ptr<HexStorage::Source> m_source;
    Fragment m_root;
    quint64 m_revision = 0;
    QIODevice::OpenMode m_mode = QIODevice::NotOpen;
    qint64 m_sourceLength = 0;
    QDateTime m_sourceModified;
    std::shared_ptr<std::atomic_bool> m_cancelled;
};
#endif // QFILEBUFFER_H
