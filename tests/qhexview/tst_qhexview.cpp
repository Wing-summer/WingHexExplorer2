#include <atomic>
#include <thread>
#include <vector>

#include <QApplication>
#include <QClipboard>
#include <QFontDatabase>
#include <QImage>
#include <QLoggingCategory>
#include <QPainter>
#include <QScrollBar>
#include <QSignalSpy>
#include <QStringEncoder>
#include <QTableView>
#include <QTemporaryFile>
#include <QtTest>

#include "control/delegate/binarytextitemdelegate.h"
#include "document/buffer/qfilebuffer.h"
#include "model/numshowmodel.h"
#include "qhexview.h"

namespace {
class FontMessageRecorder {
public:
    FontMessageRecorder()
        : m_previousHandler(qInstallMessageHandler(&handleMessage)) {
        s_current = this;
    }

    ~FontMessageRecorder() {
        qInstallMessageHandler(m_previousHandler);
        s_current = nullptr;
    }

    int count() const { return m_count; }

    const QString &firstMessage() const { return m_firstMessage; }

private:
    static void handleMessage(QtMsgType type, const QMessageLogContext &context,
                              const QString &message) {
        if (message.contains(QStringLiteral("OpenType support missing"))) {
            if (s_current->m_count++ == 0) {
                s_current->m_firstMessage = message;
            }
        } else if (s_current->m_previousHandler) {
            s_current->m_previousHandler(type, context, message);
        }
    }

    static FontMessageRecorder *s_current;
    QtMessageHandler m_previousHandler;
    int m_count = 0;
    QString m_firstMessage;
};

FontMessageRecorder *FontMessageRecorder::s_current = nullptr;
} // namespace

class QHexViewTests : public QObject {
    Q_OBJECT
private:
    static QSharedPointer<QHexDocument> document() {
        auto doc = QSharedPointer<QHexDocument>(
            QHexDocument::fromInternalBuffer(false));
        if (!doc->insert(0, QByteArray("0123456789abcdef"))) {
            qFatal("Cannot prepare test document");
        }
        return doc;
    }

    static QImage renderHexLine(QHexView &view) {
        QImage image(1600, 200, QImage::Format_ARGB32);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        painter.setFont(view.font());
        view.renderer()->render(&painter, 0, 1, 0);
        return image;
    }

    static QImage renderGlyph(const GlyphRenderer &renderer,
                              const QRawFont &font, const GlyphStyle &style) {
        QImage image(48, 48, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::white);
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setRenderHint(QPainter::TextAntialiasing);
        renderer.drawGlyph(&painter, QRectF(image.rect()), font, U'A', style);
        painter.end();
        return image;
    }

    static QColor backgroundAt(QHexView &view, int column = 0, int line = 0,
                               bool ascii = false, bool edge = false) {
        auto *renderer = view.renderer();
        QImage image(1600, 200, QImage::Format_ARGB32);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        renderer->render(&painter, line, line + 1, line);
        painter.end();
        const int x =
            qCeil((ascii ? renderer->getAsciiColumnX()
                         : renderer->getHexColumnX()) +
                  renderer->borderSize() +
                  column * (ascii ? 1 : 3) * renderer->getCellWidth()) +
            1;
        const int y =
            edge ? qFloor(renderer->headerLineCount() * renderer->lineHeight() +
                          0.5)
                 : qCeil(renderer->headerLineCount() * renderer->lineHeight()) +
                       2;
        return image.pixelColor(x, y);
    }

private slots:

    void initTestCase() {
        QLoggingCategory::setFilterRules(
            QStringLiteral("qt.text.font.db.info=true"));
    }

    void glyphCachePreservesPaintStyleAndFontSize() {
        auto font = QFontDatabase::systemFont(QFontDatabase::GeneralFont);
        font.setPixelSize(20);
        GlyphRenderer renderer;
        const auto small = renderer.fontForCharacter(font, U'A');
        QVERIFY(small.isValid());
        font.setPixelSize(28);
        const auto large = renderer.fontForCharacter(font, U'A');
        QVERIFY(large.isValid());
        QVERIFY(renderer.glyphSize(large, U'A').width() >
                renderer.glyphSize(small, U'A').width());

        const GlyphStyle plain{Qt::black, {}, false};
        const GlyphStyle strikeOut{Qt::black, {}, true};
        const GlyphStyle outline{Qt::blue, Qt::red, false};
        const auto ordinary = renderGlyph(renderer, small, plain);
        const auto struck = renderGlyph(renderer, small, strikeOut);
        const auto outlined = renderGlyph(renderer, small, outline);
        const auto enlarged = renderGlyph(renderer, large, outline);
        QVERIFY(struck != ordinary);
        QVERIFY(outlined != ordinary);
        QVERIFY(enlarged != outlined);

        QCOMPARE(renderGlyph(renderer, small, plain), ordinary);
        QCOMPARE(renderGlyph(renderer, small, strikeOut), struck);
        QCOMPARE(renderGlyph(renderer, small, outline), outlined);
        QCOMPARE(renderGlyph(renderer, large, outline), enlarged);

        renderer.clearCache();
        const auto resolved = renderer.fontForCharacter(font, U'A');
        QCOMPARE(renderGlyph(renderer, resolved, outline), enlarged);
    }

    void glyphBatchesMatchIndividualDrawing_data() {
        QTest::addColumn<int>("pixelRatio");
        QTest::newRow("standard") << 1;
        QTest::newRow("high-dpi") << 2;
    }

