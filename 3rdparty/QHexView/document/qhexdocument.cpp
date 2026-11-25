/*==============================================================================
** Copyright (C) 2024-2027 WingSummer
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
**
** The original License is LPGL from Andres6936/QHexEdit. I have modified a lot
** so I decide to change the Open Source License. You can use the original
** library under LPGL. Thanks for Andres6936's efforts.
** =============================================================================
*/

#include "qhexdocument.h"

#include <limits>

#include <QApplication>
#include <QBuffer>
#include <QClipboard>
#include <QFile>
#include <QThread>

#include "commands/baseaddrcommand.h"
#include "commands/bookmark/bookmarkaddcommand.h"
#include "commands/bookmark/bookmarkclearcommand.h"
#include "commands/bookmark/bookmarkremovecommand.h"
#include "commands/bookmark/bookmarkreplacecommand.h"
#include "commands/hex/insertcommand.h"
#include "commands/hex/removecommand.h"
#include "commands/hex/replacecommand.h"
#include "document/commands/hex/appendcommand.h"

/*======================*/
// added by wingsummer

QList<qsizetype> QHexDocument::getLineBookmarksPos(qsizetype line) {
    QList<qsizetype> pos;
    auto begin = m_hexlinewidth * line;
    auto end = m_hexlinewidth + begin - 1;

    auto lbound = m_bookmarks.lowerBound(begin);
    auto ubound = m_bookmarks.upperBound(end);

    for (auto p = lbound; p != ubound; ++p) {
        pos.append(p.key());
    }

    return pos;
}

bool QHexDocument::lineHasBookMark(qsizetype line) {
    auto begin = m_hexlinewidth * line;
    auto end = m_hexlinewidth + begin - 1;

    auto lbound = m_bookmarks.lowerBound(begin);
    auto ubound = m_bookmarks.upperBound(end);

    return lbound != ubound;
}

void QHexDocument::addUndoCommand(QUndoCommand *command) {
    if (command) {
        m_undostack->push(command);
    }
}

void QHexDocument::setMetabgVisible(bool b) {
    m_metabg = b;
    Q_EMIT sigOnDocumentChanged();
    Q_EMIT sigOnMetaBgVisibleChanged(b);
}

void QHexDocument::setMetafgVisible(bool b) {
    m_metafg = b;
    Q_EMIT sigOnDocumentChanged();
    Q_EMIT sigOnMetaFgVisibleChanged(b);
}

void QHexDocument::setMetaCommentVisible(bool b) {
    m_metacomment = b;
    Q_EMIT sigOnDocumentChanged();
    Q_EMIT sigOnMetaCommentVisibleChanged(b);
}

bool QHexDocument::metabgVisible() const { return m_metabg; }

bool QHexDocument::metafgVisible() const { return m_metafg; }

bool QHexDocument::metaCommentVisible() const { return m_metacomment; }

void QHexDocument::insertBookMarkAdjust(qsizetype offset, qsizetype length) {
    QMap<qsizetype, QString> bms;

    if (m_bookmarks.isEmpty()) {
        return;
    }

#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    auto rmbegin = m_bookmarks.lowerBound(offset);
#else
    auto rmbegin = std::as_const(m_bookmarks).lowerBound(offset);
#endif
    auto addbegin = m_bookmarks.upperBound(offset);

    for (auto p = addbegin; p != m_bookmarks.end(); ++p) {
        bms.insert(p.key() + length, p.value());
    }

#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    for (auto it = rmbegin; it != m_bookmarks.end();) {
        it = m_bookmarks.erase(it);
    }
#else
    m_bookmarks.erase(rmbegin, m_bookmarks.cend());
#endif

    m_bookmarks.insert(bms);
}

QMap<qsizetype, QString> QHexDocument::removeBookMarkAdjust(qsizetype offset,
                                                            qsizetype length) {
    QMap<qsizetype, QString> rmbms;
    QMap<qsizetype, QString> bms;

    if (m_bookmarks.isEmpty()) {
        return {};
    }

    auto rmbegin = std::as_const(m_bookmarks).lowerBound(offset);
    auto addbegin = std::as_const(m_bookmarks).upperBound(offset);

    for (auto p = rmbegin; p != addbegin; ++p) {
        rmbms.insert(p.key(), p.value());
    }

    for (auto p = addbegin; p != m_bookmarks.cend(); ++p) {
        bms.insert(p.key() - length, p.value());
    }

    m_bookmarks.erase(rmbegin, m_bookmarks.cend());
    m_bookmarks.insert(bms);

    return rmbms;
}

