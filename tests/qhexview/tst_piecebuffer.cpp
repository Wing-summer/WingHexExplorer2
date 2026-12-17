#include <cstring>
#include <random>
#include <thread>

#include <QBuffer>
#include <QSemaphore>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QtConcurrent/QtConcurrentRun>
#include <QtTest>

#include "document/buffer/qfilebuffer.h"
#include "document/qhexdocument.h"
#include "qhexview.h"

namespace {
class OwnerDevice final : public QIODevice {
public:
    QByteArray bytes = QByteArray(200000, 'A');
    bool wrongThread = false;
    bool failWrites = false;
    qint64 bytesRead = 0;

    virtual inline qint64 size() const override { return bytes.size(); }

    virtual inline bool isSequential() const override { return false; }

    virtual inline qint64 readData(char *out, qint64 count) override {
        wrongThread |= thread() != QThread::currentThread();
        const auto n = std::min(count, size() - pos());
        bytesRead += n;
        std::memcpy(out, bytes.constData() + pos(), size_t(n));
        return n;
    }

    virtual inline qint64 writeData(const char *input, qint64 count) override {
        wrongThread |= thread() != QThread::currentThread();
        if (failWrites) {
            return -1;
        }
        const auto n = std::min({count, size() - pos(), qint64(7)});
        std::memcpy(bytes.data() + pos(), input, size_t(n));
        return n;
    }
};

bool validTree(const HexStorage::Root &root) {
    if (!root) {
        return true;
    }
    if (root->piece.source) {
        return root->height == 1 && root->nodes == 1 &&
               root->length == root->piece.length && root->length > 0;
    }
    return root->left && root->right &&
           std::abs(root->left->height - root->right->height) <= 1 &&
           root->height ==
               1 + std::max(root->left->height, root->right->height) &&
           root->length == root->left->length + root->right->length &&
           root->nodes == 1 + root->left->nodes + root->right->nodes &&
           validTree(root->left) && validTree(root->right);
}

class ShortOutput final : public QIODevice {
public:
    QByteArray bytes;
    bool fail = false;

    virtual inline qint64 readData(char *, qint64) override { return -1; }

    virtual inline qint64 writeData(const char *input, qint64 count) override {
        if (fail) {
            return -1;
        }
        const auto n = std::min(count, qint64(3));
        bytes.append(input, n);
        return n;
    }
};
} // namespace

class PieceBufferTests : public QObject {
    Q_OBJECT
private slots:

    void randomEditsAndSnapshots() {
        QFileBuffer buffer(1);
        QVERIFY(buffer.open(false));
        QByteArray expected;
        std::mt19937 random(74281);
        QList<QPair<std::shared_ptr<const QHexReadSession>, QByteArray>>
            retained;
        for (int i = 0; i < 6000; ++i) {
            const auto offset = qsizetype(random() % (expected.size() + 1));
            const auto count =
                std::min(qsizetype(random() % 87), expected.size() - offset);
            const auto bytes =
                QByteArray(1 + random() % 83, char(random() % 256));
            switch (random() % 3) {
            case 0:
                QVERIFY(buffer.insert(offset, bytes));
                expected.insert(offset, bytes);
                break;
            case 1:
                QVERIFY(buffer.remove(offset, count));
                expected.remove(offset, count);
                break;
            default: {
                const auto replacement = bytes.first(
                    std::min(bytes.size(), expected.size() - offset));
                QVERIFY(buffer.replace(offset, replacement));
                expected.replace(offset, replacement.size(), replacement);
            } break;
            }
            QCOMPARE(buffer.read(0, -1), expected);
            const auto session =
                buffer.readSession(1024 * HexStorage::MiB).session;
            QVERIFY(session);
            QVERIFY(validTree(buffer.fragment(0, buffer.length())));
            if (i % 500 == 0) {
                retained.append({session, expected});
            }
        }
        for (const auto &entry : retained) {
            auto device = entry.first->createDevice().device;
            QVERIFY(device);
            QCOMPARE(device->readAll(), entry.second);
        }
        QVERIFY(!buffer.insert(-1, "x"));
        QVERIFY(!buffer.remove(0, -1));
        QVERIFY(!buffer.remove(0, buffer.length() + 1));
        QVERIFY(!buffer.replace(buffer.length(), "x"));
        QVERIFY(buffer.read(-1, 1).isEmpty());
        QCOMPARE(buffer.at(buffer.length()), uchar(0));
    }