    void glyphBatchesMatchIndividualDrawing() {
        QFETCH(int, pixelRatio);
        auto font = QFontDatabase::systemFont(QFontDatabase::GeneralFont);
        font.setPixelSize(17);
        GlyphRenderer renderer;
        const auto rawFont = renderer.fontForCharacter(font, U'A');
        QVERIFY(rawFont.isValid());

        QImage individual(280 * pixelRatio, 42 * pixelRatio,
                          QImage::Format_ARGB32_Premultiplied);
        individual.setDevicePixelRatio(pixelRatio);
        individual.fill(Qt::white);
        auto grouped = individual;
        QPainter individualPainter(&individual);
        individualPainter.translate(0.4, 0.25);
        individualPainter.setRenderHint(QPainter::Antialiasing);
        individualPainter.setRenderHint(QPainter::TextAntialiasing);
        QPainter groupedPainter(&grouped);
        groupedPainter.translate(0.4, 0.25);
        groupedPainter.setRenderHint(QPainter::Antialiasing);
        groupedPainter.setRenderHint(QPainter::TextAntialiasing);
        GlyphRenderer::Batch batch(&groupedPainter);
        const GlyphStyle styles[]{
            {Qt::black, {}, false},
            {Qt::blue, Qt::red, false},
            {Qt::darkGreen, {}, true},
            {QColor(55, 70, 90, 110), {}, false},
        };

        for (int i = 0; i < 12; ++i) {
            // Exercise adjacent runs, overlapping glyph bounds and fallbacks.
            const QRectF rect(i * 23 - (i == 2 ? 15 : 0), 0, 24, 39);
            const auto &style = styles[i / 3];
            const auto codepoint = char32_t(U'A' + i);
            individualPainter.save();
            renderer.drawGlyph(&individualPainter, rect, rawFont, codepoint,
                               style);
            individualPainter.restore();
            const bool queued =
                renderer.queueGlyph(batch, rect, rawFont, codepoint, style);
            QCOMPARE(queued, i < 6);
            if (!queued) {
                batch.flush();
                groupedPainter.save();
                renderer.drawGlyph(&groupedPainter, rect, rawFont, codepoint,
                                   style);
                groupedPainter.restore();
            }
        }
        batch.flush();
        groupedPainter.end();
        individualPainter.end();
        QCOMPARE(grouped, individual);
    }

    void selectionFormatsHandleRangeBoundariesAndPreview() {
        QHexView view;
        auto doc = document();
        QVERIFY(doc->insert(doc->length(), QByteArray(32, 'z')));
        view.setDocument(doc);
        auto *renderer = view.renderer();
        renderer->setCursorVisible(false);
        renderer->setSelBackgroundColor(Qt::cyan);
        auto *cursor = view.cursor();
        cursor->setPos(2, 0);
        cursor->select(3, QHexCursor::SelectionNormal);
        cursor->setPos(14, 0);
        cursor->select(5, QHexCursor::SelectionAdd);
        cursor->setPos(22, 0);
        cursor->select(1, QHexCursor::SelectionAdd);
        QCOMPARE(cursor->firstSelectionIntersecting(16), 1);
        QCOMPARE(cursor->firstSelectionIntersecting(24),
                 cursor->selectionCount());

        for (const bool ascii : {false, true}) {
            QCOMPARE(backgroundAt(view, 0, 1, ascii), QColor(Qt::cyan));
            QCOMPARE(backgroundAt(view, 2, 1, ascii), QColor(Qt::cyan));
            QCOMPARE(backgroundAt(view, 3, 1, ascii),
                     renderer->bytesBackground());
            QCOMPARE(backgroundAt(view, 6, 1, ascii), QColor(Qt::cyan));
        }

        cursor->setPos(17, 0);
        cursor->select(1, 3, 1,
                       QHexCursor::SelectionModes(QHexCursor::SelectionRemove) |
                           QHexCursor::SelectionPreview);
        QCOMPARE(backgroundAt(view, 0, 1), QColor(Qt::cyan));
        QCOMPARE(backgroundAt(view, 1, 1).rgba(),
                 QColor(Qt::cyan).darker().rgba());
        QCOMPARE(backgroundAt(view, 3, 1).rgba(),
                 QColor(Qt::cyan).darker().rgba());
        QCOMPARE(backgroundAt(view, 4, 1), renderer->bytesBackground());
    }

    void numberPreviewAvoidsFontFallback() {
        FontMessageRecorder messages;
        NumShowModel model;
        const auto value = QString::fromUtf8("A\xde\x80\xde\xa6\xe4\xb8\xad");
        model.setNumData(NumShowModel::UTF16_STR, value);
        QTableView table;
        table.setModel(&model);
        table.setItemDelegate(new BinaryTextItemDelegate(&table));
        table.resize(500, 500);
        table.resizeColumnsToContents();
        table.resizeRowsToContents();
        QImage image(table.size(), QImage::Format_ARGB32);
        table.render(&image);
        QCOMPARE(model.numData(NumShowModel::UTF16_STR), value);
        QCOMPARE(
            model.data(model.index(NumShowModel::UTF16_STR, 0), Qt::DisplayRole)
                .toString(),
            value);
        const auto cell =
            table.visualRect(model.index(NumShowModel::UTF16_STR, 0))
                .translated(table.viewport()->pos());
        model.setNumData(NumShowModel::UTF16_STR, QStringLiteral("...."));
        QImage placeholder(table.size(), QImage::Format_ARGB32);
        table.render(&placeholder);
        QVERIFY(image.copy(cell) != placeholder.copy(cell));
        model.setNumData(NumShowModel::UTF16_STR, value);
        table.selectRow(NumShowModel::UTF16_STR);
        table.render(&placeholder);
        table.setColumnWidth(0, 30);
        table.render(&placeholder);
        QVERIFY2(messages.count() == 0, qPrintable(messages.firstMessage()));
    }

