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

#include <QApplication>
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QElapsedTimer>
#include <QPushButton>
#include <QSettings>
#include <QTabWidget>
#include <QThread>
#include <QTimer>

#include "class/settings/settingmanager.h"
#include "control/binarypatternedit.h"
#include "control/editorview.h"
#include "control/qtableviewext.h"
#include "dialog/finddialog.h"
#include "dialog/mainwindow.h"
#include "model/findresultmodel.h"

#define CHECK(test)                                                            \
    do {                                                                       \
        if (!(test)) {                                                         \
            qFatal("Search host check failed at %d: %s", __LINE__, #test);     \
        }                                                                      \
    } while (false)

namespace {
void submit(MainWindow *window, EditorView *editor, int tab) {
    QTimer::singleShot(0, window, [window, tab] {
        auto dialog = window->findChild<FindDialog *>();
        CHECK(dialog);
        auto tabs = dialog->findChild<QTabWidget *>();
        CHECK(tabs && tabs->count() == 5);
        CHECK(!tabs->usesScrollButtons());
        const auto previousTab = tabs->currentIndex();
        tabs->setCurrentIndex(2);
        const auto boxes = tabs->currentWidget()->findChildren<QCheckBox *>();
        CHECK(boxes.size() >= 12);
        for (const auto box : boxes) {
            CHECK(box->isVisible() &&
                  box->height() >= box->minimumSizeHint().height());
        }
        tabs->setCurrentIndex(previousTab);
        auto input = dialog->findChild<BinaryPatternEdit *>();
        auto ok = dialog->findChild<QDialogButtonBox *>()->button(
            QDialogButtonBox::Ok);
        if (tab == 3) {
            tabs->setCurrentIndex(3);
            input->setPlainText(QStringLiteral("??{0,2}"));
            CHECK(!ok->isEnabled());
            input->setPlainText(QStringLiteral("61 ??{1,3} 63"));
            tabs->setCurrentIndex(0);
            tabs->setCurrentIndex(3);
            CHECK(input->toPlainText() == QStringLiteral("61 ??{1,3} 63"));
            auto range = dialog->findChild<QComboBox *>(
                QString(), Qt::FindDirectChildrenOnly);
            CHECK(range && range->count() == 4);
            range->setCurrentIndex(3);
        } else {
            CHECK(input->toPlainText() == QStringLiteral("61 ??{1,3} 63"));
            tabs->setCurrentIndex(tab);
            auto range = dialog->findChild<QComboBox *>(
                QString(), Qt::FindDirectChildrenOnly);
            range->setCurrentIndex(0);
        }
        CHECK(ok->isEnabled());
        ok->click();
    });
    CHECK(QMetaObject::invokeMethod(window, "on_findfile"));
    QElapsedTimer timer;
    timer.start();
    while (editor->isFindBusy() && timer.elapsed() < 10000) {
        QApplication::processEvents();
        QThread::msleep(1);
    }
    CHECK(!editor->isFindBusy());
    QApplication::processEvents();
}
} // namespace

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("WingCloudStudio"));
    app.setApplicationName(QStringLiteral("WingHexExplorer2"));
    auto &settings = SettingManager::instance();
    settings.setEnablePlugin(false);
    settings.setScriptEnabled(false);
    settings.setCheckUpdate(false);
    MainWindow window(nullptr);
    window.show();
    CHECK(QMetaObject::invokeMethod(&window, "on_newfile"));
    QApplication::processEvents();
    auto editor = window.currentEditor();
    CHECK(editor);
    auto hex = editor->hexEditor();
    auto cursor = hex->cursor();
    CHECK(
        hex->document()->Insert(cursor, 0, QByteArrayLiteral("abcabcabbc"), 0));
    cursor->moveTo(0);
    cursor->select(3);
    cursor->moveTo(qsizetype(6), false);
    cursor->select(4, QHexCursor::SelectionAdd);
    CHECK(cursor->selectionCount() == 2);
    submit(&window, editor, 3);
    const auto &data = editor->findResult();
    CHECK(data.results.size() == 2);
    CHECK(data.results.first().offset == 0 && data.results.first().length == 3);
    CHECK(data.results.last().offset == 6 && data.results.last().length == 4);
    const auto tables = window.findChildren<QTableViewExt *>();
    QTableViewExt *view = nullptr;
    for (auto table : tables) {
        if (qobject_cast<FindResultModel *>(table->sourceModel())) {
            view = table;
            break;
        }
    }
    CHECK(view && view->model()->columnCount() == 6);
    const auto index = view->mapFromSource(view->sourceModel()->index(1, 3));
    CHECK(index.isValid());
    Q_EMIT view->doubleClicked(index);
    CHECK(cursor->selectionCount() == 1 && cursor->selectionLength(0) == 4 &&
          cursor->selectionStart(0).offset() == 6);
    submit(&window, editor, 0);
    CHECK(view->model()->columnCount() == 7);
    CHECK(data.results.size() == 1 && data.results.first().length == 10);
    CHECK(data.results.first().encodings == 3);
    qInfo() << "Five tabs, validation, selection isolation, navigation and "
               "dynamic columns passed";
}