void QHexDocument::insertBookMarkAdjustRevert(qsizetype offset,
                                              qsizetype length) {
    QMap<qsizetype, QString> bms;

    if (m_bookmarks.isEmpty()) {
        return;
    }

    auto rmbegin = std::as_const(m_bookmarks).lowerBound(offset);
    auto addbegin = std::as_const(m_bookmarks).upperBound(offset);

    for (auto p = addbegin; p != m_bookmarks.cend(); ++p) {
        bms.insert(p.key() - length, p.value());
    }

    m_bookmarks.erase(rmbegin, m_bookmarks.cend());
    m_bookmarks.insert(bms);
}

void QHexDocument::removeBookMarkAdjustRevert(
    const QMap<qsizetype, QString> &rmbms, qsizetype offset, qsizetype length) {
    QMap<qsizetype, QString> bms;

    if (!m_bookmarks.isEmpty()) {
        auto rmbegin = std::as_const(m_bookmarks).lowerBound(offset);
        auto addbegin = std::as_const(m_bookmarks).upperBound(offset);

        for (auto p = addbegin; p != m_bookmarks.cend(); ++p) {
            bms.insert(p.key() + length, p.value());
        }

        m_bookmarks.erase(rmbegin, m_bookmarks.cend());
        m_bookmarks.insert(bms);
    }

    m_bookmarks.insert(rmbms);
}

bool QHexDocument::isDocSaved() const { return m_undostack->isClean(); }

void QHexDocument::setDocSaved() { m_undostack->setClean(); }

bool QHexDocument::isReadOnly() const { return m_readonly; }

bool QHexDocument::isKeepSize() const { return m_keepsize; }

bool QHexDocument::isLocked() const { return m_islocked; }

void QHexDocument::setLockKeepSize(bool b) { m_lockKeepSize = b; }

bool QHexDocument::lockKeepSize() const { return m_lockKeepSize; }

bool QHexDocument::setLockedFile(bool b) {
    if (m_readonly) {
        return false;
    }
    m_islocked = b;
    Q_EMIT sigOnDocumentLockedFile(b);
    return true;
}

bool QHexDocument::setKeepSize(bool b) {
    if (m_readonly || m_lockKeepSize) {
        return false;
    }

    m_keepsize = b;
    Q_EMIT sigOnDocumentKeepSize(b);
    return true;
}

const QMap<qsizetype, QString> &QHexDocument::bookMarks() const {
    return m_bookmarks;
}

bool QHexDocument::AddBookMark(qsizetype pos, const QString &comment) {
    auto cmd = MakeAddBookMark(nullptr, pos, comment);
    if (cmd) {
        m_undostack->push(cmd);
    }
    return true;
}

bool QHexDocument::RemoveBookMark(qsizetype pos) {
    auto cmd = MakeRemoveBookMark(nullptr, pos);
    if (cmd) {
        m_undostack->push(cmd);
    }
    return true;
}

bool QHexDocument::ModBookMark(qsizetype pos, const QString &comment) {
    auto cmd = MakeModBookMark(nullptr, pos, comment);
    if (cmd) {
        m_undostack->push(cmd);
    }
    return true;
}

bool QHexDocument::ClearBookMark() {
    auto cmd = MakeClearBookMark(nullptr);
    if (cmd) {
        m_undostack->push(cmd);
    }
    return true;
}

bool QHexDocument::SetBaseAddress(quintptr addr) {
    auto cmd = MakeSetBaseAddr(nullptr, addr);
    if (cmd) {
        m_undostack->push(cmd);
    }
    return true;
}

bool QHexDocument::isMetaDataUnsaved() const {
    for (int i = UndoCommandBase::UndoID_MetaCmdBegin;
         i < UndoCommandBase::UndoID_MetaCmdEnd; ++i) {
        if (m_undostack->hasUnsavedId(i)) {
            return true;
        }
    }
    return false;
}