    void numberPreviewSupportsCustomRows() {
        NumShowModel model;
        QCOMPARE(model.rowCount({}), NumShowModel::BuiltinRowCount);

        model.appendCustomRows({QStringLiteral("time_t")});
        QCOMPARE(model.rowCount({}), NumShowModel::BuiltinRowCount + 1);
        QCOMPARE(model
                     .headerData(NumShowModel::BuiltinRowCount, Qt::Vertical,
                                 Qt::DisplayRole)
                     .toString(),
                 QStringLiteral("time_t"));

        model.setCustomNumData(0, QStringLiteral("2026-12-12T00:00:00Z"));
        QCOMPARE(model.numData(NumShowModel::BuiltinRowCount),
                 QStringLiteral("2026-12-12T00:00:00Z"));
        QCOMPARE(model
                     .data(model.index(NumShowModel::BuiltinRowCount, 0),
                           Qt::DisplayRole)
                     .toString(),
                 QStringLiteral("2026-12-12T00:00:00Z"));

        model.appendCustomRows({QStringLiteral("custom")});
        QCOMPARE(model.numData(NumShowModel::BuiltinRowCount),
                 QStringLiteral("2026-12-12T00:00:00Z"));
        model.clear();
        QCOMPARE(model.rowCount({}), NumShowModel::BuiltinRowCount + 2);
        QCOMPARE(model
                     .data(model.index(NumShowModel::BuiltinRowCount, 0),
                           Qt::DisplayRole)
                     .toString(),
                 QStringLiteral("-"));

        model.removeCustomRows(0, 1);
        QCOMPARE(model.rowCount({}), NumShowModel::BuiltinRowCount + 1);
        QCOMPARE(model
                     .headerData(NumShowModel::BuiltinRowCount, Qt::Vertical,
                                 Qt::DisplayRole)
                     .toString(),
                 QStringLiteral("custom"));
    }

    void unicodeCellsAvoidFontScan_data() {
        QTest::addColumn<int>("encoding");
        QTest::addColumn<QByteArray>("bytes");
        QTest::addColumn<QByteArray>("placeholderBytes");
        QTest::addColumn<bool>("hasGlyph");
        const QList<char32_t> characters = {0x0041,  0x4e2d, 0x0628,  0x0915,
                                            0x0780,  0x07a6, 0x10400, 0x1f600,
                                            0xffffd, 0x0378, 0x202e};
        for (auto character : characters) {
            const auto text = QString::fromUcs4(&character, 1);
            bool hasGlyph = false;
            if (QChar::isPrint(character)) {
                for (const auto &family : QFontDatabase::families()) {
                    if (QRawFont::fromFont(QFont(family))
                            .supportsCharacter(character)) {
                        hasGlyph = true;
                        break;
                    }
                }
            }
            // An unassigned/noncharacter scalar of the same encoded size.
            const char32_t placeholder = character < 0x80      ? 0x00
                                         : character < 0x800   ? 0x0378
                                         : character < 0x10000 ? 0xffff
                                                               : 0x10ffff;
            for (auto encoding :
                 {QStringConverter::Utf8, QStringConverter::Utf16LE,
                  QStringConverter::Utf32LE}) {
                QStringEncoder encoder(encoding);
                const QByteArray bytes = encoder(text);
                const QByteArray placeholderBytes =
                    encoder(QString::fromUcs4(&placeholder, 1));
                const auto name =
                    QStringLiteral("U+%1-%2")
                        .arg(uint(character), 0, 16)
                        .arg(QString::fromLatin1(
                            QStringConverter::nameForEncoding(encoding)))
                        .toLatin1();
                QTest::newRow(name.constData())
                    << int(encoding) << bytes << placeholderBytes << hasGlyph;
            }
        }
    }

    void unicodeCellsAvoidFontScan() {
        QFETCH(int, encoding);
        QFETCH(QByteArray, bytes);
        QFETCH(QByteArray, placeholderBytes);
        QFETCH(bool, hasGlyph);
        QCOMPARE(bytes.size(), placeholderBytes.size());
        QHexView view;
        auto doc = QSharedPointer<QHexDocument>(
            QHexDocument::fromInternalBuffer(false));
        QVERIFY(doc->insert(0, bytes));
        view.setDocument(doc);
        auto *renderer = view.renderer();
        renderer->setStringEncoding(QStringConverter::Encoding(encoding));
        renderer->enableCursor(false);

        FontMessageRecorder messages;
        const auto first = renderHexLine(view);
        const auto second = renderHexLine(view);
        // Application fonts can be installed or removed while a view exists.
        QMetaObject::invokeMethod(qGuiApp, "fontDatabaseChanged");
        const auto afterInvalidation = renderHexLine(view);
        QVERIFY2(messages.count() == 0, qPrintable(messages.firstMessage()));
        QCOMPARE(first, second);
        QCOMPARE(first, afterInvalidation);

        QVERIFY(doc->replace(0, placeholderBytes));
        const auto placeholder = renderHexLine(view);
        const QRect asciiRect(
            qCeil(renderer->getAsciiColumnX() + renderer->borderSize()),
            qCeil(renderer->headerLineCount() * renderer->lineHeight()),
            qFloor(renderer->getCellWidth() * bytes.size()),
            qFloor(renderer->lineHeight()));
        if (hasGlyph) {
            QVERIFY(first.copy(asciiRect) != placeholder.copy(asciiRect));
        } else {
            QCOMPARE(first.copy(asciiRect), placeholder.copy(asciiRect));
        }
    }