    void readersKeepTheirVersionDuringWrites() {
        QFileBuffer buffer(1);
        QVERIFY(buffer.open(false));
        QVERIFY(buffer.insert(0, QByteArray(2 * HexStorage::MiB, 'A')));
        const auto session = buffer.readSession(16 * HexStorage::MiB).session;
        QVERIFY(session);
        auto future = QtConcurrent::run([session] {
            auto device = session->createDevice().device;
            if (!device) {
                return false;
            }
            for (int i = 0; i < 1500; ++i) {
                if (!device->seek((i * 7919) % (2 * HexStorage::MiB - 1024)) ||
                    device->read(1024) != QByteArray(1024, 'A')) {
                    return false;
                }
            }
            return true;
        });
        for (int i = 0; i < 1000; ++i) {
            QVERIFY(buffer.insert(i * 13, "edit"));
            QVERIFY(buffer.remove(i * 13 + 4, 1));
        }
        future.waitForFinished();
        QVERIFY(future.result());
    }

    void spillBudgetAndLifetime() {
        QFileBuffer buffer(1);
        QVERIFY(buffer.open(false));
        QVERIFY(buffer.insert(0, QByteArray(HexStorage::MiB, 'A')));
        QCOMPARE(buffer.memoryUsed(), HexStorage::MiB);
        QVERIFY(buffer.insert(buffer.length(), QByteArray(200000, 'B')));
        QVERIFY(buffer.memoryUsed() <= HexStorage::MiB);
        auto tail = buffer.fragment(HexStorage::MiB, 200000);
        QVERIFY(tail && tail->piece.source->temporary);
        const auto path = tail->piece.source->fileName;
        QVERIFY(QFile::exists(path));
        QVERIFY(buffer.remove(HexStorage::MiB, 200000));
        QVERIFY(QFile::exists(path));
        tail.reset();
        QVERIFY(!QFile::exists(path));
        QVERIFY(buffer.remove(0, HexStorage::MiB));
        QCOMPARE(buffer.memoryUsed(), qint64(0));
        QBuffer input;
        input.setData(QByteArray(2 * HexStorage::MiB, 'C'));
        QVERIFY(input.open(QIODevice::ReadOnly));
        const auto added = buffer.prepare(&input, input.size());
        QCOMPARE(added.error, QFileBuffer::Error::None);
        QVERIFY(buffer.splice(0, 0, added.data));
        QCOMPARE(buffer.read(buffer.length() - 12, 12), QByteArray(12, 'C'));
        QVERIFY(buffer.memoryUsed() <= HexStorage::MiB);
        QCOMPARE(QFileBuffer(-4).memoryMiB(), HexStorage::MinimumMemoryMiB);
        QCOMPARE(QFileBuffer(2000).memoryMiB(), HexStorage::MaximumMemoryMiB);
    }

    void sparseLargeFileAndRangeOutput() {
        QTemporaryFile file;
        QVERIFY(file.open());
        const qint64 size = 5 * 1024 * HexStorage::MiB;
        QVERIFY(file.resize(size));
        QVERIFY(file.seek(size - 4));
        QCOMPARE(file.write("TAIL"), qint64(4));
        QVERIFY(file.flush());
        file.close();
        QFileBuffer buffer;
        QVERIFY(buffer.open(&file, false));
        QCOMPARE(buffer.read(size - 4, 4), QByteArray("TAIL"));
        QVERIFY(buffer.insert(size - 4, "new"));
        QVERIFY(buffer.remove(1024, size - 2048));
        QCOMPARE(buffer.length(), qint64(2051));
        QCOMPARE(buffer.read(buffer.length() - 7, 7), QByteArray("newTAIL"));
        QCOMPARE(buffer.memoryUsed(), qint64(3));
        ShortOutput output;
        QVERIFY(output.open(QIODevice::WriteOnly));
        QVERIFY(buffer.write(&output, buffer.length() - 7, 3));
        QCOMPARE(output.bytes, QByteArray("new"));
        output.fail = true;
        QVERIFY(!buffer.write(&output));
    }

    void externalMemoryDeviceSave() {
        QBuffer device;
        device.setData("original");
        QFileBuffer buffer;
        QVERIFY(buffer.open(&device, false));
        auto original = buffer.fragment(0, buffer.length());
        QVERIFY(buffer.insert(0, "new"));
        QVERIFY(buffer.save(nullptr));
        QCOMPARE(device.data(), QByteArray("neworiginal"));
        QVERIFY(buffer.remove(0, 5));
        QVERIFY(buffer.save(nullptr));
        QCOMPARE(device.data(), QByteArray("iginal"));
        QByteArray bytes(8, Qt::Uninitialized);
        QCOMPARE(HexStorage::read(original, 0, bytes.data(), 8),
                 HexStorage::Error::None);
        QCOMPARE(bytes, QByteArray("original"));
    }