bool QHexDocument::isByteDataUnsaved() const {
    if (m_undostack->cleanIndex() < 0) {
        return true;
    }
    for (int id = UndoCommandBase::UndoID_HexAppend;
         id < UndoCommandBase::UndoID_MetaCmdBegin; ++id) {
        if (m_undostack->hasUnsavedId(id)) {
            return true;
        }
    }
    return false;
}

QUndoCommand *QHexDocument::MakeAddBookMark(QUndoCommand *parent, qsizetype pos,
                                            QString comment) {
    if (pos < length()) {
        return new BookMarkAddCommand(this, pos, comment, parent);
    }
    return nullptr;
}

QUndoCommand *QHexDocument::MakeRemoveBookMark(QUndoCommand *parent,
                                               qsizetype pos) {
    if (m_bookmarks.contains(pos)) {
        return new BookMarkRemoveCommand(this, pos, bookMark(pos), parent);
    }
    return nullptr;
}

QUndoCommand *QHexDocument::MakeModBookMark(QUndoCommand *parent, qsizetype pos,
                                            QString comment) {
    if (m_bookmarks.contains(pos)) {
        return new BookMarkReplaceCommand(this, pos, comment, bookMark(pos),
                                          parent);
    }
    return nullptr;
}

QUndoCommand *QHexDocument::MakeClearBookMark(QUndoCommand *parent) {
    if (m_bookmarks.isEmpty()) {
        return nullptr;
    }
    return new BookMarkClearCommand(this, m_bookmarks, parent);
}

QUndoCommand *QHexDocument::MakeSetBaseAddr(QUndoCommand *parent,
                                            quintptr addr) {
    return new BaseAddrCommand(this, m_baseaddress, addr, parent);
}

bool QHexDocument::addBookMark(qsizetype pos, QString comment) {
    if (!existBookMark(pos)) {
        m_bookmarks.insert(pos, comment);
        Q_EMIT sigOnDocumentChanged();
        Q_EMIT sigOnBookmarkChanged();
        return true;
    }
    return false;
}

QString QHexDocument::bookMark(qsizetype pos) { return m_bookmarks.value(pos); }

bool QHexDocument::bookMarkExists(qsizetype pos) {
    return m_bookmarks.contains(pos);
}

QList<qsizetype> QHexDocument::bookMarkRange(qsizetype begin, qsizetype end) {
    Q_ASSERT(end >= begin && begin >= 0);
    auto it = m_bookmarks.lowerBound(begin);
    auto pend = m_bookmarks.upperBound(end);

    QList<qsizetype> ret;
    while (it != pend) {
        ret.append(it.key());
        it++;
    }
    return ret;
}

qsizetype QHexDocument::bookMarkPos(qsizetype index) {
    Q_ASSERT(index >= 0 && index < m_bookmarks.size());
    return *(std::next(m_bookmarks.keyBegin(), index));
}

bool QHexDocument::RemoveBookMarks(const QList<qsizetype> &pos) {
    if (!m_keepsize) {
        return false;
    }
    if (pos.isEmpty()) {
        return true;
    }
    if (pos.size() == 1) {
        auto p = pos.front();
        m_undostack->push(new BookMarkRemoveCommand(this, p, bookMark(p)));
    } else {
        m_undostack->beginMacro(
            QStringLiteral("[B-G] {cnt: %1}").arg(pos.size()));
        for (const auto &p : pos) {
            m_undostack->push(new BookMarkRemoveCommand(this, p, bookMark(p)));
        }
        m_undostack->endMacro();
    }
    Q_EMIT sigOnDocumentChanged();
    return true;
}

bool QHexDocument::removeBookMark(qsizetype pos) {
    auto ret = m_bookmarks.remove(pos) != 0;
    if (ret) {
        Q_EMIT sigOnBookmarkChanged();
    }
    return ret;
}

bool QHexDocument::modBookMark(qsizetype pos, const QString &comment) {
    if (m_bookmarks.contains(pos)) {
        m_bookmarks[pos] = comment;
        Q_EMIT sigOnBookmarkChanged();
        return true;
    }
    return false;
}

void QHexDocument::clearBookMark() {
    m_bookmarks.clear();
    Q_EMIT sigOnDocumentChanged();
    Q_EMIT sigOnBookmarkChanged();
}

bool QHexDocument::existBookMark(qsizetype pos) {
    return m_bookmarks.contains(pos);
}