    void concurrentChunkReadsKeepDeviceCursorConsistent() {
        QTemporaryFile file;
        QVERIFY(file.open());
        QByteArray expected(64 * 1024, 'a');
        for (qsizetype i = 0; i < expected.size(); ++i) {
            expected[i] = char(i % 251);
        }
        QCOMPARE(file.write(expected), qint64(expected.size()));
        QVERIFY(file.flush());
        file.close();
        QFileBuffer chunks;
        QVERIFY(chunks.open(&file, false));
        QVERIFY(chunks.replace(0, QByteArray("X")));
        expected[0] = 'X';
        const auto needle = expected.mid(123, 16);
        std::atomic<bool> correct{true};
        std::vector<std::thread> readers;
        for (int thread = 0; thread < 8; ++thread) {
            readers.emplace_back([&, thread] {
                for (int i = 0; i < 100; ++i) {
                    const auto offset = (thread * 7919 + i * 113) % 65000;
                    if (chunks.read(offset, 97) != expected.mid(offset, 97) ||
                        chunks.indexOf(needle, 0) != expected.indexOf(needle) ||
                        chunks.lastIndexOf(needle, expected.size()) !=
                            expected.lastIndexOf(needle)) {
                        correct = false;
                    }
                }
            });
        }
        for (auto &reader : readers) {
            reader.join();
        }
        QVERIFY(correct.load());
    }

    void rebindingDoesNotDuplicateCursorConnections() {
        QHexView view;
        auto doc = document();
        for (int i = 0; i < 4; ++i) {
            view.setDocument(doc);
        }
        QSignalSpy location(&view, &QHexView::sigOnCursorLocationChanged);
        view.cursor()->moveTo(qsizetype(2));
        QCOMPARE(location.count(), 1);
        QSignalSpy selection(&view, &QHexView::sigOnCursorSelectionChanged);
        view.cursor()->select(qsizetype(2));
        QCOMPARE(selection.count(), 1);
    }

    void selectionAndPositionNotificationsAreIndependent() {
        QHexView view;
        view.setDocument(document());
        auto *cursor = view.cursor();
        QSignalSpy position(&view, &QHexView::sigOnCursorLocationChanged);
        QSignalSpy selection(&view, &QHexView::sigOnCursorSelectionChanged);

        cursor->select(qsizetype(3));
        QCOMPARE(selection.count(), 1);
        QCOMPARE(position.count(), 0);

        cursor->clearSelection();
        cursor->clearSelection();
        QCOMPARE(selection.count(), 2);
        QCOMPARE(position.count(), 0);

        cursor->select(0, 4, 1, QHexCursor::SelectionPreview);
        QCOMPARE(selection.count(), 3);
        QCOMPARE(position.count(), 1);
        QCOMPARE(cursor->position().offset(), 4);

        cursor->mergePreviewSelection();
        QCOMPARE(selection.count(), 4);
        QCOMPARE(position.count(), 2);
        QVERIFY(cursor->hasInternalSelection());
        QVERIFY(!cursor->hasPreviewSelection());

        cursor->moveTo(qsizetype(2), true);
        QCOMPARE(selection.count(), 5);
        QCOMPARE(position.count(), 3);
        QVERIFY(!cursor->hasSelection());

        cursor->select(0, 5, 1, QHexCursor::SelectionPreview);
        cursor->moveTo(qsizetype(3));
        QCOMPARE(selection.count(), 7);
        QCOMPARE(position.count(), 5);
        QVERIFY(!cursor->hasPreviewSelection());
    }

    void documentReplacementOnlySignalsForActiveDocument() {
        QHexCursor otherCursor;
        QHexView view;
        const auto original = document();
        const auto replacement = document();
        const auto currentCursor = view.cursor();
        QSignalSpy contents(&view, &QHexView::sigOnDocumentContentsChanged);
        QSignalSpy position(&view, &QHexView::sigOnCursorLocationChanged);

        view.setDocument(original);
        view.setDocument(original);
        QCOMPARE(contents.count(), 1);

        view.setDocument(original, &otherCursor);
        currentCursor->moveTo(qsizetype(1));
        QCOMPARE(position.count(), 0);
        otherCursor.moveTo(qsizetype(3));
        QCOMPARE(position.count(), 1);
        QCOMPARE(contents.count(), 1);

        view.setDocument(replacement);
        QCOMPARE(contents.count(), 2);
        QVERIFY(original->replace(0, uchar('x')));
        QCOMPARE(contents.count(), 2);
        QVERIFY(replacement->replace(0, uchar('y')));
        QCOMPARE(contents.count(), 3);

        replacement->setHexLineWidth(2);
        QCOMPARE(position.count(), 2);
        QCOMPARE(otherCursor.currentLine(), 1);
        QCOMPARE(otherCursor.position().offset(), 3);
        QCOMPARE(contents.count(), 3);
    }