    void searchBoundariesAndCancellation() {
        QFileBuffer buffer;
        QVERIFY(buffer.open(false));
        QByteArray bytes(2 * HexStorage::BlockSize, 'X');
        bytes.replace(HexStorage::BlockSize - 2, 6, "ABCDEF");
        QVERIFY(buffer.insert(0, bytes));
        QVERIFY(buffer.insert(30, "ABCDEF"));
        QCOMPARE(buffer.indexOf("ABCDEF", 31), HexStorage::BlockSize + 4);
        QCOMPARE(buffer.lastIndexOf("ABCDEF", buffer.length()),
                 HexStorage::BlockSize + 4);
        const auto captured = buffer.readSession(4 * HexStorage::MiB).session;
        QVERIFY(captured);
        auto results = captured->findAll(0, -1, "ABCDEF");
        QCOMPARE(results.error, QHexReadError::None);
        QCOMPARE(results.offsets,
                 (QList<qint64>{30, HexStorage::BlockSize + 4}));
        auto masked =
            captured->findAll(0, -1, QByteArray("A\0CDEF", 6),
                              QByteArray("\xff\0\xff\xff\xff\xff", 6), true);
        QCOMPARE(masked.offsets, results.offsets);
        QVERIFY(buffer.close());
        QVERIFY(buffer.open(false));
        QCOMPARE(captured->createDevice().error, QHexReadError::Cancelled);
    }

    void textViewportReadsStayLocal() {
        OwnerDevice input;
        input.bytes = QByteArray(16 * 1024 * 1024, 'x');
        auto doc = QSharedPointer<QHexDocument>(
            QHexDocument::fromDevice(&input, true, 1));
        QVERIFY(doc);
        QHexView view;
        view.resize(640, 360);
        view.setDocument(doc);
        view.setViewMode(QHexView::ViewMode::Text);
        view.show();
        QCoreApplication::processEvents();
        input.bytesRead = 0;
        view.cursor()->moveTo(qsizetype(12 * 1024 * 1024));
        QVERIFY(!view.viewport()->grab().isNull());
        QVERIFY(input.bytesRead > 0);
        QVERIFY(input.bytesRead < 1024 * 1024);
        const auto before = input.bytesRead;
        view.renderer()->blinkCursor();
        QVERIFY(!view.viewport()->grab().isNull());
        QCOMPARE(input.bytesRead, before);
    }

    void ownerThreadQueriesAndDeviceSaving() {
        OwnerDevice input;
        QFileBuffer buffer;
        QVERIFY(buffer.open(&input, false));
        QCOMPARE(buffer.readSession(4 * HexStorage::MiB).error,
                 QHexReadError::OwnerThreadRequired);
        auto session = buffer.readSession(4 * HexStorage::MiB, true).session;
        QVERIFY(session);
        auto future = QtConcurrent::run(
            [session] { return session->findAll(0, -1, "AAA", {}, false, 3); });
        QTRY_VERIFY(future.isFinished());
        QCOMPARE(future.result().offsets, (QList<qint64>{0, 3, 6}));
        QVERIFY(!input.wrongThread);
        auto cancelled = std::make_shared<std::atomic_bool>(true);
        auto cancellable =
            buffer.readSession(4 * HexStorage::MiB, true, cancelled).session;
        QVERIFY(cancellable);
        auto cancelledFuture = QtConcurrent::run(
            [cancellable] { return cancellable->findAll(0, -1, "A"); });
        QTRY_VERIFY(cancelledFuture.isFinished());
        QCOMPARE(cancelledFuture.result().error, QHexReadError::Cancelled);
        QCOMPARE(session->createDevice().error, QHexReadError::None);
        input.bytes[123] = 'B';
        QCOMPARE(buffer.read(123, 1), QByteArray("B"));
        QVERIFY(buffer.replace(0, "new"));
        auto old = buffer.fragment(0, buffer.length());
        QVERIFY(buffer.save(nullptr));
        QCOMPARE(input.bytes.first(3), QByteArray("new"));
        QVERIFY(!input.wrongThread);
        QVERIFY(buffer.replace(0, "bad"));
        input.failWrites = true;
        QVERIFY(!buffer.save(nullptr));
        QCOMPARE(buffer.read(0, 3), QByteArray("bad"));
    }