qsizetype QHexDocument::bookMarksCount() const { return m_bookmarks.count(); }

void QHexDocument::applyBookMarks(const QMap<qsizetype, QString> &books) {
    if (books.size() > QHEXVIEW_BOOKMARK_LIMIT) {
        return;
    }
    m_bookmarks = books;
    Q_EMIT sigOnDocumentChanged();
    Q_EMIT sigOnBookmarkChanged();
}

void QHexDocument::findAllBytes(qsizetype begin, qsizetype end,
                                const QByteArray &b, QList<qsizetype> &results,
                                const std::function<bool()> &pred) {
    results.clear();
    if (!b.length()) {
        return;
    }
    qsizetype p = begin > 0 ? begin : 0;
    qsizetype e = end > begin ? end : -1;
    auto offset = b.size();
    while (pred()) {
        p = findNext(p, b);
        if (p < 0 || (e > 0 && p > e)) {
            break;
        }

        if (results.size() > QHEXVIEW_FIND_LIMIT) {
            break;
        }
        results.append(p);
        p += offset;
    }
}

void QHexDocument::findAllBytesExt(qsizetype begin, qsizetype end,
                                   const QString &pattern,
                                   QList<qsizetype> &results,
                                   const std::function<bool()> &pred) {
    results.clear();
    if (end < 0) {
        end = m_buffer->length();
    }

    if (pattern.isEmpty() || end > m_buffer->length() || begin >= end) {
        return;
    }
    qsizetype pos = begin;
    qsizetype n = pattern.size();
    while (pos + n <= end && pred()) {
        qsizetype f = findNextExt(pos, pattern);
        if (f < 0 || f + n > end) {
            break;
        }
        results.append(f);
        pos = f + 1;
        if (results.size() >= QHEXVIEW_FIND_LIMIT) {
            break;
        }
    }
}

bool QHexDocument::insert(qsizetype offset, uchar b) {
    if (m_keepsize || m_readonly || m_islocked ||
        (offset < m_buffer->length() && m_metadata->hasMetadata())) {
        return false;
    }
    return this->insert(offset, QByteArray(1, char(b)));
}

bool QHexDocument::insert(qsizetype offset, const QByteArray &data) {
    if (m_keepsize || m_readonly || m_islocked ||
        (offset < m_buffer->length() && m_metadata->hasMetadata())) {
        return false;
    }
    return this->insertInternal(offset, data);
}

bool QHexDocument::replace(qsizetype offset, uchar b) {
    if (m_readonly || m_islocked) {
        return false;
    }
    return this->replace(offset, QByteArray(1, char(b)));
}

bool QHexDocument::replace(qsizetype offset, const QByteArray &data) {
    if (m_readonly || m_islocked) {
        return false;
    }
    return this->replaceInternal(offset, data);
}

bool QHexDocument::remove(qsizetype offset, qsizetype len) {
    if (m_keepsize || m_readonly || m_islocked || m_metadata->hasMetadata()) {
        return false;
    }
    return this->removeInternal(offset, len);
}

bool QHexDocument::insertFragmentInternal(qsizetype offset,
                                          const QFileBuffer::Fragment &data) {
    if (!m_buffer->splice(offset, 0, data)) {
        return false;
    }
    Q_EMIT sigOnContentsChanged();
    return true;
}

bool QHexDocument::replaceFragmentInternal(qsizetype offset,
                                           const QFileBuffer::Fragment &data) {
    if (!m_buffer->splice(offset, HexStorage::length(data), data)) {
        return false;
    }
    Q_EMIT sigOnContentsChanged();
    return true;
}

bool QHexDocument::insertInternal(qsizetype offset, uchar b) {
    return this->insertInternal(offset, QByteArray(1, char(b)));
}

bool QHexDocument::insertInternal(qsizetype offset, const QByteArray &data) {
    if (m_buffer->insert(offset, data)) {
        Q_EMIT sigOnContentsChanged();
        return true;
    }
    return false;
}

bool QHexDocument::replaceInternal(qsizetype offset, uchar b) {
    return this->replaceInternal(offset, QByteArray(1, char(b)));
}

bool QHexDocument::replaceInternal(qsizetype offset, const QByteArray &data) {
    if (m_buffer->replace(offset, data)) {
        Q_EMIT sigOnContentsChanged();
        return true;
    }
    return false;
}