    void scaleNotifiesOnceAndKeepsConfiguredFontSize() {
        QHexView view;
        view.setFontSize(12);
        QSignalSpy scale(&view, &QHexView::sigOnScaleRateChanged);
        QSignalSpy layout(view.renderer(), &QHexRenderer::sigOnLayoutChanged);

        view.setScaleRate(1.5);
        view.setScaleRate(1.5);
        QCOMPARE(scale.count(), 1);
        QCOMPARE(layout.count(), 1);
        QCOMPARE(view.fontSize(), qreal(12));
        QCOMPARE(view.font().pointSizeF(), qreal(18));
    }

    void sharedCursorKeepsOtherViewsConnected() {
        QHexCursor cursor;
        QHexView first, second;
        auto doc = document();
        first.setDocument(doc, &cursor);
        second.setDocument(doc, &cursor);
        QSignalSpy firstChanges(&first, &QHexView::sigOnCursorLocationChanged);
        QSignalSpy secondChanges(&second,
                                 &QHexView::sigOnCursorLocationChanged);
        second.setDocument(doc, &cursor);
        cursor.moveTo(qsizetype(3));
        QCOMPARE(firstChanges.count(), 1);
        QCOMPARE(secondChanges.count(), 1);
    }

    void displaySettingsDoNotChangeDocument() {
        QHexView view;
        auto doc = document();
        view.setDocument(doc);
        QSignalSpy documentChanges(doc.data(),
                                   &QHexDocument::sigOnDocumentChanged);
        QSignalSpy layout(view.renderer(), &QHexRenderer::sigOnLayoutChanged);
        QSignalSpy repaint(view.renderer(),
                           &QHexRenderer::sigOnRepaintRequested);
        view.setAsciiVisible(false);
        view.setAsciiVisible(false);
        view.setAddressVisible(false);
        view.setHeaderVisible(false);
        view.renderer()->setStringEncoding(QStringConverter::Utf8);
        view.setCursorSync(false);
        QCOMPARE(documentChanges.count(), 0);
        QCOMPARE(layout.count(), 3);
        QCOMPARE(repaint.count(), 2);
    }

    void contentChangesUseDedicatedSignal() {
        QHexView view;
        auto doc = QSharedPointer<QHexDocument>(
            QHexDocument::fromInternalBuffer(false));
        view.resize(320, 80);
        view.setDocument(doc);
        view.show();
        QApplication::processEvents();

        QSignalSpy contents(doc.data(), &QHexDocument::sigOnContentsChanged);
        QSignalSpy documentChanges(doc.data(),
                                   &QHexDocument::sigOnDocumentChanged);
        QVERIFY(doc->insert(0, QByteArray(4096, 'x')));
        QCOMPARE(contents.count(), 1);
        QCOMPARE(documentChanges.count(), 0);
        QTRY_VERIFY(view.verticalScrollBar()->maximum() > 0);

        QVERIFY(
            doc->Insert(view.cursor(), doc->length(), QByteArray("abc"), 1));
        QCOMPARE(contents.count(), 2);
        QCOMPARE(documentChanges.count(), 0);
        doc->undo();
        QCOMPARE(contents.count(), 3);
        QCOMPARE(documentChanges.count(), 0);
        doc->redo();
        QCOMPARE(contents.count(), 4);
        QCOMPARE(documentChanges.count(), 0);

        QVERIFY(doc->remove(0, doc->length()));
        QCOMPARE(contents.count(), 5);
        QCOMPARE(documentChanges.count(), 0);
        QTRY_COMPARE(view.verticalScrollBar()->maximum(), 0);

        QVERIFY(doc->setBaseAddress(0x1000));
        QCOMPARE(contents.count(), 5);
        QCOMPARE(documentChanges.count(), 1);
    }

    void metadataStaysWithinDocumentAndUpdates() {
        QHexView first, second;
        auto firstDoc = document();
        auto secondDoc = document();
        QVERIFY(firstDoc->metadata()->background(0, 2, Qt::red));
        first.setDocument(firstDoc);
        second.setDocument(secondDoc);
        QCOMPARE(backgroundAt(first), QColor(Qt::red));
        QCOMPARE(backgroundAt(second),
                 second.renderer()->bytesAlterBackground());
        firstDoc->metadata()->clear();
        QVERIFY(firstDoc->metadata()->background(0, 2, Qt::green));
        QCOMPARE(backgroundAt(first), QColor(Qt::green));
        QCOMPARE(backgroundAt(first, 3),
                 first.renderer()->bytesAlterBackground());
        first.setDocument(secondDoc);
        QCOMPARE(backgroundAt(first), first.renderer()->bytesAlterBackground());
    }