    void closingDeviceCancelsPendingOwnerRead() {
        auto input = std::make_unique<OwnerDevice>();
        QFileBuffer buffer;
        QVERIFY(buffer.open(input.get(), false));
        const auto session =
            buffer.readSession(4 * HexStorage::MiB, true).session;
        QVERIFY(session);
        const auto started = std::make_shared<QSemaphore>();
        auto future = QtConcurrent::run([session, started] {
            auto device = session->createDevice().device;
            started->release();
            return device ? device->read(32) : QByteArray();
        });
        QVERIFY(started->tryAcquire(1, 5000));
        QVERIFY(buffer.close());
        input.reset();
        QTRY_VERIFY(future.isFinished());
        QVERIFY(future.result().isEmpty());
    }

    void undoAcrossRepeatedSaves() {
        QTemporaryDir directory;
        const auto path = directory.filePath(QStringLiteral("data.bin"));
        {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            QCOMPARE(file.write("0123456789"), qint64(10));
        }
        std::unique_ptr<QHexDocument> doc(
            QHexDocument::fromFile(path, false, 1));
        QVERIFY(doc);
        QHexCursor cursor;
        QVERIFY(doc->Remove(&cursor, 2, 4));
        QCOMPARE(doc->read(0), QByteArray("016789"));
        QVERIFY(doc->saveTo(nullptr, true));
        doc->undo();
        QCOMPARE(doc->read(0), QByteArray("0123456789"));
        QVERIFY(doc->saveTo(nullptr, true));
        doc->redo();
        QCOMPARE(doc->read(0), QByteArray("016789"));
        QVERIFY(doc->Replace(&cursor, 0, QByteArray("ABC"), 1));
        QVERIFY(doc->Replace(&cursor, 0, QByteArray("DEF"), 1));
        doc->undo();
        QCOMPARE(doc->read(0), QByteArray("016789"));
        doc->redo();
        QCOMPARE(doc->read(0), QByteArray("DEF789"));
    }

    void saveAsRetainsBudgetAndUndo() {
        QTemporaryDir directory;
        QFile target(directory.filePath(QStringLiteral("saved.bin")));
        auto doc = std::unique_ptr<QHexDocument>(
            QHexDocument::fromInternalBuffer(false, 1));
        QHexCursor cursor;
        QVERIFY(doc->insert(0, QByteArray(HexStorage::MiB, 'A')));
        QVERIFY(doc->Replace(&cursor, 0, QByteArray("new")));
        QVERIFY(doc->saveTo(&target, false));
        QVERIFY(target.open(QIODevice::ReadWrite));
        QVERIFY(doc->buffer()->adoptSavedFile(&target));
        QCOMPARE(doc->buffer()->memoryMiB(), 1);
        QCOMPARE(doc->buffer()->memoryUsed(), HexStorage::MiB);
        doc->undo();
        QCOMPARE(doc->read(0, 3), QByteArray("AAA"));
        doc->redo();
        QCOMPARE(doc->read(0, 3), QByteArray("new"));
    }

    void undoAfterOriginalFileIsRemoved() {
        QTemporaryDir directory;
        const auto originalPath =
            directory.filePath(QStringLiteral("original.bin"));
        {
            QFile original(originalPath);
            QVERIFY(original.open(QIODevice::WriteOnly));
            QCOMPARE(original.write("original"), qint64(8));
        }
        QFile target(directory.filePath(QStringLiteral("saved.bin")));
        std::unique_ptr<QHexDocument> doc(
            QHexDocument::fromFile(originalPath, false));
        QVERIFY(doc);
        QHexCursor cursor;
        QVERIFY(doc->Replace(&cursor, 0, QByteArray("edited!!")));
        QVERIFY(doc->saveTo(&target, false));
        QVERIFY(target.open(QIODevice::ReadWrite));
        auto original = doc->buffer()->ioDevice();
        QVERIFY(doc->buffer()->adoptSavedFile(&target));
        original->close();
        QVERIFY(QFile::remove(originalPath));
        doc->undo();
        QCOMPARE(doc->read(0), QByteArray("original"));
        doc->redo();
        QCOMPARE(doc->read(0), QByteArray("edited!!"));
    }