bool QHexDocument::removeInternal(qsizetype offset, qsizetype len) {
    if (m_buffer->remove(offset, len)) {
        Q_EMIT sigOnContentsChanged();
        return true;
    }
    return false;
}

bool QHexDocument::parsePattern(const QString &pattern,
                                QList<PatternByte> &out) {
    out.clear();
    QString p = pattern;
    p.remove(' ');
    if (p.size() % 2 != 0) {
        return false;
    }
    for (int i = 0; i < p.size(); i += 2) {
        QChar hi = p[i], lo = p[i + 1];
        PatternByte pb;
        // high nibble
        if (hi != '?') {
            int v = hex2Int(hi);
            if (v < 0) {
                return false;
            }
            pb.value |= quint8(v << 4);
            pb.mask |= 0xF0;
        }
        // low nibble
        if (lo != '?') {
            int v = hex2Int(lo);
            if (v < 0) {
                return false;
            }
            pb.value |= quint8(v);
            pb.mask |= 0x0F;
        }
        out.append(pb);
    }
    return true;
}

int QHexDocument::hex2Int(const QChar &c) {
    ushort u = c.unicode();
    if (u >= '0' && u <= '9') {
        return u - '0';
    } else if (u >= 'A' && u <= 'F') {
        return 10 + (u - 'A');
    } else if (u >= 'a' && u <= 'f') {
        return 10 + (u - 'a');
    } else {
        return -1;
    }
}

qsizetype QHexDocument::findNextExt(qsizetype begin,
                                    const QList<PatternByte> &patterns) {
    if (patterns.isEmpty() || begin < 0 ||
        begin + patterns.size() > m_buffer->length()) {
        return -1;
    }
    qsizetype n = patterns.size();
    for (qsizetype pos = begin; pos + n <= m_buffer->length(); ++pos) {
        bool ok = true;
        for (qsizetype i = 0; i < n; ++i) {
            if (!matchByte(m_buffer->at(pos + i), patterns[i])) {
                ok = false;
                break;
            }
        }
        if (ok) {
            return pos;
        }
    }
    return -1;
}

qsizetype QHexDocument::findPreviousExt(qsizetype begin,
                                        const QList<PatternByte> &patterns) {
    if (patterns.isEmpty() || begin < 0) {
        return -1;
    }
    qsizetype n = patterns.size();
    qsizetype maxStart = qMin(begin, m_buffer->length() - n);
    for (qsizetype pos = maxStart; pos >= 0; --pos) {
        bool ok = true;
        for (qsizetype i = 0; i < n; ++i) {
            if (!matchByte(m_buffer->at(pos + i), patterns[i])) {
                ok = false;
                break;
            }
        }
        if (ok) {
            return pos;
        }
    }
    return -1;
}

/*======================*/

// modified by wingsummer
QHexDocument::QHexDocument(QFileBuffer *buffer)
    : QObject(), m_baseaddress(0), m_readonly(false), m_keepsize(false),
      m_islocked(false) {
    Q_ASSERT(buffer);
    m_buffer = buffer;
    m_areaindent = DEFAULT_AREA_IDENTATION;
    m_hexlinewidth = DEFAULT_HEX_LINE_LENGTH;

    /*=======================*/
    // added by wingsummer
    m_readonly = !buffer->isWritable();
    if (m_readonly) {
        m_islocked = true;
        m_keepsize = true;
    }
    /*=======================*/

    m_undostack = new QHexUndoStack(this);
    m_metadata = new QHexMetadata(m_undostack, this);
    m_metadata->setLineWidth(m_hexlinewidth);

    connect(m_metadata, &QHexMetadata::sigOnMetadataChanged, this,
            &QHexDocument::sigOnMetaDataChanged);

    /*=======================*/
    // added by wingsummer
    connect(m_undostack, &QUndoStack::canUndoChanged, this,
            &QHexDocument::sigOnCanUndoChanged);
    connect(m_undostack, &QUndoStack::canRedoChanged, this,
            &QHexDocument::sigOnCanRedoChanged);
    connect(m_undostack, &QUndoStack::cleanChanged, this,
            &QHexDocument::sigOnDocumentSaved);

    /*=======================*/
}

QHexDocument::~QHexDocument() {
    m_buffer->close();
    delete m_buffer;
}

