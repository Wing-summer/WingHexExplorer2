#include <cstdio>
#include <functional>
#include <memory>
#include <random>

#include <QAccessible>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QScopeGuard>
#include <QScrollBar>
#include <QSemaphore>
#include <QSettings>
#include <QSpinBox>
#include <QSplitter>
#include <QStackedWidget>
#include <QTemporaryDir>
#include <QTextBrowser>
#include <QThread>
#include <QThreadPool>
#include <QToolButton>
#include <QtConcurrent>

#include "class/file/recentfilemanager.h"
#include "class/settings/settingmanager.h"
#include "class/settings/thememanager.h"
#include "control/editorview.h"
#include "control/qtableviewext.h"
#include "control/searchbar.h"
#include "dialog/diffdialog.h"
#include "dialog/finddialog.h"
#include "dialog/mainwindow.h"
#include "dialog/saveresultdialog.h"
#include "dialog/settingdialog.h"
#include "model/diffresultmodel.h"
#include "settings/diffsettingdialog.h"

static bool waitFor(const std::function<bool()> &predicate) {
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 15000) {
        QApplication::processEvents();
        if (predicate()) {
            return true;
        }
        QThread::msleep(5);
    }
    return false;
}

#define CHECK(condition)                                                       \
    do {                                                                       \
        if (!(condition)) {                                                    \
            std::fprintf(stderr, "FAIL %d: %s\n", __LINE__, #condition);       \
            return 1;                                                          \
        }                                                                      \
    } while (false)

static void chooseProbeFile(QWidget *owner, const QString &path) {
    for (const auto &dialog : owner->findChildren<QFileDialog *>()) {
        if (dialog->isVisible()) {
            dialog->selectFile(path);
            QMetaObject::invokeMethod(dialog, "accept", Qt::DirectConnection);
            return;
        }
    }
}

static void answerProbeMessage(QWidget *owner,
                               QMessageBox::StandardButton answer) {
    for (const auto &box : owner->findChildren<QMessageBox *>()) {
        if (box->isVisible() && box->button(answer)) {
            box->button(answer)->click();
            return;
        }
    }
}

static int verifyFullModeFileControls() {
    auto &settings = SettingManager::instance();
    settings.setEnablePlugin(false);
    settings.setScriptEnabled(false);
    settings.setCheckUpdate(false);
    settings.setUseNativeFileDialog(false);
    QTemporaryDir directory;
    const auto leftPath = directory.filePath(QStringLiteral("left.bin"));
    const auto rightPath = directory.filePath(QStringLiteral("right.bin"));
    for (const auto &path : {leftPath, rightPath}) {
        QFile file(path);
        CHECK(file.open(QIODevice::WriteOnly));
        CHECK(file.write("0123456789") == 10);
    }
    MainWindow window(nullptr);
    window.show();
    auto *status =
        window.findChild<QLabel *>(QStringLiteral("main.operationStatus"));
    CHECK(status);
    QString pickerStatus;
    QTimer::singleShot(0, &window, [&] {
        pickerStatus = status->text();
        chooseProbeFile(&window, leftPath);
    });
    CHECK(QMetaObject::invokeMethod(&window, "on_openfile",
                                    Qt::DirectConnection));
    CHECK(pickerStatus == QStringLiteral("Choose files to open"));
    CHECK(status->text().isEmpty());
    CHECK(EditorView::instances().size() == 1);
    QPointer<EditorView> left = EditorView::instances().first();
    window.activateWindow();
    left->raise();
    left->setFocus();
    QApplication::processEvents();
    CHECK(
        QMetaObject::invokeMethod(&window, "on_compare", Qt::DirectConnection));
    auto dialog = window.findChild<DiffDialog *>();
    CHECK(dialog);
    auto first =
        dialog->findChild<QComboBox *>(QStringLiteral("diff.left.source"));
    auto second =
        dialog->findChild<QComboBox *>(QStringLiteral("diff.right.source"));
    CHECK(first && second && first->isEditable() && second->isEditable());
    CHECK(first->currentIndex() >= 0 && second->currentIndex() == -1);
    CHECK(first->currentText() == left->infoFileName());
    for (const auto &name : {"diff.left.open", "diff.right.open",
                             "diff.left.close", "diff.right.close"}) {
        auto button =
            dialog->findChild<QToolButton *>(QString::fromLatin1(name));
        CHECK(button && button->isVisible());
    }
    auto openRight =
        dialog->findChild<QToolButton *>(QStringLiteral("diff.right.open"));
    auto closeRight =
        dialog->findChild<QToolButton *>(QStringLiteral("diff.right.close"));
    QTimer::singleShot(0, &window, [&window, rightPath] {
        chooseProbeFile(&window, rightPath);
    });
    openRight->click();
    CHECK(EditorView::instances().size() == 2 && second->currentIndex() >= 0);
    QPointer<EditorView> right;
    for (const auto &editor : EditorView::instances()) {
        if (editor->fileNameUrl() == QUrl::fromLocalFile(rightPath)) {
            right = editor;
        }
    }
    CHECK(right && right->documentType() == EditorView::DocumentType::File);
    auto view =
        dialog->findChild<QHexView *>(QStringLiteral("diff.right.view"));
    CHECK(view->document() == right->hexEditor()->document());
    for (int row = 0; row < second->count(); ++row) {
        CHECK(!second->itemIcon(row).isNull());
    }
    bool inHistory = false;
    auto history = window.findChild<RecentFileManager *>();
    CHECK(history);
    for (const auto &entry : history->saveRecent()) {
        inHistory |= entry.url == QUrl::fromLocalFile(rightPath);
    }
    CHECK(inHistory);
    // Reopening an existing file reuses its editor and selects that document.
    QTimer::singleShot(0, &window, [&window, rightPath] {
        chooseProbeFile(&window, rightPath);
    });
    openRight->click();
    CHECK(EditorView::instances().size() == 2);
    CHECK(view->document() == right->hexEditor()->document());
    CHECK(right->hexEditor()->document()->Replace(right->hexEditor()->cursor(),
                                                  0, QByteArray("X")));
    CHECK(!right->isSaved());
    QTimer::singleShot(0, &window, [&window] {
        answerProbeMessage(&window, QMessageBox::Cancel);
    });
    closeRight->click();
    CHECK(right && right->isDocumentOpen() && second->currentIndex() >= 0);
    QTimer::singleShot(0, &window, [&window] {
        answerProbeMessage(&window, QMessageBox::No);
    });
    closeRight->click();
    CHECK(waitFor([&] { return !right || !right->isDocumentOpen(); }));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    CHECK(waitFor([&] { return second->currentIndex() == -1; }));
    dialog->findChild<QToolButton *>(QStringLiteral("diff.left.close"))
        ->click();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    CHECK(!left || !left->isDocumentOpen());
    CHECK(first->currentIndex() == -1);
    std::puts(
        "DIFF_FILE_CONTROLS_PASS: full-mode buttons, default source, ordinary "
        "open, history/icons, editor reuse, close cancellation/discard");
    return 0;
}

static void pressKey(QWidget *widget, Qt::Key key,
                     Qt::KeyboardModifiers modifiers = {}) {
    QKeyEvent press(QEvent::KeyPress, key, modifiers);
    QApplication::sendEvent(widget, &press);
    QKeyEvent release(QEvent::KeyRelease, key, modifiers);
    QApplication::sendEvent(widget, &release);
}

static QFileDialog *activeFilePicker() {
    auto *modal = QApplication::activeModalWidget();
    if (!modal) {
        return nullptr;
    }
    if (auto *picker = qobject_cast<QFileDialog *>(modal)) {
        return picker;
    }
    return modal->findChild<QFileDialog *>();
}

static int verifyOperationStatus() {
    auto &settings = SettingManager::instance();
    settings.setEnablePlugin(false);
    settings.setScriptEnabled(false);
    settings.setCheckUpdate(false);
    settings.setUseNativeFileDialog(false);
    MainWindow window(nullptr);
    window.show();
    CHECK(QMetaObject::invokeMethod(&window, "on_newfile"));
    auto *status =
        window.findChild<QLabel *>(QStringLiteral("main.operationStatus"));
    CHECK(status && EditorView::instances().size() == 1);
    const QPointer<EditorView> editor(EditorView::instances().first());
    window.activateWindow();
    editor->raise();
    editor->setFocus();
    CHECK(waitFor([&] { return editor == window.currentEditor(); }));
    auto *hex = editor->hexEditor();
    CHECK(hex->document()->Insert(hex->cursor(), 0, QByteArray("abcdef"), 0));
    CHECK(!editor->isSaved());

    auto *pool = QThreadPool::globalInstance();
    const int threadCount = pool->maxThreadCount();
    pool->setMaxThreadCount(1);
    auto gate = std::make_shared<QSemaphore>();
    bool gateReleased = false;
    const auto releaseSearch = [&] {
        if (!gateReleased) {
            gateReleased = true;
            gate->release();
        }
    };
    const auto cleanup = qScopeGuard([&] {
        releaseSearch();
        pool->setMaxThreadCount(threadCount);
    });
    pool->start([gate] { gate->acquire(); });
    QTimer::singleShot(0, &window, [&window] {
        auto *find = window.findChild<FindDialog *>();
        auto *input = find->findChild<HexLineEdit *>();
        auto *buttons = find->findChild<QDialogButtonBox *>();
        input->setHexText(QStringLiteral("61"));
        buttons->button(QDialogButtonBox::Ok)->click();
    });
    CHECK(QMetaObject::invokeMethod(&window, "on_findfile"));
    CHECK(editor->isFindBusy());
    CHECK(status->text() == QStringLiteral("Finding..."));

    bool pickerKeptStatus = false;
    bool resultWasAccessible = false;
    QTimer observer;
    QObject::connect(&observer, &QTimer::timeout, &window, [&] {
        if (auto *picker = activeFilePicker()) {
            if (gateReleased) {
                return;
            }
            const auto before = status->text();
            releaseSearch();
            const bool completed =
                waitFor([&] { return !editor->isFindBusy(); });
            pickerKeptStatus =
                completed &&
                before == QStringLiteral("Choose a save location") &&
                status->text() == before;
            picker->reject();
        } else if (auto *result = qobject_cast<SaveResultDialog *>(
                       QApplication::activeModalWidget())) {
            auto *files = result->findChild<QListWidget *>();
            auto *details = result->findChild<QTextBrowser *>();
            const auto *list = QAccessible::queryAccessibleInterface(files);
            const auto *detail = QAccessible::queryAccessibleInterface(details);
            resultWasAccessible =
                status->text().isEmpty() && files->count() == 1 &&
                details->toPlainText().contains(QStringLiteral("Cancelled")) &&
                list &&
                list->text(QAccessible::Name) ==
                    QStringLiteral("Files with unsuccessful saves") &&
                detail &&
                detail->text(QAccessible::Name) ==
                    QStringLiteral("Save result details");
            if (!resultWasAccessible) {
                std::fprintf(stderr,
                             "Save result status=%s detail=%s list name=%s "
                             "details name=%s\n",
                             qPrintable(status->text()),
                             qPrintable(details->toPlainText()),
                             qPrintable(list ? list->text(QAccessible::Name)
                                             : QString()),
                             qPrintable(detail ? detail->text(QAccessible::Name)
                                               : QString()));
            }
            result->reject();
        }
    });
    observer.start(10);
    CHECK(QMetaObject::invokeMethod(&window, "on_saveall"));
    observer.stop();
    CHECK(pickerKeptStatus);
    CHECK(resultWasAccessible);
    CHECK(status->text().isEmpty());
    CHECK(editor && editor->isDocumentOpen() && !editor->isSaved());

    // Turn the accepted path into a directory before control returns to the
    // real save operation. The failed write must leave the editor open.
    QTemporaryDir destination;
    CHECK(destination.isValid());
    const auto blockedPath =
        destination.filePath(QStringLiteral("blocked.bin"));
    bool failureReported = false;
    bool blocked = false;
    QTimer failureObserver;
    QObject::connect(&failureObserver, &QTimer::timeout, &window, [&] {
        if (auto *picker = activeFilePicker()) {
            picker->selectFile(blockedPath);
            QMetaObject::invokeMethod(picker, "accept", Qt::DirectConnection);
            if (!picker->isVisible()) {
                blocked = QDir().mkpath(blockedPath);
            } else {
                picker->reject();
            }
        } else if (auto *result = qobject_cast<SaveResultDialog *>(
                       QApplication::activeModalWidget())) {
            failureReported =
                result->findChild<QTextBrowser *>()->toPlainText().contains(
                    QStringLiteral("Failed")) &&
                status->text().isEmpty();
            result->reject();
        }
    });
    failureObserver.start(10);
    CHECK(QMetaObject::invokeMethod(&window, "on_saveall"));
    failureObserver.stop();
    CHECK(blocked && failureReported);
    CHECK(editor && editor->isDocumentOpen() && !editor->isSaved());

    // Use the keyboard to attempt a per-file save, cancel its picker, then
    // discard the same still-open item from the keyboard menu.
    bool saveMenuOpened = false;
    bool discardMenuOpened = false;
    bool keptAfterCancel = false;
    QTimer::singleShot(0, &window, [&] {
        auto *dialog = QApplication::activeModalWidget();
        auto *list = dialog->findChild<QListWidget *>();
        list->setFocus();
        QTimer::singleShot(0, &window, [&] {
            if (auto *menu =
                    qobject_cast<QMenu *>(QApplication::activePopupWidget())) {
                saveMenuOpened = true;
                menu->setActiveAction(menu->actions().first());
                pressKey(menu, Qt::Key_Return);
            }
        });
        QTimer::singleShot(50, &window, [&] {
            if (auto *picker = activeFilePicker()) {
                picker->reject();
            }
        });
        pressKey(list, Qt::Key_F10, Qt::ShiftModifier);
        keptAfterCancel =
            list->count() == 1 && editor && editor->isDocumentOpen();
        list->setFocus();
        QTimer::singleShot(0, &window, [&] {
            if (auto *menu =
                    qobject_cast<QMenu *>(QApplication::activePopupWidget())) {
                discardMenuOpened = true;
                menu->setActiveAction(menu->actions().last());
                pressKey(menu, Qt::Key_Return);
            }
        });
        pressKey(list, Qt::Key_Menu);
        if (!discardMenuOpened) {
            qobject_cast<QDialog *>(dialog)->reject();
        }
    });
    const auto closed = window.try2CloseHexViews({editor});
    CHECK(saveMenuOpened);
    CHECK(keptAfterCancel);
    CHECK(discardMenuOpened);
    CHECK(closed);
    CHECK(!editor || !editor->isDocumentOpen());
    CHECK(status->text().isEmpty());
    std::puts("OPERATION_STATUS_PASS");
    return 0;
}

static int verifyComparisonStatus() {
    auto left = std::make_unique<EditorView>();
    auto right = std::make_unique<EditorView>();
    CHECK(left->newFile(1) == WingHex::ErrFile::Success);
    CHECK(right->newFile(2) == WingHex::ErrFile::Success);
    CHECK(left->hexEditor()->document()->insert(0, QByteArray("abcdef")));
    CHECK(right->hexEditor()->document()->insert(0, QByteArray("abXYef")));
    QPointer<DiffDialog> dialog = new DiffDialog();
    dialog->show();
    auto status = dialog->findChild<QLabel *>(QStringLiteral("diff.status"));
    auto run = dialog->findChild<QToolButton *>(QStringLiteral("diff.compare"));
    auto progress =
        dialog->findChild<QProgressBar *>(QStringLiteral("diff.progress"));
    auto second =
        dialog->findChild<QComboBox *>(QStringLiteral("diff.right.source"));
    auto model = dialog->findChild<DiffResultModel *>();
    QToolButton *automatic = nullptr;
    QToolButton *cancel = nullptr;
    for (const auto &button : dialog->findChildren<QToolButton *>()) {
        if (button->text() == QStringLiteral("Auto compare")) {
            automatic = button;
        } else if (button->text() == QStringLiteral("Cancel")) {
            cancel = button;
        }
    }
    CHECK(status && run && automatic && cancel && progress && model && second);
    const auto *compare = QAccessible::queryAccessibleInterface(run);
    auto *progressInterface = QAccessible::queryAccessibleInterface(progress);
    CHECK(compare && compare->text(QAccessible::Name) == run->text());
    CHECK(compare->text(QAccessible::Identifier) ==
          QStringLiteral("diff.compare"));
    CHECK(progressInterface &&
          progressInterface->role() == QAccessible::ProgressBar);
    CHECK(progressInterface->text(QAccessible::Name) ==
          QStringLiteral("Comparison progress"));
    CHECK(progressInterface->valueInterface() &&
          progressInterface->valueInterface()->maximumValue() ==
              progress->maximum());
    CHECK(status->text() == QStringLiteral("Choose left and right documents"));
    CHECK(!run->isEnabled());
    CHECK(dialog->selectEditor(left.get()));
    CHECK(status->text() ==
          QStringLiteral("Choose a document for the right side"));
    CHECK(!run->isEnabled());
    CHECK(dialog->selectEditor(left.get(), DiffDialog::Right));
    CHECK(status->text().contains(QStringLiteral("same document")));
    CHECK(!run->isEnabled() && !progress->isVisible());
    CHECK(dialog->selectEditor(right.get(), DiffDialog::Right));
    CHECK(status->text() == QStringLiteral("Waiting to compare..."));
    automatic->click();
    CHECK(status->text() == QStringLiteral("Ready to compare"));
    CHECK(run->isEnabled());
    run->click();
    CHECK(waitFor(
        [&] { return status->text().startsWith(QStringLiteral("Complete")); }));
    CHECK(status->text().contains(QStringLiteral("differences found")));
    const auto rows = model->rowCount();
    CHECK(rows > 0);
    CHECK(dialog->selectEditor(left.get()));
    CHECK(model->rowCount() == rows &&
          status->text().startsWith(QStringLiteral("Complete")));
    automatic->click();
    QElapsedTimer unchanged;
    unchanged.start();
    CHECK(waitFor([&] { return unchanged.elapsed() > 650; }));
    CHECK(model->rowCount() == rows && !progress->isVisible());
    CHECK(status->text().startsWith(QStringLiteral("Complete")));
    automatic->click();
    CHECK(left->hexEditor()->document()->replace(0, QByteArray("Z")));
    CHECK(status->text() ==
          QStringLiteral("Source content changed — compare again"));
    CHECK(run->isEnabled() && model->rowCount() == 0);
    automatic->click();
    CHECK(status->text() == QStringLiteral("Waiting to compare..."));
    automatic->click();
    CHECK(status->text() ==
          QStringLiteral("Source content changed — compare again"));
    CHECK(dialog->selectEditor(left.get(), DiffDialog::Right));
    CHECK(status->text().contains(QStringLiteral("same document")) &&
          !run->isEnabled());
    CHECK(dialog->selectEditor(right.get(), DiffDialog::Right));
    CHECK(status->text() == QStringLiteral("Ready to compare") &&
          run->isEnabled());
    CHECK(right->hexEditor()->document()->replace(
        0, left->hexEditor()->document()->read(0, 6)));
    run->click();
    CHECK(waitFor(
        [&] { return status->text().startsWith(QStringLiteral("Complete")); }));
    CHECK(status->text().contains(QStringLiteral("files are identical")));
    // Leave the worker's completion notification queued, invalidate its
    // sources, then cancel. The old Complete must never mean new files match.
    run->click();
    CHECK(QThreadPool::globalInstance()->waitForDone(5000));
    CHECK(left->hexEditor()->document()->replace(0, QByteArray("K")));
    cancel->click();
    CHECK(waitFor([&] {
        return status->text().startsWith(QStringLiteral("Cancelled"));
    }));
    CHECK(status->text().contains(QStringLiteral("no results")));
    CHECK(!progress->isVisible() && model->rowCount() == 0 && run->isEnabled());
    QTemporaryDir directory;
    const auto path = directory.filePath(QStringLiteral("large.bin"));
    {
        QFile file(path);
        CHECK(file.open(QIODevice::WriteOnly));
        CHECK(file.resize(64 * WingDiff::MiB + 1));
    }
    auto large = std::make_unique<EditorView>();
    CHECK(large->openFile(path) == WingHex::ErrFile::Success);
    auto &settings = SettingManager::instance();
    const auto fileLimit = settings.diffFileLimit();
    settings.setDiffFileLimit(64 * WingDiff::MiB);
    CHECK(dialog->selectEditor(large.get(), DiffDialog::Right));
    run->click();
    CHECK(status->text().startsWith(QStringLiteral("Comparison failed:")));
    CHECK(status->text().contains(QStringLiteral("file size limit")));
    CHECK(!progress->isVisible() && run->isEnabled());
    CHECK(dialog->selectEditor(right.get(), DiffDialog::Right));
    CHECK(status->text() == QStringLiteral("Ready to compare"));
    settings.setDiffFileLimit(fileLimit);
    left.reset();
    CHECK(status->text() ==
          QStringLiteral("Left source closed — choose a document"));
    CHECK(!run->isEnabled());
    right.reset();
    CHECK(status->text() ==
          QStringLiteral("Sources closed — choose left and right documents"));
    dialog->close();
    CHECK(waitFor([&] { return dialog.isNull(); }));
    std::puts("DIFF_STATUS_PASS: missing/same sources, initial queue, valid "
              "results, stale results, identical files, late completion "
              "cancellation, size failure, closed sources");
    return 0;
}

static int verifyCursorSynchronization() {
    auto &manager = SettingManager::instance();
    manager.reset(SettingManager::Diff);
    CHECK(manager.diffSyncCursor());
    auto left = std::make_unique<EditorView>();
    auto right = std::make_unique<EditorView>();
    CHECK(left->newFile(1) == WingHex::ErrFile::Success);
    CHECK(right->newFile(2) == WingHex::ErrFile::Success);
    QByteArray bytes(1024, Qt::Uninitialized);
    std::mt19937 generator(89);
    for (auto &byte : bytes) {
        byte = char(generator());
    }
    CHECK(left->hexEditor()->document()->insert(0, bytes));
    bytes.insert(128, QByteArray(64, 'I'));
    CHECK(right->hexEditor()->document()->insert(0, bytes));
    QPointer<DiffDialog> dialog = new DiffDialog();
    dialog->show();
    auto first =
        dialog->findChild<QComboBox *>(QStringLiteral("diff.left.source"));
    auto second =
        dialog->findChild<QComboBox *>(QStringLiteral("diff.right.source"));
    auto a = dialog->findChild<QHexView *>(QStringLiteral("diff.left.view"));
    auto b = dialog->findChild<QHexView *>(QStringLiteral("diff.right.view"));
    auto sync =
        dialog->findChild<QToolButton *>(QStringLiteral("diff.syncCursors"));
    auto status = dialog->findChild<QLabel *>(QStringLiteral("diff.status"));
    CHECK(first && second && a && b && sync && status && sync->isChecked());
    first->setCurrentIndex(first->findText(left->infoFileName()));
    second->setCurrentIndex(second->findText(right->infoFileName()));
    CHECK(waitFor(
        [&] { return status->text().startsWith(QStringLiteral("Complete")); }));
    a->cursor()->moveTo(qsizetype(400));
    CHECK(b->currentOffset() == 464);
    b->cursor()->moveTo(qsizetype(544));
    CHECK(a->currentOffset() == 480);
    b->cursor()->moveTo(qsizetype(180));
    CHECK(a->currentOffset() == 128 && b->currentOffset() == 180);
    a->cursor()->moveTo(qsizetype(3), 4, 0);
    CHECK(b->currentOffset() == 52 && b->cursor()->position().nibbleindex == 0);
    a->cursor()->moveTo(qsizetype(1024));
    CHECK(b->currentOffset() == 1088);
    b->cursor()->moveTo(qsizetype(0));
    CHECK(a->currentOffset() == 0);
    sync->click();
    CHECK(!manager.diffSyncCursor());
    a->cursor()->moveTo(qsizetype(400));
    CHECK(b->currentOffset() == 0);
    a->setFocus();
    sync->click();
    CHECK(manager.diffSyncCursor() && b->currentOffset() == 464);
    sync->click();
    b->cursor()->moveTo(qsizetype(600));
    sync->click();
    CHECK(a->currentOffset() == 536 && b->currentOffset() == 600);
    manager.setDiffSyncScroll(false);
    a->cursor()->moveTo(qsizetype(400));
    CHECK(b->currentOffset() == 464);
    CHECK(left->hexEditor()->currentOffset() == 0);
    CHECK(right->hexEditor()->currentOffset() == 0);
    for (auto button : dialog->findChildren<QToolButton *>()) {
        if (button->text() == QStringLiteral("First")) {
            button->click();
        }
    }
    CHECK(a->currentOffset() == 128 && b->currentOffset() == 128);
    CHECK(left->hexEditor()->document()->replace(0, QByteArray("Z")));
    a->cursor()->moveTo(qsizetype(600));
    CHECK(b->currentOffset() == 128);
    sync->click();
    {
        QSettings saved(QStringLiteral(APP_ORG), QStringLiteral(APP_NAME));
        CHECK(!saved.value(QStringLiteral("diff.syncCursor")).toBool());
    }
    manager.reset(SettingManager::Diff);
    CHECK(manager.diffSyncCursor() && sync->isChecked());
    dialog->close();
    CHECK(waitFor([&] { return dialog.isNull(); }));
    CHECK(waitFor([] {
        return QThreadPool::globalInstance()->activeThreadCount() == 0;
    }));
    std::puts("DIFF_CURSOR_SYNC_PASS: bidirectional mapping, insertion "
              "boundary, nibble, EOF, toggle, navigation, invalidation, editor "
              "isolation, settings");
    return 0;
}

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("WingCloudStudio"));
    app.setApplicationName(QStringLiteral("WingHexExplorer2"));
    QTemporaryDir config;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope,
                       config.path());
    if (app.arguments().contains(QStringLiteral("--operation-status"))) {
        return verifyOperationStatus();
    }
    if (app.arguments().contains(QStringLiteral("--status"))) {
        return verifyComparisonStatus();
    }
    if (app.arguments().contains(QStringLiteral("--file-controls"))) {
        return verifyFullModeFileControls();
    }
    if (app.arguments().contains(QStringLiteral("--cursor-sync"))) {
        return verifyCursorSynchronization();
    }
    {
        QSettings settings(QStringLiteral(APP_ORG), QStringLiteral(APP_NAME));
        settings.setValue(QStringLiteral("diff.fileLimit"),
                          quint64(2048) * WingDiff::MiB);
        settings.setValue(QStringLiteral("diff.memoryLimit"),
                          quint64(128) * WingDiff::MiB);
        settings.setValue(QStringLiteral("diff.detailLimit"),
                          QStringLiteral("invalid"));
        settings.setValue(QStringLiteral("diff.precise"), true);
    }
    auto &manager = SettingManager::instance();
    CHECK(manager.diffFileLimit() == 2048 * WingDiff::MiB);
    CHECK(manager.diffMemoryLimit() == 128 * WingDiff::MiB);
    CHECK(manager.diffDetailLimit() == 100000);
    CHECK(manager.diffPrecise());
    manager.reset(SettingManager::Diff);
    CHECK(manager.diffFileLimit() == 32768 * WingDiff::MiB);
    manager.setDiffFileLimit(0);
    CHECK(manager.diffFileLimit() == 64 * WingDiff::MiB);
    manager.setDiffMemoryLimit(123);
    CHECK(manager.diffMemoryLimit() == 64 * WingDiff::MiB);
    manager.setDiffDetailLimit(2000000);
    CHECK(manager.diffDetailLimit() == 1000000);
    manager.setDiffPrecise(true);
    {
        QSettings settings(QStringLiteral(APP_ORG), QStringLiteral(APP_NAME));
        CHECK(settings.value(QStringLiteral("diff.precise")).toBool());
    }
    manager.reset(SettingManager::Editor);
    CHECK(manager.diffPrecise());
    auto configuration =
        std::make_unique<SettingDialog>(QIcon(), QStringLiteral("Settings"));
    auto dummy = new DiffSettingDialog(configuration.get());
    auto page = new DiffSettingDialog(configuration.get());
    configuration->addPage(dummy);
    configuration->addPage(page);
    configuration->build();
    CHECK(
        page->findChild<QSpinBox *>(QStringLiteral("sbFileLimit"))->maximum() ==
        65536);
    page->restore();
    CHECK(!manager.diffPrecise() && manager.diffDetailLimit() == 100000);
    page->findChild<QSpinBox *>(QStringLiteral("sbFileLimit"))->setValue(2048);
    CHECK(manager.diffFileLimit() == 2048 * WingDiff::MiB);
    CHECK(
        dummy->findChild<QSpinBox *>(QStringLiteral("sbFileLimit"))->value() ==
        2048);
    manager.reset(SettingManager::All);
    CHECK(manager.diffFileLimit() == 32768 * WingDiff::MiB);
    auto left = std::make_unique<EditorView>();
    auto right = std::make_unique<EditorView>();
    CHECK(left->newFile(1) == WingHex::ErrFile::Success);
    CHECK(right->newFile(2) == WingHex::ErrFile::Success);
    std::mt19937 generator(19);
    QByteArray bytes(1024 * 1024, Qt::Uninitialized);
    for (auto &c : bytes) {
        c = char(generator());
    }
    CHECK(left->hexEditor()->document()->insert(0, bytes));
    for (int i = 0; i < bytes.size(); i += 128) {
        bytes[i] ^= 0x55;
    }
    CHECK(right->hexEditor()->document()->insert(0, bytes));
    auto clone = std::unique_ptr<EditorView>(left->clone());
    CHECK(clone);
    QPointer<DiffDialog> dialog = new DiffDialog();
    bool settingsOpened = false;
    bool settingValuesFit = false;
    QObject::connect(
        dialog, &DiffDialog::sigOnSettingsRequested, configuration.get(), [&] {
            QTimer::singleShot(0, page, [page, &settingValuesFit] {
                settingValuesFit = true;
                for (auto spin : page->findChildren<QSpinBox *>()) {
                    const auto editor = spin->findChild<QLineEdit *>();
                    settingValuesFit =
                        settingValuesFit && editor &&
                        editor->contentsRect().width() >=
                            editor->fontMetrics().horizontalAdvance(
                                spin->text());
                }
                page->window()->grab().save(
                    QStringLiteral("/tmp/wing-diff-settings.png"));
                page->window()->close();
            });
            configuration->showConfig(page);
            settingsOpened = true;
        });
    const auto settingsButton =
        dialog->findChild<QToolButton *>(QStringLiteral("diff.settings"));
    CHECK(settingsButton);
    settingsButton->click();
    CHECK(settingsOpened && settingValuesFit);
    CHECK(configuration->findChild<QStackedWidget *>()->currentWidget() ==
          page);
    configuration->hide();
    dialog->show();
    auto first =
        dialog->findChild<QComboBox *>(QStringLiteral("diff.left.source"));
    auto second =
        dialog->findChild<QComboBox *>(QStringLiteral("diff.right.source"));
    CHECK(first && second && first->count() == 2 && second->count() == 2);
    for (const auto name : {"diff.left.open", "diff.right.open",
                            "diff.left.close", "diff.right.close"}) {
        CHECK(dialog->findChild<QToolButton *>(QString::fromLatin1(name)));
    }
    auto view = dialog->findChild<QHexView *>(QStringLiteral("diff.left.view"));
    CHECK(first->currentIndex() == -1 && second->currentIndex() == -1);
    CHECK(view && view->document() != left->hexEditor()->document());
    CHECK(view->cursor() != left->hexEditor()->cursor());
    CHECK(view->isReadOnly() && !left->hexEditor()->isReadOnly());
    auto run = dialog->findChild<QToolButton *>(QStringLiteral("diff.compare"));
    auto status = dialog->findChild<QLabel *>(QStringLiteral("diff.status"));
    auto progress =
        dialog->findChild<QProgressBar *>(QStringLiteral("diff.progress"));
    QToolButton *automatic = nullptr;
    QToolButton *cancel = nullptr;
    for (auto button : dialog->findChildren<QToolButton *>()) {
        if (button->text() == QStringLiteral("Auto compare")) {
            automatic = button;
        }
        if (button->text() == QStringLiteral("Cancel")) {
            cancel = button;
        }
    }
    CHECK(run && status && progress && automatic && cancel &&
          !run->isEnabled());
    CHECK(automatic->isChecked());
    QElapsedTimer unselected;
    unselected.start();
    CHECK(waitFor([&] { return unselected.elapsed() > 650; }));
    CHECK(first->currentIndex() == -1 && second->currentIndex() == -1);
    CHECK(!progress->isVisible());
    const auto leftIndex = first->findText(left->infoFileName());
    const auto rightIndex = second->findText(right->infoFileName());
    CHECK(leftIndex >= 0 && rightIndex >= 0);
    first->setCurrentIndex(leftIndex);
    CHECK(view->document() == left->hexEditor()->document());
    QElapsedTimer oneSource;
    oneSource.start();
    CHECK(waitFor([&] { return oneSource.elapsed() > 650; }));
    CHECK(!run->isEnabled() && !progress->isVisible());
    second->setCurrentIndex(second->findText(left->infoFileName()));
    QElapsedTimer sameSource;
    sameSource.start();
    CHECK(waitFor([&] { return sameSource.elapsed() > 650; }));
    CHECK(!run->isEnabled() && !progress->isVisible());
    second->setCurrentIndex(rightIndex);
    CHECK(waitFor([&] {
        return run->isEnabled() &&
               status->text().startsWith(QStringLiteral("Complete"));
    }));
    CHECK(dialog->findChild<DiffResultModel *>()->rowCount() > 2048);
    CHECK(!progress->isVisible());
    run->click();
    CHECK(progress->isVisible());
    CHECK(!run->isEnabled());
    CHECK(waitFor([&] {
        return run->isEnabled() &&
               status->text().startsWith(QStringLiteral("Complete"));
    }));
    auto model = dialog->findChild<DiffResultModel *>();
    CHECK(model && model->rowCount() > 2048);
    const auto rows = model->rowCount();
    CHECK(!progress->isVisible());
    CHECK(status->text().startsWith(QStringLiteral("Complete")));
    auto document = left->hexEditor()->document();
    document->setBaseAddress(0x1000);
    document->setMetabgVisible(!document->metabgVisible());
    document->addBookMark(10, QStringLiteral("Marker"));
    document->sigOnDocumentSaved(true);
    QElapsedTimer untouched;
    untouched.start();
    CHECK(waitFor([&] { return untouched.elapsed() > 650; }));
    CHECK(model->rowCount() == rows && !progress->isVisible() &&
          run->isEnabled());
    auto search = dialog->findChild<SearchBar *>();
    CHECK(search);
    auto table =
        dialog->findChild<QTableViewExt *>(QStringLiteral("diff.results"));
    CHECK(table);
    CHECK(waitFor([&] {
        return qAbs(table->horizontalHeader()->length() -
                    table->viewport()->width()) <= 2;
    }));
    const auto offsetWidth = table->columnWidth(DiffResultModel::LeftOffset);
    dialog->resize(dialog->width() + 200, dialog->height());
    CHECK(waitFor([&] {
        return table->columnWidth(DiffResultModel::LeftOffset) > offsetWidth &&
               qAbs(table->horizontalHeader()->length() -
                    table->viewport()->width()) <= 2;
    }));
    for (auto button : dialog->findChildren<QToolButton *>()) {
        if (button->text() == QStringLiteral("Difference list")) {
            button->click();
        }
    }
    CHECK(!table->isVisible());
    for (auto button : dialog->findChildren<QToolButton *>()) {
        if (button->text() == QStringLiteral("Search")) {
            button->click();
        }
    }
    CHECK(table->isVisible() && search->isVisible());
    CHECK(search->geometry().top() > table->geometry().bottom());
    search->setSearchText(QStringLiteral("0X80000"));
    search->cancelPendingSearch();
    search->sigOnSearchRequested(false);
    CHECK(waitFor([&] { return view->currentOffset() == 0x80000; }));
    CHECK(view->currentOffset() == 0x80000);
    search->sigOnCloseRequested();
    for (auto button : dialog->findChildren<QToolButton *>()) {
        if (button->text() == QStringLiteral("First")) {
            button->click();
        }
    }
    CHECK(view->currentOffset() == 0);
    CHECK(table->mapToSource(table->currentIndex()).row() == 0);
    auto splitter =
        dialog->findChild<QSplitter *>(QStringLiteral("diff.views"));
    CHECK(splitter);
    for (auto button : dialog->findChildren<QToolButton *>()) {
        if (button->text() == QStringLiteral("Stacked")) {
            button->click();
        }
    }
    CHECK(splitter->orientation() == Qt::Vertical && model->rowCount() == rows);
    for (auto button : dialog->findChildren<QToolButton *>()) {
        if (button->text() == QStringLiteral("Side by side")) {
            button->click();
        }
    }
    CHECK(splitter->orientation() == Qt::Horizontal);
    QApplication::processEvents();
    dialog->grab().save(QStringLiteral("/tmp/wing-diff-ui-light.png"));
    ThemeManager::instance().setTheme(ThemeManager::Theme::Dark);
    QApplication::processEvents();
    dialog->grab().save(QStringLiteral("/tmp/wing-diff-ui-dark.png"));
    const auto before = left->hexEditor()->document()->read(0, 20);
    app.clipboard()->setText(QStringLiteral("FFFF"));
    CHECK(!view->Paste(true, 0));
    CHECK(left->hexEditor()->document()->read(0, 20) == before);
    CHECK(left->hexEditor()->document()->replace(0, QByteArray("Z")));
    CHECK(model->rowCount() == 0);
    CHECK(!progress->isVisible() && automatic->isChecked());
    dialog->grab().save(QStringLiteral("/tmp/wing-diff-state-waiting.png"));
    CHECK(waitFor([&] {
        return run->isEnabled() && model->rowCount() > 0 &&
               status->text().startsWith(QStringLiteral("Complete"));
    }));
    CHECK(!progress->isVisible());
    automatic->click();
    CHECK(!automatic->isChecked());
    CHECK(document->replace(1, QByteArray("Q")));
    CHECK(model->rowCount() == 0);
    CHECK(!automatic->isChecked() && !progress->isVisible());
    QElapsedTimer paused;
    paused.start();
    CHECK(waitFor([&] { return paused.elapsed() > 650; }));
    CHECK(model->rowCount() == 0 && !progress->isVisible());
    run->click();
    CHECK(progress->isVisible());
    cancel->click();
    CHECK(waitFor([&] { return run->isEnabled() && !progress->isVisible(); }));
    CHECK(!automatic->isChecked());
    CHECK(waitFor([&] {
        return status->text().startsWith(QStringLiteral("Cancelled"));
    }));
    // Closing a selected editor detaches its document even if a clone survives.
    left.reset();
    CHECK(waitFor([&] {
        return !run->isEnabled() &&
               status->text().contains(QStringLiteral("closed"));
    }));
    CHECK(model->rowCount() == 0 && !progress->isVisible());
    CHECK(clone->hexEditor()->document()->replace(3, QByteArray("X")));
    QElapsedTimer detached;
    detached.start();
    CHECK(waitFor([&] { return detached.elapsed() > 150; }));
    CHECK(status->text().contains(QStringLiteral("closed")));
    auto replacement = std::make_unique<EditorView>();
    CHECK(replacement->newFile(3) == WingHex::ErrFile::Success);
    CHECK(replacement->hexEditor()->document()->insert(0, bytes));
    first->showPopup();
    CHECK(first->count() == 2);
    const auto replacementIndex = first->findText(replacement->infoFileName());
    CHECK(replacementIndex >= 0);
    first->setCurrentIndex(replacementIndex);
    first->hidePopup();
    CHECK(run->isEnabled());
    run->click();
    dialog->close();
    CHECK(waitFor([&] { return dialog.isNull(); }));
    clone.reset();
    left.reset();
    right.reset();
    CHECK(waitFor([] {
        return QThreadPool::globalInstance()->activeThreadCount() == 0;
    }));
    for (int count : {100000, 1000000}) {
        auto store =
            std::make_shared<WingDiff::ResultStore>(64 * WingDiff::MiB);
        for (int row = 0; row < count; ++row) {
            CHECK(store->append({quint64(row) * 2, 1, quint64(row) * 2, 1,
                                 WingDiff::Type::Replace, false}));
        }
        store->publish();
        DiffResultModel largeModel;
        largeModel.setStore(store);
        const auto rss = [] {
            QFile status(QStringLiteral("/proc/self/status"));
            if (!status.open(QIODevice::ReadOnly)) {
                return qint64(-1);
            }
            const auto lines = status.readAll().split('\n');
            for (const auto &line : lines) {
                if (line.startsWith("VmRSS:")) {
                    return line.simplified().split(' ').value(1).toLongLong();
                }
            }
            return qint64(-1);
        };
        const auto before = rss();
        QElapsedTimer elapsed;
        elapsed.start();
        QTableViewExt largeTable;
        largeTable.setSearchEnabled(false);
        largeTable.setAsyncSortingEnabled(false);
        largeTable.setSortingEnabled(false);
        largeTable.verticalHeader()->setDefaultSectionSize(24);
        largeTable.verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);
        largeTable.setModel(&largeModel);
        for (int column = 0; column < DiffResultModel::ColumnCount; ++column) {
            QTableViewExt::ColumnWidthPolicy policy;
            policy.source = QTableViewExt::WidthSource::Specified;
            policy.update = QTableViewExt::WidthUpdate::Initial;
            policy.value = 120;
            largeTable.setColumnWidthPolicy(column, policy);
        }
        largeTable.resize(1000, 500);
        largeTable.show();
        app.processEvents();
        const auto target = largeModel.index(count - 1, 0);
        largeTable.setCurrentIndex(target);
        largeTable.scrollTo(target);
        app.processEvents();
        CHECK(largeTable.mapToSource(largeTable.currentIndex()).row() ==
              count - 1);
        CHECK(store->append({quint64(count) * 2, 1, quint64(count) * 2, 1,
                             WingDiff::Type::Replace, false}));
        store->publish();
        largeModel.refresh();
        CHECK(largeTable.currentIndex().row() == count - 1);
        CHECK(largeModel.rowCount() == count + 1);
        const auto widgetRss = rss() - before;
        const auto interactionMs = elapsed.elapsed();
        SearchBar searchInput;
        searchInput.setSearchText(QStringLiteral("0X%1")
                                      .arg(quint64(count - 1) * 2, 0, 16)
                                      .toUpper());
        searchInput.cancelPendingSearch();
        const auto query = searchInput.query();
        const auto scanStarted = elapsed.elapsed();
        auto found = QtConcurrent::run([store, query, count] {
            for (int row = 0; row < count; ++row) {
                WingDiff::Range range;
                if (store->difference(quint64(row), &range) &&
                    query.matches(DiffResultModel::field(
                        range, DiffResultModel::LeftOffset))) {
                    return row;
                }
            }
            return -1;
        });
        CHECK(waitFor([&] { return found.isFinished(); }));
        CHECK(found.result() == count - 1);
        std::printf("SEARCH rows=%d elapsed_ms=%lld\n", count,
                    static_cast<long long>(elapsed.elapsed() - scanStarted));
        std::printf("LIST rows=%d widget_rss_delta_KiB=%lld "
                    "show_scroll_append_ms=%lld\n",
                    count, static_cast<long long>(widgetRss),
                    static_cast<long long>(interactionMs));
    }
    std::puts("DIFF_HOST_PROBE_PASS");
    return 0;
}