    void metadataWholeRangeOverwriteAndUndo() {
        QHexView view;
        auto doc = document();
        view.setDocument(doc);
        auto *metadata = doc->metadata();
        QVERIFY(metadata->background(2, 3, Qt::red));
        QVERIFY(metadata->background(5, 7, Qt::blue));
        const auto original = metadata->getAllMetadata();

        QVERIFY(metadata->Metadata(0, 9, {}, Qt::green, {}));
        QCOMPARE(metadata->size(), 1);
        QCOMPARE(metadata->getIndex(9), 0);
        for (const bool ascii : {false, true}) {
            QCOMPARE(backgroundAt(view, 5, 0, ascii), QColor(Qt::green));
        }
        doc->undo();
        QCOMPARE(metadata->getAllMetadata(), original);
        doc->redo();

        QVERIFY(metadata->Metadata(9, 10, {}, Qt::red, {}));
        QCOMPARE(metadata->at(0).end, 8);
        QCOMPARE(metadata->at(metadata->getIndex(9)).background,
                 QColor(Qt::red));

        const auto old = metadata->at(1);
        const QHexMetadataItem replacement(4, 5, Qt::blue, {}, {});
        QVERIFY(metadata->ModifyMetadata(replacement, old));
        QCOMPARE(metadata->size(), 3);
        QCOMPARE(metadata->at(metadata->getIndex(5)), replacement);
        doc->undo();
        QCOMPARE(metadata->size(), 2);
        QCOMPARE(metadata->at(1), old);
        doc->redo();
        QCOMPARE(metadata->at(metadata->getIndex(5)), replacement);
        const QColor transparent(40, 80, 120, 128);
        QVERIFY(metadata->Metadata(4, 5, {}, transparent, {}));
        const auto &item = metadata->at(metadata->getIndex(5));
        QCOMPARE(item.background, transparent);
        QVERIFY(!item.foreground.isValid());

        const auto beforeBatch = metadata->getAllMetadata();
        const QVector<QHexMetadataItem> batch{
            QHexMetadataItem(12, 12, {}, Qt::yellow, {}),
            QHexMetadataItem(14, 14, {}, Qt::yellow, {})};
        QVERIFY(metadata->Metadata(batch));
        const auto afterBatch = metadata->getAllMetadata();
        QCOMPARE(afterBatch.size(), beforeBatch.size() + 2);
        doc->undo();
        QCOMPARE(metadata->getAllMetadata(), beforeBatch);
        doc->redo();
        QCOMPARE(metadata->getAllMetadata(), afterBatch);
    }

    void metadataCoalescenceAndByteRemovalUndo() {
        QHexView view;
        auto doc = document();
        view.setDocument(doc);
        auto *metadata = doc->metadata();
        QVERIFY(metadata->background(0, 3, Qt::red));
        QVERIFY(metadata->background(8, 11, Qt::red));
        const auto original = metadata->getAllMetadata();
        QVERIFY(metadata->Metadata(4, 7, {}, Qt::red, {}));
        QCOMPARE(metadata->size(), 1);
        QCOMPARE(metadata->at(0).end, 11);
        doc->undo();
        QCOMPARE(metadata->getAllMetadata(), original);
        doc->redo();
        QCOMPARE(metadata->size(), 1);

        metadata->clear();
        QVERIFY(metadata->background(2, 2, Qt::red));
        QVERIFY(metadata->background(5, 10, Qt::green));
        const auto beforeRemoval = metadata->getAllMetadata();
        QVERIFY(doc->Remove(view.cursor(), 3, 2, 0));
        QVERIFY(doc->Remove(view.cursor(), 3, 2, 0));
        QCOMPARE(metadata->at(0), beforeRemoval.constFirst());
        QCOMPARE(metadata->at(1).begin, 3);
        QCOMPARE(metadata->at(1).end, 6);
        doc->undo();
        QCOMPARE(metadata->getAllMetadata(), beforeRemoval);
        doc->redo();
        QCOMPARE(metadata->at(1).begin, 3);
        QCOMPARE(metadata->at(1).end, 6);
    }

    void metadataLargeRangeAndLimit() {
        QUndoStack undo;
        QHexMetadata metadata(&undo);
        constexpr qsizetype End = (qsizetype(1) << 30) - 1;
        QVERIFY(metadata.background(0, End, Qt::red));
        QVERIFY(metadata.lineHasMetadata(End / 16));
        metadata.setLineWidth(32);
        QCOMPARE(metadata.get(End / 32).constFirst().length, 32);
        QVERIFY(!metadata.lineHasMetadata(End / 32 + 1));
        QVERIFY(metadata.removeMetadata(End));
        QVERIFY(metadata.get(0).isEmpty());
        QVERIFY(!metadata.lineHasMetadata(0));

        QVector<QHexMetadataItem> ranges;
        ranges.append(QHexMetadataItem(0, 2, {}, Qt::red, {}));
        for (qsizetype i = 1; i < QHexMetadata::RangeLimit - 1; ++i) {
            ranges.append(QHexMetadataItem(4 * i, 4 * i, {}, Qt::red, {}));
        }
        metadata.applyMetas(ranges);
        QCOMPARE(metadata.getAllMetadata(), ranges);
        QVERIFY(!metadata.Metadata(1, 1, {}, Qt::green, {}));
        QCOMPARE(metadata.getAllMetadata(), ranges);
        const QVector<QHexMetadataItem> oversizedBatch{
            QHexMetadataItem(1, 2, {}, Qt::green, {}),
            QHexMetadataItem(3, 3, {}, Qt::blue, {})};
        QVERIFY(!metadata.Metadata(oversizedBatch));
        QCOMPARE(metadata.getAllMetadata(), ranges);
        QVERIFY(!undo.canUndo());
        QVERIFY(metadata.Metadata(1, 2, {}, Qt::green, {}));
        QCOMPARE(metadata.size(), QHexMetadata::RangeLimit);
        QVERIFY(metadata.Metadata(1, 2, {}, Qt::blue, {}));
        QCOMPARE(metadata.size(), QHexMetadata::RangeLimit);
    }