bool QHexDocument::isEmpty() const { return m_buffer->isEmpty(); }

bool QHexDocument::canUndo() const { return m_undostack->canUndo(); }

bool QHexDocument::canRedo() const { return m_undostack->canRedo(); }

qsizetype QHexDocument::length() const { return m_buffer->length(); }

quintptr QHexDocument::baseAddress() const { return m_baseaddress; }

int QHexDocument::areaIndent() const { return m_areaindent; }

void QHexDocument::setAreaIndent(quint8 value) { m_areaindent = value; }

int QHexDocument::hexLineWidth() const { return m_hexlinewidth; }

void QHexDocument::setHexLineWidth(quint8 value) {
    if (!value || m_hexlinewidth == value) {
        return;
    }
    m_hexlinewidth = value;
    m_metadata->setLineWidth(value);
    Q_EMIT sigOnHexLineWidthChanged();
}

QHexMetadata *QHexDocument::metadata() const { return m_metadata; }

char QHexDocument::at(qsizetype offset) const {
    return char(m_buffer->at(offset));
}

bool QHexDocument::setBaseAddress(quint64 baseaddress) {
    if (m_baseaddress == baseaddress) {
        return false;
    }

    m_baseaddress = baseaddress;
    Q_EMIT sigOnDocumentChanged();
    return true;
}

void QHexDocument::undo() {
    const auto revision = m_buffer->revision();
    m_undostack->undo();
    if (m_buffer->revision() == revision) {
        Q_EMIT sigOnDocumentChanged();
    }
}

void QHexDocument::redo() {
    const auto revision = m_buffer->revision();
    m_undostack->redo();
    if (m_buffer->revision() == revision) {
        Q_EMIT sigOnDocumentChanged();
    }
}

void QHexDocument::beginMarco(const QString &text) {
    m_undostack->beginMacro(text);
}

void QHexDocument::endMarco() { m_undostack->endMacro(); }

bool QHexDocument::Insert(QHexCursor *cursor, qsizetype offset, uchar b,
                          int nibbleindex) {
    return this->Insert(cursor, offset, QByteArray(1, char(b)), nibbleindex);
}

bool QHexDocument::Replace(QHexCursor *cursor, qsizetype offset, uchar b,
                           int nibbleindex) {
    return this->Replace(cursor, offset, QByteArray(1, char(b)), nibbleindex);
}

bool QHexDocument::Insert(QHexCursor *cursor, qsizetype offset,
                          const QByteArray &data, int nibbleindex) {
    if (m_keepsize || m_readonly || m_islocked) {
        return false;
    }

    auto cmd = MakeInsert(nullptr, cursor, offset, data, nibbleindex);
    if (cmd) {
        m_undostack->push(cmd);
    } else {
        return false;
    }

    return true;
}

void QHexDocument::Append(QHexCursor *cursor, uchar b, int nibbleindex) {
    this->Append(cursor, QByteArray(1, char(b)), nibbleindex);
}

void QHexDocument::Append(QHexCursor *cursor, const QByteArray &data,
                          int nibbleindex) {
    if (m_keepsize || m_readonly || m_islocked) {
        return;
    }
    auto cmd = MakeAppend(nullptr, cursor, data, nibbleindex);
    if (cmd) {
        m_undostack->push(cmd);
    }
}

bool QHexDocument::Replace(QHexCursor *cursor, qsizetype offset,
                           const QByteArray &data, int nibbleindex) {
    if (m_readonly || m_islocked) {
        return false;
    }
    auto cmd = MakeReplace(nullptr, cursor, offset, data, nibbleindex);
    if (cmd) {
        m_undostack->push(cmd);
    } else {
        return false;
    }
    return true;
}

bool QHexDocument::Remove(QHexCursor *cursor, qsizetype offset, qsizetype len,
                          int nibbleindex) {
    if (m_keepsize || m_readonly || m_islocked) {
        return false;
    }
    auto cmd = MakeRemove(nullptr, cursor, offset, len, nibbleindex);
    if (cmd) {
        m_undostack->push(cmd);
    }
    return true;
}

QUndoCommand *QHexDocument::MakeInsert(QUndoCommand *parent, QHexCursor *cursor,
                                       qsizetype offset, uchar b,
                                       int nibbleindex) {
    return MakeInsert(parent, cursor, offset, QByteArray(1, char(b)),
                      nibbleindex);
}