    void undoCommandsCaptureBeforeApplying() {
        auto doc = std::unique_ptr<QHexDocument>(
            QHexDocument::fromInternalBuffer(false));
        QHexCursor cursor;
        QVERIFY(doc->insert(0, QByteArray("abcdefghijkl")));
        auto macro = new QUndoCommand;
        QVERIFY(doc->MakeRemove(macro, &cursor, 1, 2));
        QVERIFY(doc->MakeReplace(macro, &cursor, 2, QByteArray("XY")));
        QVERIFY(doc->MakeRemove(macro, &cursor, 5, 2));
        doc->pushMakeUndo(macro);
        QCOMPARE(doc->read(0), QByteArray("adXYgjkl"));
        doc->undo();
        QCOMPARE(doc->read(0), QByteArray("abcdefghijkl"));
        doc->redo();
        QCOMPARE(doc->read(0), QByteArray("adXYgjkl"));
    }

    void asynchronousEditConflictAndUndo() {
        std::unique_ptr<QHexDocument> doc(
            QHexDocument::fromInternalBuffer(false, 1));
        QHexCursor cursor;
        QVERIFY(doc->insert(0, "original"));
        const auto version = doc->buffer()->revision();
        QFileBuffer other;
        QVERIFY(other.open(false));
        QVERIFY(other.revision() != version);
        const auto prepared = doc->buffer()->prepare("new");
        QVERIFY(doc->insert(0, "X"));
        QCOMPARE(doc->commitEdit(QHexDocument::EditKind::Replace, 0, 3,
                                 prepared, version, &cursor),
                 QFileBuffer::Error::Conflict);
        auto future =
            doc->editAsync(QHexDocument::EditKind::Insert, 0, 0,
                           QByteArray(2 * HexStorage::MiB, 'B'), &cursor);
        QTRY_VERIFY(future.isFinished());
        QCOMPARE(future.result(), QFileBuffer::Error::None);
        QVERIFY(doc->buffer()->memoryUsed() <= HexStorage::MiB);
        doc->undo();
        QCOMPARE(doc->read(0), QByteArray("Xoriginal"));
        auto cancel = std::make_shared<std::atomic_bool>(true);
        future = doc->editAsync(QHexDocument::EditKind::Insert, 0, 0,
                                "cancelled", &cursor, cancel);
        QTRY_VERIFY(future.isFinished());
        QCOMPARE(future.result(), QFileBuffer::Error::Cancelled);
        QCOMPARE(doc->read(0), QByteArray("Xoriginal"));
    }

    void externalChangeRejectsPreparedSave() {
        QTemporaryDir directory;
        const auto path = directory.filePath(QStringLiteral("data.bin"));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write("original"), qint64(8));
        file.close();

        std::unique_ptr<QHexDocument> doc(QHexDocument::fromFile(path, false));
        QVERIFY(doc);
        QVERIFY(doc->replace(0, "edited!!"));
        auto candidate = doc->buffer()->prepareSave({});
        candidate.waitForFinished();
        QCOMPARE(candidate.result().error, QFileBuffer::Error::None);

        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QCOMPARE(file.write("external change"), qint64(15));
        file.close();
        QCOMPARE(doc->buffer()->commitSave(candidate.result()),
                 QFileBuffer::Error::SourceChanged);
        QVERIFY(!doc->saveTo(nullptr, true));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), QByteArray("external change"));
        QCOMPARE(doc->read(0), QByteArray("edited!!"));
    }

    void asynchronousSaveConflictAndCancellation() {
        QTemporaryDir directory;
        const auto path = directory.filePath(QStringLiteral("data.bin"));
        {
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            QCOMPARE(file.write("original"), qint64(8));
        }
        std::unique_ptr<QHexDocument> doc(QHexDocument::fromFile(path, false));
        QVERIFY(doc->replace(0, "changed!"));
        auto candidate = doc->buffer()->prepareSave({});
        candidate.waitForFinished();
        QVERIFY(doc->replace(0, "conflict"));
        QCOMPARE(doc->buffer()->commitSave(candidate.result()),
                 QFileBuffer::Error::Conflict);
        {
            QFile file(path);
            QVERIFY(file.open(QIODevice::ReadOnly));
            QCOMPARE(file.readAll(), QByteArray("original"));
        }
        auto saved = doc->saveFileAsync();
        QTRY_VERIFY(saved.isFinished());
        QCOMPARE(saved.result(), QFileBuffer::Error::None);
        {
            QFile file(path);
            QVERIFY(file.open(QIODevice::ReadOnly));
            QCOMPARE(file.readAll(), QByteArray("conflict"));
        }
        auto cancel = std::make_shared<std::atomic_bool>(true);
        saved = doc->saveFileAsync({}, true, cancel);
        QTRY_VERIFY(saved.isFinished());
        QCOMPARE(saved.result(), QFileBuffer::Error::Cancelled);
    }
};
QTEST_MAIN(PieceBufferTests)
#include "tst_piecebuffer.moc"