    void selectionUnionAndEndpointRemoval() {
        QHexCursor cursor;
        cursor.setPos(2, 1);
        cursor.select(0, 4, 0, QHexCursor::SelectionNormal);
        cursor.setPos(6, 1);
        cursor.select(0, 8, 0, QHexCursor::SelectionAdd);
        cursor.setPos(5, 1);
        cursor.select(0, 5, 0, QHexCursor::SelectionAdd);
        QCOMPARE(cursor.selectionCount(), 1);
        QCOMPARE(cursor.selectionStart(0).offset(), 2);
        QCOMPARE(cursor.selectionEnd(0).offset(), 8);

        cursor.setPos(8, 1);
        cursor.select(0, 8, 0, QHexCursor::SelectionRemove);
        QCOMPARE(cursor.selectionEnd(0).offset(), 7);
        cursor.setPos(4, 1);
        cursor.select(0, 5, 0, QHexCursor::SelectionRemove);
        QCOMPARE(cursor.selectionCount(), 2);
        QCOMPARE(cursor.selectionEnd(0).offset(), 3);
        QCOMPARE(cursor.selectionStart(1).offset(), 6);
    }

    void metadataBackgroundRemainsVisible_data() {
        QTest::addColumn<QColor>("base");
        QTest::addColumn<QColor>("metadata");
        QTest::newRow("white") << QColor(Qt::white) << QColor(Qt::white);
        QTest::newRow("black") << QColor(Qt::black) << QColor(Qt::black);
        QTest::newRow("near-light") << QColor("#fafafa") << QColor("#f8f9fa");
        QTest::newRow("near-dark") << QColor("#202020") << QColor("#242322");
        QTest::newRow("translucent")
            << QColor(Qt::white) << QColor(255, 0, 0, 5);
        QTest::newRow("middle") << QColor("#808080") << QColor("#808080");
    }

    void metadataBackgroundRemainsVisible() {
        QFETCH(QColor, base);
        QFETCH(QColor, metadata);
        QHexView view;
        auto doc = document();
        QVERIFY(doc->insert(doc->length(), QByteArray("0123456789abcdef")));
        QVERIFY(doc->metadata()->color(0, 31, Qt::black, metadata));
        view.setDocument(doc);
        auto *renderer = view.renderer();
        renderer->enableCursor(false);
        renderer->setBytesAlterBackground(base);
        renderer->setBytesBackground(base);
        for (int line : {0, 1}) {
            for (bool ascii : {false, true}) {
                const auto edge = backgroundAt(view, 2, line, ascii, true);
                QVERIFY(QHexMetadata::calculateContrastRatio(edge, base) >=
                        1.3);
                QImage expected(1, 1, QImage::Format_ARGB32);
                expected.fill(base);
                QPainter painter(&expected);
                painter.fillRect(expected.rect(), metadata);
                painter.end();
                QCOMPARE(backgroundAt(view, 2, line, ascii),
                         expected.pixelColor(0, 0));
            }
        }
        QCOMPARE(doc->metadata()->getAllMetadata().constFirst().background,
                 metadata);
        // A theme change must use the new row background immediately.
        renderer->setBytesAlterBackground(Qt::red);
        const auto edge = backgroundAt(view, 2, 0, false, true);
        // Clearly contrasting fills do not acquire a border after switching.
        if (metadata.alpha() == 255 &&
            QHexMetadata::calculateContrastRatio(metadata, Qt::red) >= 1.3) {
            QCOMPARE(edge, metadata);
        }
        doc->setMetabgVisible(false);
        QCOMPARE(backgroundAt(view), QColor(Qt::red));
        doc->setMetabgVisible(true);
        renderer->setSelBackgroundColor(QColor("#3874d9"));
        view.cursor()->moveTo(qsizetype(0));
        view.cursor()->select(qsizetype(1));
        QCOMPARE(backgroundAt(view), renderer->selBackgroundColor());
    }

    void metadataOutlineLeavesUnderlineClear() {
        for (const auto base : {QColor(Qt::white), QColor(Qt::black)}) {
            for (int pointSize : {10, 18}) {
                QHexView view;
                auto font = view.font();
                font.setPointSize(pointSize);
                view.setFont(font);
                auto doc = document();
                QVERIFY(doc->metadata()->metadata(0, 7, Qt::black, base,
                                                  QStringLiteral("comment")));
                view.setDocument(doc);
                auto *renderer = view.renderer();
                renderer->enableCursor(false);
                renderer->setBytesAlterBackground(base);
                const auto render = [&] {
                    QImage image(1600, 200, QImage::Format_ARGB32);
                    image.fill(base);
                    QPainter painter(&image);
                    renderer->render(&painter, 0, 1, 0);
                    return image;
                };
                const auto framed = render();
                doc->setMetabgVisible(false);
                const auto unframed = render();
                const auto top =
                    renderer->headerLineCount() * renderer->lineHeight();
                // The full lower band must match rendering without a frame,
                // including the outlined underline and both of its ends.
                const auto y = qFloor(top + renderer->lineHeight() - 3);
                const auto bottom = qFloor(top + renderer->lineHeight());
                for (bool ascii : {false, true}) {
                    const auto left = (ascii ? renderer->getAsciiColumnX()
                                             : renderer->getHexColumnX()) +
                                      renderer->borderSize();
                    const auto width =
                        8 * (ascii ? 1 : 3) * renderer->getCellWidth();
                    const QRect band(qFloor(left), y, qCeil(width), bottom - y);
                    QCOMPARE(framed.copy(band), unframed.copy(band));
                    const auto x = qCeil(left) + 2;
                    const auto edgeY = qFloor(top + 0.5);
                    QVERIFY(framed.pixelColor(x, edgeY) !=
                            unframed.pixelColor(x, edgeY));
                }
            }
        }
    }