QUndoCommand *QHexDocument::MakeInsert(QUndoCommand *parent, QHexCursor *cursor,
                                       qsizetype offset, const QByteArray &data,
                                       int nibbleindex) {
    if (offset < 0 || offset > length()) {
        return nullptr;
    }
    const auto prepared = m_buffer->prepare(data);
    if (prepared.error != QFileBuffer::Error::None) {
        return nullptr;
    }
    return new InsertCommand(this, cursor, offset, prepared.data, nibbleindex,
                             parent);
}

QUndoCommand *QHexDocument::MakeAppend(QUndoCommand *parent, QHexCursor *cursor,
                                       uchar b, int nibbleindex) {
    return MakeAppend(parent, cursor, QByteArray(1, char(b)), nibbleindex);
}

QUndoCommand *QHexDocument::MakeAppend(QUndoCommand *parent, QHexCursor *cursor,
                                       const QByteArray &data,
                                       int nibbleindex) {
    return new AppendCommand(this, cursor, data, nibbleindex, parent);
}

QUndoCommand *QHexDocument::MakeReplace(QUndoCommand *parent,
                                        QHexCursor *cursor, qsizetype offset,
                                        uchar b, int nibbleindex) {
    return MakeReplace(parent, cursor, offset, QByteArray(1, char(b)),
                       nibbleindex);
}

QUndoCommand *QHexDocument::MakeReplace(QUndoCommand *parent,
                                        QHexCursor *cursor, qsizetype offset,
                                        const QByteArray &data,
                                        int nibbleindex) {
    if (offset < 0 || offset > length() || data.length() > length() - offset) {
        return nullptr;
    }
    const auto prepared = m_buffer->prepare(data);
    if (prepared.error != QFileBuffer::Error::None) {
        return nullptr;
    }
    return new ReplaceCommand(this, offset, prepared.data, cursor, nibbleindex,
                              parent);
}

QUndoCommand *QHexDocument::MakeRemove(QUndoCommand *parent, QHexCursor *cursor,
                                       qsizetype offset, qsizetype len,
                                       int nibbleindex) {
    if (offset < 0 || len < 0 || offset > length() || len > length() - offset) {
        return nullptr;
    }
    return new RemoveCommand(this, offset, len, cursor, nibbleindex, parent);
}

void QHexDocument::pushMakeUndo(QUndoCommand *cmd) {
    if (cmd) {
        m_undostack->push(cmd);
    }
}

QByteArray QHexDocument::read(qsizetype offset, qsizetype len) const {
    return m_buffer->read(offset, len);
}

bool QHexDocument::saveTo(QIODevice *device, bool cleanUndo) {
    auto r = m_buffer->save(device);
    if (r && cleanUndo) {
        m_undostack->setClean(); // added by wingsummer
    }
    return r;
}

qsizetype QHexDocument::findNext(qsizetype begin, const QByteArray &ba) {
    if (begin < 0) {
        return -1;
    }
    return m_buffer->indexOf(ba, begin);
}

qsizetype QHexDocument::findPrevious(qsizetype begin, const QByteArray &ba) {
    if (begin < 0) {
        return -1;
    }
    return m_buffer->lastIndexOf(ba, begin);
}

qsizetype QHexDocument::findNextExt(qsizetype begin, const QString &pattern) {
    QList<PatternByte> patterns;
    if (!parsePattern(pattern, patterns)) {
        return -1;
    }
    return findNextExt(begin, patterns);
}

qsizetype QHexDocument::findPreviousExt(qsizetype begin,
                                        const QString &pattern) {
    QList<PatternByte> patterns;
    if (!parsePattern(pattern, patterns)) {
        return -1;
    }
    return findPreviousExt(begin, patterns);
}

QFileBuffer *QHexDocument::buffer() const { return m_buffer; }

void QHexDocument::setBuffer(QFileBuffer *buffer) {
    if (buffer) {
        delete m_buffer;
        m_buffer = buffer;
    }
}

QUndoStack *QHexDocument::undoStack() const { return m_undostack; }

QHexDocument *QHexDocument::fromDevice(QIODevice *iodevice, bool readonly,
                                       int memoryMiB) {
    auto buffer = std::make_unique<QFileBuffer>(memoryMiB);
    if (!buffer->open(iodevice, readonly)) {
        return nullptr;
    }
    return new QHexDocument(buffer.release());
}

