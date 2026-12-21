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

#include "class/search.h"

#include <atomic>
#include <chrono>
#include <future>
#include <memory>

#include <QApplication>
#include <QClipboard>
#include <QDebug>
#include <QElapsedTimer>
#include <QSignalSpy>
#include <QStringConverter>
#include <QTest>
#include <QTextBlock>
#include <QTextLayout>
#include <QUuid>

#include "QHexView/document/buffer/qfilebuffer.h"

#include "control/binarypatternedit.h"

using namespace WingHex;

namespace {
SearchPage scan(const QByteArray &bytes, const SearchPattern &pattern,
                const QList<SearchRange> &ranges = {}) {
    QFileBuffer buffer(4);
    if (!buffer.open(false) || !buffer.insert(0, bytes)) {
        qFatal("Buffer initialization failed");
    }
    const auto session = buffer.readSession(32 * HexStorage::MiB).session;
    if (!session) {
        qFatal("No read session");
    }
    return Search::run(*session, pattern, {}, ranges);
}

void verify(bool ok, int line) {
    if (!ok) {
        qFatal("Failed at line %d", line);
    }
}

#define CHECK(...) verify((__VA_ARGS__), __LINE__)
} // namespace

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    BinaryPatternEdit edit;
    QSignalSpy invalid(&edit, &BinaryPatternEdit::sigOnInvalidPatternInput);
    QTest::keyClicks(&edit, QStringLiteral("4F (AB ?? ){1,3}"));
    QApplication::processEvents();
    CHECK(edit.toPlainText() == QStringLiteral("4F (AB ?"
                                               "?){1,3}"));
    CHECK(edit.document()->firstBlock().layout()->formats().size() >= 4);
    QTest::keyClicks(&edit, QStringLiteral("X"));
    CHECK(invalid.size() == 1);
    QApplication::clipboard()->setText(QStringLiteral("FA!00"));
    edit.paste();
    CHECK(invalid.size() == 2 &&
          edit.toPlainText() == QStringLiteral("4F (AB ?"
                                               "?){1,3}"));
    QApplication::clipboard()->setText(QStringLiteral(" 4A"));
    edit.paste();
    edit.undo();
    CHECK(edit.toPlainText() == QStringLiteral("4F (AB ?"
                                               "?){1,3}"));
    edit.redo();
    CHECK(edit.toPlainText().endsWith(QStringLiteral(" 4A")));
    edit.markError(3, Qt::red);
    CHECK(edit.extraSelections().size() == 1);
    CHECK(edit.extraSelections().first().format.underlineColor() == Qt::red);
    edit.markError(-1, Qt::red);
    CHECK(edit.extraSelections().isEmpty());
    for (const auto &example : QList<QPair<QString, QString>>{
             {QStringLiteral("aa33{5}cc"), QStringLiteral("AA 33{5} CC")},
             {QStringLiteral("4f??{3}4a"), QStringLiteral("4F ??{3} 4A")},
             {QStringLiteral("(aa bb){1,3}cc"),
              QStringLiteral("(AA BB){1,3} CC")},
             {QStringLiteral("aa   bb"), QStringLiteral("AA BB")},
             {QStringLiteral("a?b?"), QStringLiteral("A? B?")}}) {
        edit.clear();
        QApplication::clipboard()->setText(example.first);
        edit.paste();
        CHECK(edit.toPlainText() == example.second);
        edit.undo();
        CHECK(edit.toPlainText().isEmpty());
        edit.redo();
        CHECK(edit.toPlainText() == example.second);
    }
    edit.clear();
    QTest::keyClicks(&edit, QStringLiteral("aa33{5}cc"));
    CHECK(edit.toPlainText() == QStringLiteral("AA 33{5} CC"));
    edit.undo();
    edit.redo();
    CHECK(edit.toPlainText() == QStringLiteral("AA 33{5} CC"));
    edit.clear();
    QTest::keyClicks(&edit, QStringLiteral("a"));
    CHECK(edit.toPlainText() == QStringLiteral("A"));
    QTest::keyClicks(&edit, QStringLiteral("a{1,"));
    CHECK(edit.toPlainText() == QStringLiteral("AA{1,"));
    QTest::keyClicks(&edit, QStringLiteral("3}bb"));
    CHECK(edit.toPlainText() == QStringLiteral("AA{1,3} BB"));
    auto cursor = edit.textCursor();
    cursor.setPosition(8);
    cursor.setPosition(10, QTextCursor::KeepAnchor);
    edit.setTextCursor(cursor);
    QTest::keyClicks(&edit, QStringLiteral("cc"));
    CHECK(edit.toPlainText() == QStringLiteral("AA{1,3} CC"));
    QTest::keyClick(&edit, Qt::Key_Backspace);
    CHECK(edit.toPlainText() == QStringLiteral("AA{1,3} C"));
    QTest::keyClicks(&edit, QStringLiteral("c"));
    CHECK(edit.toPlainText() == QStringLiteral("AA{1,3} CC"));
    cursor = edit.textCursor();
    cursor.setPosition(1);
    edit.setTextCursor(cursor);
    QTest::keyClicks(&edit, QStringLiteral("c"));
    CHECK(edit.toPlainText() == QStringLiteral("AC A{1,3} CC"));
    edit.undo();
    CHECK(edit.toPlainText() == QStringLiteral("AA{1,3} CC"));
    edit.redo();
    CHECK(edit.toPlainText() == QStringLiteral("AC A{1,3} CC"));
    edit.clear();
    QTest::keyClicks(&edit, QStringLiteral("ab cd"));
    CHECK(edit.toPlainText() == QStringLiteral("AB CD"));
    cursor = edit.textCursor();
    cursor.setPosition(1);
    edit.setTextCursor(cursor);
    QTest::keyClicks(&edit, QStringLiteral("c"));
    CHECK(edit.toPlainText() == QStringLiteral("AC BC D"));
    edit.undo();
    CHECK(edit.toPlainText() == QStringLiteral("AB CD"));
    edit.redo();
    CHECK(edit.toPlainText() == QStringLiteral("AC BC D"));
    edit.clear();
    QTest::keyClicks(&edit, QStringLiteral("ab cd"));
    cursor = edit.textCursor();
    cursor.setPosition(3);
    cursor.setPosition(5, QTextCursor::KeepAnchor);
    edit.setTextCursor(cursor);
    QTest::keyClick(&edit, Qt::Key_Backspace);
    CHECK(edit.toPlainText() == QStringLiteral("AB"));
    edit.clear();
    QTest::keyClicks(&edit, QStringLiteral("ab cd"));
    cursor = edit.textCursor();
    cursor.setPosition(2);
    edit.setTextCursor(cursor);
    QTest::keyClick(&edit, Qt::Key_Return);
    CHECK(edit.toPlainText() == QStringLiteral("AB\nCD"));
    edit.clear();
    QApplication::clipboard()->setText(QStringLiteral("aa b\nccdd"));
    edit.paste();
    CHECK(edit.toPlainText() == QStringLiteral("AA B\nCC DD"));
    edit.clear();
    QTest::keyClicks(&edit, QStringLiteral("a b  cd "));
    CHECK(edit.toPlainText() == QStringLiteral("AB CD"));
    cursor = edit.textCursor();
    cursor.setPosition(3);
    edit.setTextCursor(cursor);
    QTest::keyClick(&edit, Qt::Key_Backspace);
    CHECK(edit.toPlainText() == QStringLiteral("AC D"));
    edit.undo();
    CHECK(edit.toPlainText() == QStringLiteral("AB CD"));
    edit.clear();
    QApplication::clipboard()->setText(QStringLiteral("aa33{2}cc"));
    edit.paste();
    BinaryPatternQuery original;
    original.pattern = QStringLiteral("aa33{2}cc");
    BinaryPatternQuery formatted;
    formatted.pattern = edit.toPlainText();
    const auto sample = QByteArray::fromHex("aa3333cc");
    const auto originalMatches = scan(sample, original).matches;
    const auto formattedMatches = scan(sample, formatted).matches;
    CHECK(originalMatches.size() == 1 && formattedMatches.size() == 1);
    CHECK(originalMatches.first().offset == formattedMatches.first().offset &&
          originalMatches.first().length == formattedMatches.first().length);
    BinaryPatternQuery p;
    p.pattern = QStringLiteral("4F??{3}4A");
    auto data = QByteArray::fromHex("4f1122334a");
    CHECK(scan(data, p).matches.size() == 1);
    p.pattern = QStringLiteral("4F (1? ?2){1,2} ?? 4A");
    CHECK(scan(data, p).matches.size() == 1);
    CHECK(scan(data, p, {{0, 2}, {2, 5}}).matches.isEmpty());
    p.pattern = QStringLiteral("AA{2,3}");
    p.limit = 1;
    data = QByteArray(3, char(0xaa));
    QFileBuffer source;
    CHECK(source.open(false));
    CHECK(source.insert(0, data));
    const auto snapshot = source.readSession(32 * HexStorage::MiB).session;
    CHECK(bool(snapshot));
    auto page = Search::run(*snapshot, p, {});
    CHECK(page.matches.size() == 1 && page.matches.first().length == 2 &&
          !page.nextCursor.isEmpty());
    p.cursor = page.nextCursor;
    CHECK(scan(data, p).error == SearchError::InvalidCursor);
    page = Search::run(*snapshot, p, {});
    CHECK(page.matches.size() == 1 && page.matches.first().offset == 1 &&
          page.nextCursor.isEmpty());
    p.pattern = QStringLiteral("AA{2,4}");
    CHECK(Search::run(*snapshot, p, {}).error == SearchError::InvalidCursor);
    p.cursor.clear();
    p.limit = 1000;
    p.pattern = QStringLiteral("??{65536}");
    CHECK(Search::validate(p).maximum == 65536);
    for (const auto &bad :
         QStringList{QStringLiteral("??{0,3}"), QStringLiteral("4F??{0,65536}"),
                     QStringLiteral("(AA{65536}){65536}"), QStringLiteral("A"),
                     QStringLiteral("??{3,2}"), QStringLiteral("??{1,}"),
                     QStringLiteral("(FF")}) {
        p.pattern = bad;
        CHECK(!Search::validate(p).message.isEmpty());
    }
    p.pattern = QStringLiteral("4F ??{1,5} 4A");
    data = QByteArray(65535, 'x') + QByteArray::fromHex("4f114a22334a");
    page = scan(data, p);
    CHECK(page.matches.size() == 1 && page.matches.first().offset == 65535 &&
          page.matches.first().length == 3);
    StringQuery s;
    s.text = QStringLiteral("A\\xE9中");
    s.escapes = true;
    CHECK(scan(QByteArray::fromHex("41e9e4b8ad"), s).matches.size() == 1);
    StringsQuery strings;
    page = scan(QByteArrayLiteral("Hello"), strings);
    CHECK(page.matches.size() == 1 && page.matches.first().encodings == 3);
    strings.categories = 1;
    strings.nullTerminated = true;
    page = scan(QByteArrayLiteral("ABCD1234EFGH\0"), strings);
    CHECK(page.matches.size() == 1 && page.matches.first().offset == 8 &&
          page.matches.first().length == 4);
    strings.encodings = 1;
    page =
        scan(QByteArray(1048577, 'X') + QByteArrayLiteral("\0ABCD\0"), strings);
    CHECK(page.skipped == 1 && page.matches.size() == 1);
    page = scan(QByteArray(1048576, 'X') + QByteArrayLiteral("\0"), strings);
    CHECK(page.matches.size() == 1 && page.matches.first().length == 1048576);
    RegexQuery regex;
    regex.pattern = QStringLiteral("(");
    regex.mode = RegexMode::Full;
    const auto invalidRegex = Search::validate(regex);
    CHECK(invalidRegex.position == 1);
    CHECK(invalidRegex.message.endsWith(QLatin1Char('2')));
    regex.pattern = QStringLiteral("\\d+");
    regex.mode = RegexMode::Extract;
    regex.encodings = 2;
    page = scan(QStringLiteral("中😀12 345").toUtf8(), regex);
    CHECK(page.matches.size() == 2 && page.matches.first().offset == 7 &&
          page.matches.first().length == 2);
    regex.encodings = 4;
    const QByteArray utf16 =
        QStringEncoder(QStringConverter::Utf16LE)(QStringLiteral("中😀12 345"));
    page = scan(QByteArray(65535, 0) + utf16, regex);
    CHECK(page.matches.size() == 2 && page.matches.first().offset == 65541 &&
          page.matches.first().length == 4);
    NumericQuery n;
    n.minimum = QStringLiteral("0");
    n.begin = 3;
    n.stride = SearchStride::Aligned;
    data = QByteArray(16, 0);
    page = scan(data, n);
    CHECK(page.matches.size() == 3 && page.matches.first().offset == 4);
    n.stride = SearchStride::Custom;
    n.step = 4;
    CHECK(scan(data, n).matches.first().offset == 3);
    n.type = SearchNumber::UInt64;
    n.minimum = QStringLiteral("18446744073709551615");
    CHECK(scan(QByteArray(11, char(255)), n).matches.first().value ==
          n.minimum);
    p.pattern = QStringLiteral("(AA BB){0,2} AA{1,2} BB");
    for (int bits = 0; bits < 256; ++bits) {
        QByteArray input;
        for (int j = 0; j < 8; ++j) {
            input.append(char((bits >> j) & 1 ? 0xaa : 0xbb));
        }
        page = scan(input, p);
        int result = 0;
        for (int start = 0; start < input.size(); ++start) {
            int best = 0;
            for (int copies = 0; copies <= 2; ++copies) {
                for (int tail = 1; tail <= 2; ++tail) {
                    const auto expected =
                        QByteArray::fromHex("aabb").repeated(copies) +
                        QByteArray(tail, char(0xaa)) + char(0xbb);
                    if (input.mid(start).startsWith(expected) &&
                        (!best || expected.size() < best)) {
                        best = expected.size();
                    }
                }
            }
            if (best) {
                CHECK(result < page.matches.size());
                CHECK(page.matches.at(result).offset == start &&
                      page.matches.at(result).length == best);
                ++result;
            }
        }
        CHECK(page.matches.size() == result);
    }
    p.pattern = QStringLiteral("41");
    p.limit = 1000;
    CHECK(scan(QByteArray(1000, 'A'), p).nextCursor.isEmpty());
    CHECK(!scan(QByteArray(1001, 'A'), p).nextCursor.isEmpty());
    strings = {};
    strings.encodings = 1 | 4 | 8;
    strings.minimumLength = 2;
    strings.limit = 1;
    QFileBuffer sameStart;
    CHECK(sameStart.open(false));
    CHECK(sameStart.insert(0, QByteArrayLiteral("ABCD")));
    const auto shared = sameStart.readSession(32 * HexStorage::MiB).session;
    int atZero = 0;
    do {
        page = Search::run(*shared, strings, {});
        CHECK(page.error == SearchError::Success && page.matches.size() == 1);
        if (page.matches.first().offset == 0) {
            ++atZero;
        }
        strings.cursor = page.nextCursor;
    } while (!strings.cursor.isEmpty());
    CHECK(atZero == 3);
    // A long optional run with no possible terminator must stay bounded.
    QFileBuffer large(16);
    CHECK(large.open(false));
    CHECK(large.insert(0, QByteArray(8 * HexStorage::MiB, 'A')));
    auto cancel = std::make_shared<std::atomic_bool>(false);
    const auto stress =
        large.readSession(64 * HexStorage::MiB, true, cancel).session;
    CHECK(bool(stress));
    p.pattern = QStringLiteral("??{0,65535} FF");
    page = Search::run(*stress, p, {});
    CHECK(page.error == SearchError::Success && page.matches.isEmpty());
    p.pattern = QStringLiteral("41{0,32767} 41{0,32767} F?");
    auto future = std::async(std::launch::async,
                             [&] { return Search::run(*stress, p, {}); });
    CHECK(future.wait_for(std::chrono::milliseconds(30)) ==
          std::future_status::timeout);
    QElapsedTimer elapsed;
    elapsed.start();
    cancel->store(true);
    CHECK(future.wait_for(std::chrono::seconds(5)) ==
          std::future_status::ready);
    CHECK(future.get().error == SearchError::Cancelled);
    qInfo() << "Cancellation latency (ms)" << elapsed.elapsed();
    qInfo() << "Search checks passed";
}