    void multibyteFallbackHonorsCursorBlink() {
        QHexView view;
        auto doc = document();
        QVERIFY(doc->replace(0, QByteArray::fromHex("c2a2")));
        QVERIFY(doc->metadata()->background(0, 0, Qt::red));
        QVERIFY(doc->metadata()->background(1, 1, Qt::green));
        view.setDocument(doc);
        auto *renderer = view.renderer();
        renderer->setStringEncoding(QStringConverter::Utf8);
        const auto sample = [&] {
            QImage image(1600, 200, QImage::Format_ARGB32);
            image.fill(Qt::transparent);
            QPainter painter(&image);
            renderer->render(&painter, 0, 1, 0);
            painter.end();
            return image.pixelColor(
                qCeil(renderer->getAsciiColumnX() + renderer->borderSize()) + 1,
                qCeil(renderer->headerLineCount() * renderer->lineHeight()) +
                    1);
        };
        renderer->enableCursor(false);
        QCOMPARE(sample(), QColor(Qt::red));
        renderer->enableCursor(true);
        QCOMPARE(sample(), renderer->bytesColor());
    }

    void indexedSelectionUsesItsOwnLength() {
        QHexView view;
        view.setDocument(document());
        auto *cursor = view.cursor();
        cursor->moveTo(qsizetype(0));
        cursor->select(qsizetype(2));
        cursor->moveTo(qsizetype(6));
        cursor->select(qsizetype(3), QHexCursor::SelectionAdd);
        QCOMPARE(cursor->selectionCount(), 2);
        QCOMPARE(cursor->currentSelectionLength(), 5);
        for (int i = 0; i < cursor->selectionCount(); ++i) {
            QCOMPARE(view.selectedBytes(i).size(), cursor->selectionLength(i));
        }
        QCOMPARE(view.selectedBytes().join().size(), 5);
    }

    void multipleSelectionsRemoveFromHighestOffset() {
        for (bool undoable : {false, true}) {
            QHexView view;
            auto doc = document();
            view.setDocument(doc);
            view.cursor()->select(qsizetype(2));
            view.cursor()->moveTo(qsizetype(6));
            view.cursor()->select(qsizetype(3), QHexCursor::SelectionAdd);
            QCOMPARE(view.selectionCount(), 2);
            QVERIFY(undoable ? view.RemoveSelection() : view.removeSelection());
            QCOMPARE(doc->read(0), QByteArray("23459abcdef"));
            if (undoable) {
                doc->undo();
                QCOMPARE(doc->read(0), QByteArray("0123456789abcdef"));
            }
        }
    }

    void offsetMoveForwardsClearSelection() {
        QHexCursor cursor;
        cursor.select(qsizetype(3));
        cursor.moveTo(qsizetype(5), true);
        QVERIFY(!cursor.hasSelection());
        QCOMPARE(cursor.currentNibble(), 1);
        QCOMPARE(cursor.position().offset(), 5);
    }

    void lineWidthPreservesByteOffsets() {
        QHexView view;
        auto doc = document();
        doc->setHexLineWidth(8);
        view.setDocument(doc);
        auto *cursor = view.cursor();
        cursor->moveTo(qsizetype(10));
        QCOMPARE(cursor->currentLine(), 1);
        QCOMPARE(cursor->currentColumn(), 2);
        cursor->select(qsizetype(3));
        doc->setHexLineWidth(4);
        QCOMPARE(cursor->position().offset(), 10);
        QCOMPARE(cursor->selectionStart(0).offset(), 10);
        QCOMPARE(cursor->selectionEnd(0).offset(), 12);
        QCOMPARE(cursor->currentSelectionLength(), 3);
        doc->setHexLineWidth(0);
        QCOMPARE(doc->hexLineWidth(), 4);
    }

    void failedPasteKeepsCursorPosition() {
        QHexView view;
        auto doc = document();
        view.setDocument(doc);
        view.cursor()->moveTo(qsizetype(2));
        view.cursor()->setInsertionMode(QHexCursor::InsertMode);
        QVERIFY(doc->setLockedFile(true));
        qApp->clipboard()->setText(QStringLiteral("AB"));
        QVERIFY(!view.Paste());
        QCOMPARE(view.currentOffset(), 2);
        QVERIFY(!view.paste());
        QCOMPARE(view.currentOffset(), 2);
        QCOMPARE(doc->read(0), QByteArray("0123456789abcdef"));
    }

    void cutReportsCopyLimitOnce() {
        QHexView view;
        view.setDocument(document());
        view.cursor()->select(qsizetype(2));
        view.setCopyLimit(0);
        QSignalSpy limit(&view, &QHexView::sigOnCopyLimitRaised);
        QVERIFY(!view.Cut());
        QCOMPARE(limit.count(), 1);
        QVERIFY(!view.cut(false));
        QCOMPARE(limit.count(), 2);
    }

    void clipboardPasteKeepsUndoSemantics() {
        QHexView view;
        auto doc = document();
        view.setDocument(doc);
        view.cursor()->setInsertionMode(QHexCursor::InsertMode);
        qApp->clipboard()->setText(QStringLiteral("41 42"));
        QVERIFY(view.Paste(true));
        QCOMPARE(doc->read(0, 2), QByteArray("AB"));
        QVERIFY(doc->canUndo());
        doc->undo();
        QCOMPARE(doc->read(0), QByteArray("0123456789abcdef"));
        view.cursor()->moveTo(qsizetype(0));
        QVERIFY(view.paste(true));
        QCOMPARE(doc->read(0, 2), QByteArray("AB"));
        QVERIFY(!doc->canUndo());
    }
};

QTEST_MAIN(QHexViewTests)
#include "tst_qhexview.moc"