QHexDocument *QHexDocument::fromFile(const QString &filename, bool readonly,
                                     int memoryMiB) {
    if (filename.isEmpty()) {
        return nullptr;
    }
    auto file = std::make_unique<QFile>(filename);
    auto document = fromDevice(file.get(), readonly, memoryMiB);
    if (document) {
        file.release()->setParent(document);
    }
    return document;
}

QHexDocument *QHexDocument::fromInternalBuffer(bool readonly, int memoryMiB) {
    auto hexbuffer = new QFileBuffer(memoryMiB);
    if (hexbuffer->open(readonly)) {
        return new QHexDocument(hexbuffer);
    } else {
        delete hexbuffer;
        return nullptr;
    }
}

QFileBuffer::Error
QHexDocument::commitEdit(EditKind kind, qsizetype offset, qsizetype count,
                         const QFileBuffer::PreparedEdit &edit,
                         quint64 expectedRevision, QHexCursor *cursor) {
    using Error = QFileBuffer::Error;
    if (QThread::currentThread() != thread() || !cursor ||
        cursor->thread() != thread()) {
        return Error::OwnerThreadRequired;
    }
    if (edit.error != Error::None) {
        return edit.error;
    }
    if (m_buffer->revision() != expectedRevision) {
        return Error::Conflict;
    }
    if (m_readonly || m_islocked ||
        (kind != EditKind::Replace &&
         (m_keepsize || m_metadata->hasMetadata()))) {
        return Error::PermissionDenied;
    }
    const auto size = length();
    const auto added = HexStorage::length(edit.data);
    if (offset < 0 || count < 0 || offset > size || count > size - offset ||
        (kind == EditKind::Insert && count != 0) ||
        (kind == EditKind::Replace && count != added) ||
        (kind == EditKind::Remove && added != 0) ||
        added > std::numeric_limits<qsizetype>::max() - (size - count)) {
        return Error::InvalidRange;
    }
    if (!count && !added) {
        return Error::None;
    }
    QUndoCommand *command = nullptr;
    switch (kind) {
    case EditKind::Insert:
        command = new InsertCommand(this, cursor, offset, edit.data, 1);
        break;
    case EditKind::Replace:
        command = new ReplaceCommand(this, offset, edit.data, cursor, 1);
        break;
    case EditKind::Remove:
        command = new RemoveCommand(this, offset, count, cursor, 1);
        break;
    default:
        return Error::InvalidRange;
    }
    m_undostack->push(command);
    return Error::None;
}

QFuture<QFileBuffer::Error>
QHexDocument::editAsync(EditKind kind, qsizetype offset, qsizetype count,
                        const QByteArray &bytes, QHexCursor *cursor,
                        const std::shared_ptr<std::atomic_bool> &cancel) {
    if (QThread::currentThread() != thread()) {
        return QtFuture::makeReadyValueFuture(
            QFileBuffer::Error::OwnerThreadRequired);
    }
    const auto expected = m_buffer->revision();
    const QPointer<QHexCursor> safeCursor(cursor);
    return m_buffer->prepareAsync(bytes, cancel)
        .then(this, [this, kind, offset, count, expected, safeCursor,
                     cancel](const QFileBuffer::PreparedEdit &prepared) {
            if (cancel && cancel->load()) {
                return QFileBuffer::Error::Cancelled;
            }
            return commitEdit(kind, offset, count, prepared, expected,
                              safeCursor);
        });
}

QFuture<QFileBuffer::Error>
QHexDocument::saveFileAsync(const QString &path, bool cleanUndo,
                            const std::shared_ptr<std::atomic_bool> &cancel) {
    if (QThread::currentThread() != thread()) {
        return QtFuture::makeReadyValueFuture(
            QFileBuffer::Error::OwnerThreadRequired);
    }
    return m_buffer->prepareSave(path, cancel)
        .then(this,
              [this, cleanUndo](const QFileBuffer::SaveCandidate &candidate) {
                  const auto error = m_buffer->commitSave(candidate);
                  if (error == QFileBuffer::Error::None && cleanUndo) {
                      m_undostack->setClean();
                  }
                  return error;
              });
}
