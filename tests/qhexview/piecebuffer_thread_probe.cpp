#include <atomic>
#include <thread>
#include <vector>

#include <QCoreApplication>

#include "document/buffer/qfilebuffer.h"

// Avoid QtTest's watchdog and QtConcurrent's completion machinery so that a
// ThreadSanitizer run measures the storage synchronization independently.
int main(int argc, char **argv) {
    QCoreApplication application(argc, argv);
    QFileBuffer buffer(1);
    if (!buffer.open(false) ||
        !buffer.insert(0, QByteArray(2 * HexStorage::MiB, 'A'))) {
        return 1;
    }
    const auto captured = buffer.readSession(16 * HexStorage::MiB);
    if (!captured.session) {
        return 2;
    }
    std::atomic_bool correct{true};
    std::vector<std::thread> readers;
    for (int thread = 0; thread < 4; ++thread) {
        readers.emplace_back([session = captured.session, &correct, thread] {
            auto device = session->createDevice().device;
            if (!device) {
                correct.store(false);
                return;
            }
            for (int i = 0; i < 1500; ++i) {
                const auto offset =
                    (i * 7919 + thread * 123) % (2 * HexStorage::MiB - 1024);
                if (!device->seek(offset) ||
                    device->read(1024) != QByteArray(1024, 'A')) {
                    correct.store(false);
                    return;
                }
            }
        });
    }
    for (int i = 0; i < 1000; ++i) {
        if (!buffer.insert(i * 13, "edit") || !buffer.remove(i * 13 + 4, 1)) {
            correct.store(false);
            break;
        }
    }
    for (auto &reader : readers) {
        reader.join();
    }
    return correct.load() ? 0 : 3;
}
