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

#include "editorview.h"

#include <limits>
#include <optional>

#include <QFile>
#include <QFileInfo>
#include <QKeyEvent>
#include <QPointer>
#include <QScrollBar>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>

#include "QHexView/document/buffer/qfilebuffer.h"
#include "Qt-Advanced-Docking-System/src/DockWidgetTab.h"
#include "WingPlugin/wingplugincalls_p.h"

#include "class/application/logger.h"
#include "class/file/documentloader.h"
#include "class/file/recenthistory.h"
#include "class/file/workspacemanager.h"
#include "class/plugin/pluginsystem.h"
#include "class/settings/settingmanager.h"
#include "class/util/qkeysequences.h"
#include "control/common/compositeiconengine.h"
#include "luau/plugin/scriptplugin.h"
#include "utilities.h"

namespace {
std::optional<FindResultModel::FindInfo>
readSearchContext(QIODevice &device, qint64 offset, qint64 width) {
    const auto padding = width <= 10 ? 16 - width : 6;
    const auto before = std::min(offset, (padding + 1) / 2);
    const auto after = std::min(device.size() - offset - width, padding / 2);
    FindResultModel::FindInfo context;
    if (!device.seek(offset - before)) {
        return {};
    }
    context.cheader = device.read(before);
    const auto headLength = width <= 10 ? width : 5;
    context.hbuffer = device.read(headLength);
    if (context.cheader.size() != before ||
        context.hbuffer.size() != headLength) {
        return {};
    }
    if (width > 10) {
        if (!device.seek(offset + width - 5)) {
            return {};
        }
        context.tbuffer = device.read(5);
        if (context.tbuffer.size() != 5) {
            return {};
        }
    }
    context.ctailer = device.read(after);
    if (context.ctailer.size() != after) {
        return {};
    }
    return context;
}
} // namespace

constexpr auto CLONE_LIMIT = 3;

EditorView::EditorView(QWidget *parent)
    : ads::CDockWidget(nullptr, QString(), parent) {
    this->setFeatures(
        CDockWidget::DockWidgetFocusable | CDockWidget::DockWidgetMovable |
        CDockWidget::DockWidgetClosable | CDockWidget::DockWidgetPinnable |
        CDockWidget::CustomCloseHandling |
        CDockWidget::DockWidgetDeleteOnClose);
    this->setFocusPolicy(Qt::StrongFocus);
    this->setObjectName(QStringLiteral("EditorView"));

    m_stack = new QStackedWidget(this);
    this->setWidget(m_stack);

    m_hexContainer = new QWidget(m_stack);
    auto hexLayout = new QVBoxLayout(m_hexContainer);
    hexLayout->setSpacing(0);
    hexLayout->setContentsMargins(0, 0, 0, 0);
    m_hex = new QHexView(this);
    m_context = new EditorViewContext(this);

    connect(m_hex, &QHexView::sigOnHeaderAreaClicked, this,
            [this](QHexRenderer::Areas area) {
                switch (area) {
                case QHexRenderer::Areas::AddressArea:
                    Q_EMIT sigOnAddress();
                    break;
                case QHexRenderer::Areas::HexArea: {
                    Q_EMIT sigOnHexWidth();
                } break;
                case QHexRenderer::Areas::AsciiArea:
                    Q_EMIT sigOnEncoding();
                default:
                    break;
                }
            });
    connect(m_hex, &QHexView::sigOnPaintCustomEvent, this,
            [this](int xOffset, qsizetype firstVisible, qsizetype begin,
                   qsizetype end) {
                auto vp = m_hex->viewport();
                QPainter painter(vp);
                auto &plgsys = PluginSystem::instance();

                m_context->setCurrentHorizontalOffset(xOffset);
                m_context->setFirstVisibleLine(firstVisible);
                m_context->setBeginLine(begin);
                m_context->setEndLine(end);

                plgsys.dispatchHexEditorViewPaintEvent(&painter, vp, m_context);
            });

    hexLayout->addWidget(m_hex, 1);
    m_goto = new GotoWidget(this);
    connect(m_goto, &GotoWidget::sigOnJumpToLine, this,
            [this](qsizetype pos, bool isline) {
                auto cur = m_hex->cursor();
                isline ? cur->moveTo(pos, 0) : cur->moveTo(pos);
            });
    hexLayout->addWidget(m_goto);
    m_goto->hide();

    m_stack->addWidget(m_hexContainer);

    m_menu = new QMenu(m_hex);
    auto &shortcut = QKeySequences::instance();

    newAction(m_menu, ThemeManager::StandardIcon::Cut, tr("Cut"),
              &EditorView::sigOnCutFile, QKeySequence::Cut);
    newAction(m_menu, ThemeManager::StandardIcon::CutHex, tr("Cut hex"),
              &EditorView::sigOnCutHex,
              shortcut.keySequence(QKeySequences::Key::CUT_HEX));
    newAction(m_menu, ThemeManager::StandardIcon::Copy, tr("Copy"),
              &EditorView::sigOnCopyFile, QKeySequence::Copy);
    newAction(m_menu, ThemeManager::StandardIcon::CopyHex, tr("Copy hex"),
              &EditorView::sigOnCopyHex,
              shortcut.keySequence(QKeySequences::Key::COPY_HEX));
    newAction(m_menu, ThemeManager::StandardIcon::Paste, tr("Paste"),
              &EditorView::sigOnPasteFile, QKeySequence::Paste);
    newAction(m_menu, ThemeManager::StandardIcon::PasteHex, tr("Paste hex"),
              &EditorView::sigOnPasteHex,
              shortcut.keySequence(QKeySequences::Key::PASTE_HEX));
    newAction(m_menu, ThemeManager::StandardIcon::Delete, tr("Delete"),
              &EditorView::sigOnDelete, QKeySequence::Delete);
    m_menu->addSeparator();
    newAction(m_menu, ThemeManager::StandardIcon::Find, tr("Find"),
              &EditorView::sigOnFindFile, QKeySequence::Find);
    newAction(m_menu, ThemeManager::StandardIcon::Location, tr("Go to"),
              &EditorView::sigOnGoToLine,
              shortcut.keySequence(QKeySequences::Key::GOTO));
    newAction(m_menu, ThemeManager::StandardIcon::Compare, tr("Compare"),
              &EditorView::sigOnDiff,
              shortcut.keySequence(QKeySequences::Key::DIFF_COMPARE));
    newAction(m_menu, ThemeManager::StandardIcon::Fill, tr("Fill"),
              &EditorView::sigOnFill,
              shortcut.keySequence(QKeySequences::Key::HEX_FILL));
    newAction(m_menu, ThemeManager::StandardIcon::Metadata,
              tr("Add annotation"), &EditorView::sigOnMetadata,
              shortcut.keySequence(QKeySequences::Key::METADATA));
    newAction(m_menu, ThemeManager::StandardIcon::Bookmark, tr("Bookmark"),
              &EditorView::sigOnBookMark,
              shortcut.keySequence(QKeySequences::Key::BOOKMARK));
    newAction(m_menu, ThemeManager::StandardIcon::Encoding, tr("Encoding"),
              &EditorView::sigOnEncoding);
    newAction(m_menu, ThemeManager::StandardIcon::Checksum, tr("Checksum"),
              &EditorView::sigOnCheckSum);
    m_hex->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_hex, &QHexView::customContextMenuRequested, this,
            [this](const QPoint &pos) { m_menu->popup(mapToGlobal(pos)); });

    m_stack->setCurrentWidget(m_hexContainer);

    m_cloneChildren.fill(nullptr, CLONE_LIMIT);

    applySettings();

    // build up call tables
    auto mobj = EditorView::metaObject();
    auto total = mobj->methodCount();
    for (int i = mobj->methodOffset(); i < total; ++i) {
        auto m = mobj->method(i);
        // all private slots
        if (m.methodType() == QMetaMethod::Slot &&
            m.access() == QMetaMethod::Private) {
            auto total = m.parameterCount();
            if (total < 1 || m.parameterMetaType(0) !=
                                 QMetaType::fromType<const QObject *>()) {
                continue;
            }

            WingHex::FunctionSig msig;
            msig.fnName = m.nameView();
            msig.types.fill(0);
            msig.typesCount = total - 1;
            Q_ASSERT(msig.types.size() >= msig.typesCount);

            for (int i = 1; i < total; ++i) {
                auto mt = m.parameterType(i);
                msig.types[i - 1] = mt;
            }

            m_api._fnTable.insert(msig, m);
        }
    }

    m_api._fnCaller = this;

    // checksum table data
    m_checkSumVisible.resize(CryptoAlgorithms::PreallocatedSize, true);
    const auto as = CryptographicHash::supportedHashAlgorithms();
    for (const auto &cs : as) {
        m_checkSumData.insert(cs, QString());
    }
    m_scrollPoints.assign(ScrollDataPoints::PreallocatedSize, QPoint{0, 0});

    this->tabWidget()->installEventFilter(this);

    connect(m_stack, &QStackedWidget::currentChanged, this,
            &EditorView::updateIcon);

    m_instances.append(this);
}

EditorView::~EditorView() {
    for (auto *view : std::as_const(m_others)) {
        QObject::disconnect(view, nullptr, this, nullptr);
    }
    if (m_findCancel) {
        m_findCancel->store(true);
    }
    m_instances.removeOne(this);
}

void EditorView::registerView(const QString &id, WingEditorViewWidget *view,
                              const QIcon &viewIcon) {
    Q_ASSERT(view);
    m_others.insert(id, view);
    connect(view, &QObject::destroyed, this, [this, id, view] {
        if (m_others.value(id) == view) {
            m_others.remove(id);
        }
        m_iconOrigin.remove(view);
        m_iconCaches.remove(view);
    });
    m_stack->addWidget(view);
    view->installEventFilter(this);
    applyFunctionTables(view);

    if (!isCloneFile()) {
        connect(view, &WingEditorViewWidget::savedStateChanged, this,
                [this]() { updateDocSavedFlag(m_hex->isSaved()); });

        if (m_pluginData.contains(id)) {
            view->loadState(m_pluginData.value(id));
        }
    }
    m_iconOrigin.insert(view, viewIcon);
    m_iconCaches.insert(view,
                        QIcon(new CompositeIconEngine(
                            viewIcon, m_iconCaches.value(m_hexContainer))));
    view->onWorkSpaceNotify(isWorkSpace());
}

QString EditorView::currentView() const {
    auto curWidget = m_stack->currentWidget();
    if (curWidget == m_hexContainer) {
        return {};
    } else {
        auto o = qobject_cast<WingEditorViewWidget *>(curWidget);
        return m_others.key(o);
    }
}

void EditorView::switchView(const QString &id) {
    auto curWidget = m_stack->currentWidget();
    if (id.isEmpty()) {
        if (curWidget != m_hexContainer) {
            m_stack->setCurrentWidget(m_hexContainer);
            auto o = qobject_cast<WingEditorViewWidget *>(curWidget);
            if (o) {
                o->toggled(false);
            }
        }
    } else {
        if (m_others.contains(id)) {
            auto sw = m_others.value(id);
            if (curWidget != sw) {
                m_stack->setCurrentWidget(sw);
                auto o = qobject_cast<WingEditorViewWidget *>(curWidget);
                if (o) {
                    o->toggled(false);
                }
                sw->toggled(true);
            }
        }
    }
}

void EditorView::registerQMenu(QMenu *menu) {
    if (menu == nullptr) {
        return;
    }
    if (!m_registeredMenuSeparator) {
        m_registeredMenuSeparator = m_menu->addSeparator();
    }
    m_menu->addMenu(menu);
}

void EditorView::unregisterQMenu(QMenu *menu) {
    m_menu->removeAction(menu->menuAction());
    const auto actions = m_menu->actions();
    if (!actions.isEmpty() &&
        actions.constLast() == m_registeredMenuSeparator) {
        delete m_registeredMenuSeparator;
        m_registeredMenuSeparator = nullptr;
    }
}

bool EditorView::isFindBusy() const { return m_findBusy; }

void EditorView::getCheckSum(const QVector<int> &algorithmID) {
    const auto hashes = CryptographicHash::supportedHashAlgorithms();
    for (const auto &cs : hashes) {
        m_checkSumData.insert(cs, QString());
    }

    m_checkSumVisible.assign(decltype(m_checkSumVisible)::PreallocatedSize,
                             false);

    if (m_hex->hasSelection()) {
        auto data = m_hex->selectedBytes();
        for (const auto &c : algorithmID) {
            auto h = hashes.at(c);
            m_checkSumVisible[c] = true;
            m_checkSumData.insert(
                h,
                QString::fromLatin1(
                    CryptographicHash::hash(data.join(), h).toHex().toUpper()));
        }
    } else {
        auto io = m_hex->document()->buffer()->ioDevice();
        for (const auto &c : algorithmID) {
            auto h = hashes.at(c);
            m_checkSumVisible[c] = true;
            m_checkSumData.insert(
                h, QString::fromLatin1(
                       CryptographicHash::hash(io, h).toHex().toUpper()));
        }
    }
}

QFuture<EditorView::FindError> EditorView::findAsync(const SearchQuery &query) {
    if (m_findBusy) {
        return QtFuture::makeReadyValueFuture(FindError::Busy);
    }
    const auto document = m_hex->document();
    if (!document) {
        return QtFuture::makeReadyValueFuture(FindError::ReadFailed);
    }
    const auto cancellation = std::make_shared<std::atomic_bool>(false);
    const auto captured = document->buffer()->readSession(
        std::numeric_limits<quint64>::max(), true, cancellation);
    if (!captured.session) {
        return QtFuture::makeReadyValueFuture(FindError::ReadFailed);
    }
    const auto session = captured.session;
    QList<SearchRange> ranges;
    const auto size = session->length();
    const auto cursor = m_hex->cursor();
    switch (query.scope) {
    case SearchScope::Entire:
        ranges.append(SearchRange{0, size});
        break;
    case SearchScope::Before:
        ranges.append(SearchRange{0, m_hex->currentOffset()});
        break;
    case SearchScope::After:
        ranges.append(SearchRange{m_hex->currentOffset(), size});
        break;
    case SearchScope::Selection: {
        const auto count = cursor->selectionCount();
        for (qsizetype i = 0; i < count; ++i) {
            ranges.append(SearchRange{
                cursor->selectionStart(i).offset(),
                std::min(size, cursor->selectionEnd(i).offset() + 1)});
        }
        if (ranges.isEmpty()) {
            return QtFuture::makeReadyValueFuture(FindError::ReadFailed);
        }
        break;
    }
    }
    m_findBusy = true;
    m_findData.clear();
    Q_EMIT sigOnSearchResultsInvalidated();
    disconnect(m_findChanged);
    m_findCancel = cancellation;
    m_findChanged =
        connect(document.data(), &QHexDocument::sigOnContentsChanged, this,
                [this, cancellation] {
                    cancellation->store(true);
                    m_findData.clear();
                    Q_EMIT sigOnSearchResultsInvalidated();
                });
    const auto lineWidth = m_hex->renderer()->hexLineWidth();
    const QPointer<QHexDocument> expected(document.data());

    struct SearchOutput {
        FindResultModel::FindData data;
        FindError status = FindError::ReadFailed;
    };

    return QtConcurrent::run([session, ranges, query,
                              identity = m_searchIdentity,
                              lineWidth]() -> SearchOutput {
               const auto found =
                   Search::run(*session, query.pattern, identity, ranges);
               if (found.error != SearchError::Success) {
                   return {};
               }
               auto opened = session->createDevice();
               if (!opened.device) {
                   return {};
               }
               FindResultModel::FindData data;
               data.pattern = query.pattern;
               data.skipped = found.skipped;
               if (const auto text = std::get_if<StringQuery>(&query.pattern)) {
                   data.encoding = QStringConverter::encodingForName(
                                       text->encoding.toLatin1())
                                       .value_or(QStringConverter::Utf8);
               }
               for (const auto &match : found.matches) {
                   const auto context = readSearchContext(
                       *opened.device, match.offset, match.length);
                   if (!context) {
                       return {};
                   }
                   data.results.append(FindResultModel::FindResult{
                       match, match.offset / lineWidth,
                       match.offset % lineWidth});
                   data.findData.append(*context);
               }
               return {std::move(data), found.nextCursor.isEmpty()
                                            ? FindError::Success
                                            : FindError::MayOutOfRange};
           })
        .then(this, [this, expected, session](SearchOutput result) {
            m_findBusy = false;
            if (!expected || m_hex->document().data() != expected ||
                expected->buffer()->revision() != session->revision() ||
                !session->sourceUnchanged()) {
                return FindError::SourceChanged;
            }
            m_findData = std::move(result.data);
            return result.status;
        });
}

void EditorView::triggerGoto() {
    m_goto->activeInput(m_hex->currentRow(), m_hex->currentColumn(),
                        m_hex->currentOffset(), m_hex->documentBytes(),
                        m_hex->documentLines());
}

ErrFile EditorView::newFile(size_t index) {
    if (isCloneFile()) {
        return ErrFile::ClonedFile;
    }

    auto istr = QString::number(index);
    QString fname = tr("Untitled") + istr;
    m_docType = DocumentType::File;
    m_isNewFile = true;
    m_checkSumInvalid = false;
    m_workSpaceName.clear();
    m_pluginData.clear();
    auto p = QHexDocument::fromInternalBuffer(
        false, SettingManager::instance().editorPayloadMemoryMiB());
    p->setDocSaved();
    connect(p, &QHexDocument::sigOnDocumentSaved, this,
            &EditorView::updateDocSavedFlag);
    m_hex->setDocument(QSharedPointer<QHexDocument>(p));
    m_hex->cursor()->setInsertionMode(QHexCursor::InsertMode);
    setFileNameUrl(QString(QStringLiteral("file://") + newFileAuthority() +
                           QStringLiteral("/") + fname));
    generateIconBaseCache({});
    updateIcon();
    return ErrFile::Success;
}

ErrFile EditorView::openFile(const QString &filename, bool refreshEditorIcon) {
    if (isCloneFile()) {
        return ErrFile::ClonedFile;
    }

    auto loaded = loadFileDocument(filename);
    if (loaded.error != ErrFile::Success) {
        return loaded.error;
    }
    auto p = loaded.document.data();
    m_hex->setDocument(loaded.document);
    m_hex->setLockedFile(loaded.readOnly);
    m_hex->setKeepSize(true);

    m_docType = DocumentType::File;
    auto fName = loaded.path;
    m_isNewFile = false;
    m_checkSumInvalid = false;
    m_workSpaceName.clear();
    m_pluginData.clear();
    p->setDocSaved();
    connect(p, &QHexDocument::sigOnDocumentSaved, this,
            &EditorView::updateDocSavedFlag);

    setFileNameUrl(QUrl::fromLocalFile(fName));
    if (refreshEditorIcon) {
        generateIconBaseCache(Utilities::getIconFromFile(style(), fName));
        updateIcon();
    }
    return ErrFile::Success;
}

ErrFile EditorView::openExtFile(const QUrl &url, bool refreshEditorIcon) {
    const auto path = url.path();
    if (!path.startsWith(QLatin1Char('/'))) {
        return ErrFile::InvalidFormat;
    }
    return openExtFile(url.authority(), path.sliced(1), refreshEditorIcon);
}

ErrFile EditorView::openExtFile(const QString &ext, const QString &file,
                                bool refreshEditorIcon) {
    auto &plugins = PluginSystem::instance();
    if (plugins.isDevelopmentDeviceStopping(ext)) {
        return ErrFile::DevNotFound;
    }
    auto dev = plugins.ext2Device(ext);
    if (dev == nullptr) {
        return ErrFile::NotExist;
    }

    auto d = dev->onOpenFile(file);
    if (d == nullptr) {
        return ErrFile::NotExist;
    }

    if (d->isSequential()) {
        d->deleteLater();
        return ErrFile::InvalidFormat;
    }

    bool readonly = true;
    if (d->open(QIODevice::ReadWrite)) {
        // ok
        readonly = false;
        d->close();
    } else {
        if (d->open(QIODevice::ReadOnly)) {
            d->close();
        } else {
            d->deleteLater();
            return ErrFile::Permission;
        }
    }

    auto *p = QHexDocument::fromDevice(
        d, readonly, SettingManager::instance().editorPayloadMemoryMiB());

    if (Q_UNLIKELY(p == nullptr)) {
        d->deleteLater();
        return ErrFile::Error;
    }

    if (qobject_cast<ScriptDevicePlugin *>(dev)) {
        d->setParent(p);
    }
    m_hex->setDocument(QSharedPointer<QHexDocument>(p));
    m_hex->setLockedFile(readonly);
    m_hex->setKeepSize(true);
    if (d->keepSize()) {
        m_hex->setLockKeepSize(true);
    }
    m_hex->setKeepSize(d->defaultIsKeepSize());
    m_hex->setLockedFile(d->defaultIsLocked());
    m_hex->cursor()->setInsertionMode(d->defaultIsOverwrite()
                                          ? QHexCursor::OverwriteMode
                                          : QHexCursor::InsertMode);

    auto fileName = WingHex::deviceUrl(ext, file);

    // store the additional info to reload
    m_dev = d;

    m_docType = DocumentType::Extension;
    m_isNewFile = false;
    m_checkSumInvalid = false;
    m_workSpaceName.clear();
    m_pluginData.clear();
    p->setDocSaved();
    connect(p, &QHexDocument::sigOnDocumentSaved, this,
            &EditorView::updateDocSavedFlag);

    setFileNameUrl(fileName);
    if (refreshEditorIcon) {
        generateIconBaseCache(dev->supportedFileIcon());
        updateIcon();
    }
    return ErrFile::Success;
}

ErrFile EditorView::openWorkSpace(const QString &filename) {
    if (isCloneFile()) {
        return ErrFile::ClonedFile;
    }
    if (!QFileInfo::exists(filename)) {
        return ErrFile::NotExist;
    }
    WorkSpaceData data;
    QString error;
    if (!WorkSpaceManager::loadWorkSpace(filename, data, &error)) {
        Logger::warning(error);
        return ErrFile::InvalidFormat;
    }
    return openWorkSpace(filename, data);
}

ErrFile EditorView::openWorkSpace(const QString &filename,
                                  const WorkSpaceData &workspace) {
    if (isCloneFile()) {
        return ErrFile::ClonedFile;
    }

    Q_ASSERT(!filename.isEmpty());
    QFileInfo finfo(filename);
    if (!finfo.exists()) {
        return ErrFile::NotExist;
    }

    WorkSpaceData data = workspace;

    if (WorkSpaceManager::validateWorkSpace(data)) {
        // it's a workspace project
        // we should check the type of "file"

        ErrFile ret;
        const auto &file = data.file;
        if (file.isLocalFile()) {
            // regular file
            ret = openFile(file.toLocalFile(), false);
            m_docType = DocumentType::File;
        } else {
            ret = openExtFile(file, false);
            m_docType = DocumentType::Extension;
        }

        if (ret != ErrFile::Success) {
            m_docType = DocumentType::InValid;
            return ret;
        }

        // apply the content
        auto doc = m_hex->document();

        doc->applyBookMarks(data.bookmarks);
        doc->setBaseAddress(data.infos.base);
        doc->metadata()->applyMetas(data.metas);
        m_pluginData = WorkSpaceManager::pluginData(data);
        doc->setDocSaved();

        // checksum valid
        auto buffer = doc->buffer();
        auto nb = computeFileFingerprint(buffer->ioDevice());
        if (data.infos.checkSum.isEmpty()) {
            // we will automatic resave checksum to project file
            data.infos.checkSum = nb;
            WorkSpaceManager::saveWorkSpace(filename, data);
        } else {
            if (nb != data.infos.checkSum) {
                ret = WingHex::WorkSpaceUnSaved;
                m_checkSumInvalid = true;
                updateDocSavedFlag(false);
            }
        }

        // Don't use filename because it's pointer of origin workSpace
        // It will be empty after openFile or openExtFile
        m_workSpaceName = finfo.absoluteFilePath();
        applyWorkSpaceStyle(this);

        return ret;
    }
    return ErrFile::Error;
}

ErrFile EditorView::save(const QString &workSpaceName, const QString &path,
                         bool isExport, SaveWorkSpaceAttr workSpaceAttr) {
    if (isCloneFile()) {
        return this->cloneParent()->save(workSpaceName, path, isExport,
                                         workSpaceAttr);
    }

    const QPointer<EditorView> view(this);
    const bool saveSelf = path.isEmpty();
    auto saveName = QUrl::fromLocalFile(path);

    if (saveSelf) {
        if (isExport) {
            return ErrFile::NotExist;
        }
        if (isNewFile()) {
            return ErrFile::IsNewFile;
        }
    } else {
        if (isExport) {
            if (this->fileNameUrl() == saveName) {
                return ErrFile::Permission;
            }
        }
    }

    auto fileName = saveSelf ? this->fileNameUrl() : saveName;
    auto doc = m_hex->document();
    auto orginWorkSpace = this->isWorkSpace();

    const bool needSaveWorkspace =
        workSpaceAttr == SaveWorkSpaceAttr::ForceWorkSpace ||
        (workSpaceAttr == SaveWorkSpaceAttr::AutoWorkSpace &&
         (doc->isMetaDataUnsaved() || checkHasUnsavedState()));
    if (!view || !view->isDocumentOpen() || view->m_hex->document() != doc) {
        return ErrFile::Error;
    }

    if (needSaveWorkspace) {
        WorkSpaceData data;
        data.file = fileName.url();
        data.bookmarks = doc->bookMarks();
        data.metas = doc->metadata()->getAllMetadata();

        WorkSpaceInfo infos;
        infos.base = doc->baseAddress();
        auto buffer = doc->buffer();
        infos.checkSum = computeFileFingerprint(buffer->ioDevice());
        if (!savePluginData() || m_hex->document() != doc) {
            return ErrFile::Error;
        }
        WorkSpaceManager::setPluginData(data, m_pluginData);
        data.infos = infos;

        auto b = WorkSpaceManager::saveWorkSpace(workSpaceName, data);
        if (!b) {
            return ErrFile::WorkSpaceUnSaved;
        }
        this->m_workSpaceName = workSpaceName;
        const auto widgets = m_others;
        for (auto item = widgets.cbegin(); item != widgets.cend(); ++item) {
            if (m_others.value(item.key()) != item.value()) {
                continue;
            }
            const QPointer<WingEditorViewWidget> widget(item.value());
            const bool unsaved = widget->hasUnsavedState();
            if (!view || !view->isDocumentOpen() ||
                view->m_hex->document() != doc) {
                return ErrFile::Error;
            }
            if (unsaved && widget) {
                widget->setSaved();
                if (!view || !view->isDocumentOpen() ||
                    view->m_hex->document() != doc) {
                    return ErrFile::Error;
                }
            }
        }

        m_checkSumInvalid = false;
        if (!isExport && saveSelf && !isNewFile() &&
            !doc->isByteDataUnsaved()) {
            doc->setDocSaved();
        }
        updateDocSavedFlag(doc->isDocSaved());
    }

    if (!doc->isDocSaved() || isNewFile() || !saveSelf) {
        if (saveSelf) {
            // when path is empty, only save self
            if (m_docType == DocumentType::Extension) {
                if (doc->saveTo(nullptr, true)) {
                    if (!orginWorkSpace && !workSpaceName.isEmpty()) {
                        applyWorkSpaceStyle(this);
                        notifyOnWorkSpace(true);
                    }
                    return ErrFile::Success;
                }
            } else {
                if (doc->saveTo(nullptr, true)) {
                    m_isNewFile = false;
                    m_docType = DocumentType::File;
                    if (!orginWorkSpace && !workSpaceName.isEmpty()) {
                        applyWorkSpaceStyle(this);
                        notifyOnWorkSpace(true);
                    }
                    return ErrFile::Success;
                }
            }
        } else {
            auto file = std::make_unique<QFile>(path);
            if (doc->saveTo(file.get(), false)) {
                if (!isExport) {
                    auto buffer = doc->buffer();
                    auto previousFile =
                        qobject_cast<QFile *>(buffer->ioDevice());
                    if (!file->open(QIODevice::ReadWrite) ||
                        !buffer->adoptSavedFile(file.get())) {
                        return ErrFile::Permission;
                    }
                    file.release()->setParent(doc.data());
                    if (previousFile && previousFile->parent() == doc.data()) {
                        delete previousFile;
                    }
                    m_isNewFile = false;
                    m_docType = DocumentType::File;
                    const auto absolutePath =
                        QFileInfo(path).absoluteFilePath();
                    if (workSpaceName.isEmpty()) {
                        clearWorkSpaceStyle(this);
                        generateIconBaseCache(
                            Utilities::getIconFromFile(style(), absolutePath));
                        updateIcon();
                    } else {
                        applyWorkSpaceStyle(this);
                    }
                    setFileNameUrl(QUrl::fromLocalFile(absolutePath));
                    doc->setDocSaved();
                }
                if (!orginWorkSpace && !workSpaceName.isEmpty()) {
                    notifyOnWorkSpace(true);
                }
                return ErrFile::Success;
            }
        }
        return ErrFile::Permission;
    }

    if (!orginWorkSpace && !workSpaceName.isEmpty()) {
        applyWorkSpaceStyle(this);
        notifyOnWorkSpace(true);
    }
    return ErrFile::Success;
}

ErrFile EditorView::reload() {
    Q_ASSERT(m_docType != DocumentType::InValid);
    if (isCloneFile()) {
        return this->cloneParent()->reload();
    }
    if (isNewFile()) {
        return ErrFile::IsNewFile;
    }

    if (isExtensionFile() &&
        PluginSystem::instance().isDevelopmentDeviceStopping(
            fileNameUrl().host())) {
        return ErrFile::DevNotFound;
    }
    auto cret = closeFile(true);
    if (cret != ErrFile::Success) {
        return cret;
    }

    switch (documentType()) {
    case DocumentType::File:
        if (m_workSpaceName.isEmpty()) {
            auto fileName = fileNameUrl();
            return openFile(fileName.toLocalFile());
        } else {
            auto fileName = m_workSpaceName;
            return openWorkSpace(fileName);
        }
    case DocumentType::Extension:
        return openExtFile(fileNameUrl());
    default:
        break;
    }
    return ErrFile::Error;
}

ErrFile EditorView::closeFile(bool force) {
    if (m_findCancel) {
        m_findCancel->store(true);
    }
    if (isCloneFile()) {
        m_hex->resetDocument();
        return ErrFile::Success;
    }

    if (!force) {
        if (!isSaved()) {
            return ErrFile::UnSaved;
        }
    }

    if (m_docType == DocumentType::Extension) {
        auto dev = PluginSystem::instance().ext2Device(m_fileName.authority());
        if (!dev && !force) {
            return ErrFile::Error;
        }
        if (dev && m_dev && !dev->onCloseFile(m_dev) && !force) {
            return ErrFile::Permission;
        }
        m_dev = nullptr;
    }

    for (const auto &c : std::as_const(m_cloneChildren)) {
        if (c && c->isDocumentOpen()) {
            c->closeFile(true);
            c->closeDockWidget();
        }
    }

    m_hex->resetDocument();
    return ErrFile::Success;
}

bool EditorView::change2WorkSpace() const {
    return m_workSpaceName.isEmpty() &&
           (m_hex->document()->isMetaDataUnsaved() || checkHasUnsavedState());
}

QHexView *EditorView::hexEditor() const { return m_hex; }

EditorView::DocumentType EditorView::documentType() const { return m_docType; }

void EditorView::setCopyLimit(qsizetype sizeMB) { m_hex->setCopyLimit(sizeMB); }

qsizetype EditorView::copyLimit() const { return m_hex->copyLimit(); }

bool EditorView::isWingEditorViewEnabled(const QString &id) const {
    return m_others.value(id, nullptr) != nullptr;
}

bool EditorView::processWingEditorViewClosing() {
    const QPointer<EditorView> view(this);
    const auto widgets = m_others;
    for (auto it = widgets.cbegin(); it != widgets.cend(); ++it) {
        if (m_others.value(it.key()) == it.value() &&
            (!it.value()->onClosing() || !view || !view->isDocumentOpen())) {
            return false;
        }
    }
    return true;
}

void EditorView::notifyOnWorkSpace(bool workspace) {
    const QPointer<EditorView> view(this);
    const auto widgets = m_others;
    for (auto it = widgets.cbegin(); it != widgets.cend(); ++it) {
        if (m_others.value(it.key()) == it.value()) {
            it.value()->onWorkSpaceNotify(workspace);
            if (!view || !view->isDocumentOpen()) {
                return;
            }
        }
    }
}

void EditorView::raiseAndSwitchView(const QString &id) {
    raise();
    switchView(id);
}

void EditorView::updateDocSavedFlag(bool b) {
    QString fileName = this->infoFileName();
    QString content;

    if (b && !checkHasUnsavedState()) {
        content = fileName;
    } else {
        content = QStringLiteral("* ") + fileName;
    }

    setWindowTitle(content);
    for (int i = 0; i < m_cloneChildren.size(); ++i) {
        auto c = m_cloneChildren.at(i);
        if (c) {
            c->setWindowTitle(content + QStringLiteral(" : ") +
                              QString::number(i + 1));
        }
    }
}

void EditorView::generateIconBaseCache(const QIcon &baseIcon) {
    m_iconCaches.insert(m_hexContainer, baseIcon);
    if (baseIcon.isNull()) {
        return;
    }

    for (const auto &w : std::as_const(m_others)) {
        if (w) {
            m_iconCaches.insert(w, QIcon(new CompositeIconEngine(
                                       m_iconOrigin.value(w), baseIcon)));
        } else {
            m_iconCaches.insert(w, {});
        }
    }
}

void EditorView::updateIcon() {
    auto cur = m_stack->currentWidget();
    this->setIcon(m_iconCaches.value(cur, m_iconCaches.value(m_hexContainer)));
}

bool EditorView::isStateSaveEnabled() const { return false; }

bool EditorView::hasCloneChildren() const {
    for (const auto &c : m_cloneChildren) {
        if (c) {
            return true;
        }
    }
    return false;
}

void EditorView::closeAllClonedChildren() {
    for (const auto &c : std::as_const(m_cloneChildren)) {
        if (c) {
            c->deleteDockWidget();
        }
    }
}

void EditorView::applySettings() {
    auto &set = SettingManager::instance();
    m_hex->setHeaderVisible(set.editorShowHeader());
    m_hex->setAddressVisible(set.editorShowcol());
    m_hex->setAsciiVisible(set.editorShowtext());
    m_hex->setFontSize(set.editorfontSize());
}

qsizetype EditorView::findAvailCloneIndex() {
    return m_cloneChildren.indexOf(nullptr);
}

void EditorView::setFileNameUrl(const QUrl &fileName) {
    if (isCloneFile()) {
        this->cloneParent()->setFileNameUrl(fileName);
    }
    if (fileName.isValid()) {
        m_fileName = fileName;
        updateDocSavedFlag(true);
    }
}

bool EditorView::savePluginData() {
    const QPointer<EditorView> view(this);
    const auto widgets = m_others;
    for (auto it = widgets.cbegin(); it != widgets.cend(); ++it) {
        if (m_others.value(it.key()) != it.value()) {
            continue;
        }
        const QPointer<WingEditorViewWidget> widget(it.value());
        const bool unsaved = widget->hasUnsavedState();
        if (!view || !view->isDocumentOpen()) {
            return false;
        }
        if (!widget || !unsaved) {
            continue;
        }
        const auto data = widget->saveState();
        if (!view || !view->isDocumentOpen()) {
            return false;
        }
        if (widget && m_others.value(it.key()) == widget) {
            if (data.isEmpty()) {
                m_pluginData.remove(it.key());
            } else {
                m_pluginData.insert(it.key(), data);
            }
        }
    }
    return true;
}

bool EditorView::checkHasUnsavedState() const {
    if (m_checkSumInvalid || m_cleanUpedPluginData) {
        return true;
    }
    if (m_others.isEmpty()) {
        return false;
    }
    const QPointer<const EditorView> view(this);
    const auto widgets = m_others;
    for (auto it = widgets.cbegin(); it != widgets.cend(); ++it) {
        if (m_others.value(it.key()) == it.value() &&
            it.value()->hasUnsavedState()) {
            return true;
        }
        if (!view || !view->isDocumentOpen()) {
            break;
        }
    }
    return false;
}

void EditorView::switchViewStackLoop(bool next) {
    auto curIdx = m_stack->currentIndex();
    auto delta = next ? 1 : -1;
    auto total = m_stack->count();
    curIdx += delta;
    if (curIdx < 0) {
        curIdx = total - 1;
    }
    if (curIdx >= total) {
        curIdx = 0;
    }
    m_stack->setCurrentIndex(curIdx);
}

QList<WingEditorViewWidget *>
EditorView::editorViewWidgets(const QStringList &ids) const {
    if (ids.isEmpty()) {
        return {};
    }
    QList<WingEditorViewWidget *> ws;
    ws.reserve(ids.size());
    for (auto &id : ids) {
        auto w = m_others.value(id);
        if (w) {
            ws.append(w);
        }
    }
    return ws;
}

void EditorView::applyFunctionTables(WingEditorViewWidget *view) {
    CallTableEvent ev(&m_api);
    QApplication::sendEvent(view, &ev);
}

QByteArray EditorView::computeFileFingerprint(QIODevice *device) {
    Q_ASSERT(device);

    if (!device->isOpen() || !device->isReadable()) {
        return {};
    }

    auto savedPos = device->pos();
    auto fileSize = device->size();
    if (fileSize < 0) {
        device->seek(savedPos);
        return {};
    }

    constexpr qsizetype checksumLimit = 1024ll * 1024 * 512; // 512MB
    constexpr qsizetype checksumLimitQuator = checksumLimit / 4;

    constexpr static auto blockCacl = [](QIODevice *device,
                                         qsizetype pos) -> QByteArray {
        qint64 savedPos = device->pos();
        if (device->seek(pos)) {
            QCryptographicHash hash(QCryptographicHash::Md5);
            char buffer[1024];
            std::memset(buffer, 0, sizeof(buffer));
            QByteArrayView bufferView(buffer);
            int length;

            static_assert(checksumLimitQuator % sizeof(buffer) == 0,
                          "aligned buffer count");
            constexpr auto total = checksumLimitQuator / sizeof(buffer);
            for (int i = 0; i < total; ++i) {
                if ((length = device->read(buffer, sizeof(buffer))) > 0) {
                    hash.addData(bufferView);
                }
            }

            device->seek(savedPos);
            return hash.result();
        }
        return {};
    };

    QByteArray finalResult;
    if (fileSize <= checksumLimit) {
        finalResult =
            CryptographicHash::hash(device, CryptographicHash::Algorithm::Md5);
    } else {
        qint64 denom = 3;
        qint64 span = fileSize - checksumLimitQuator;
        qint64 step = span / denom;

        QByteArray partDigests;
        partDigests.reserve(16 * 4);

        for (int i = 0; i < 4; ++i) {
            qint64 start = i * step;
            partDigests.append(blockCacl(device, start));
        }

        QCryptographicHash finalHash(QCryptographicHash::Md5);
        finalHash.addData(partDigests);
        char numBuffer[sizeof(fileSize)];
        qToLittleEndian(fileSize, numBuffer);
        finalHash.addData(QByteArrayView(numBuffer));
        finalResult = finalHash.result();
    }

    device->seek(savedPos);
    return finalResult;
}

bool EditorView::checkErrAndReport(const QObject *sender, const char *func) {
    for (auto p = m_others.constBegin(); p != m_others.constEnd(); ++p) {
        if (*p == sender) {
            return false;
        }
    }
    qCritical("[EvilCall] Invalid sender called '%s'", func);
    return true;
}

bool EditorView::checkThreadAff() {
    if (QThread::currentThread() != qApp->thread()) {
        qWarning("Operation is not allowed outside the GUI thread");
        return false;
    }
    return true;
}

void EditorView::applyWorkSpaceStyle(EditorView *view) {
    view->generateIconBaseCache(ThemeManager::instance().standardIcon(
        ThemeManager::StandardIcon::Project));
    view->updateIcon();
    auto tab = view->tabWidget();
    tab->setStyleSheet(QStringLiteral("QLabel {text-decoration: underline;}"));

    if (!view->isCloneFile()) {
        for (const auto &c : std::as_const(view->m_cloneChildren)) {
            if (c) {
                applyWorkSpaceStyle(c);
            }
        }
    }
}

void EditorView::clearWorkSpaceStyle(EditorView *view) {
    auto tab = view->tabWidget();
    tab->setStyleSheet({});

    if (!view->isCloneFile()) {
        for (const auto &c : std::as_const(view->m_cloneChildren)) {
            if (c) {
                clearWorkSpaceStyle(c);
            }
        }
    }
}

bool EditorView::existsServiceHost(const QObject *caller, const QString &puid) {
    if (checkErrAndReport(caller, __func__)) {
        return false;
    }

    return PluginSystem::instance().existsServiceHost(caller, puid);
}

bool EditorView::invokeServiceImpl(const QObject *sender, const QString &puid,
                                   const MetaCallInfo &infos) {
    if (checkErrAndReport(sender, __func__)) {
        return false;
    }

    return PluginSystem::instance().invokeServiceImpl(sender, puid, infos);
}

QUrl EditorView::currentDocFile(const QObject *caller) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return {};
        }
    }

    return fileNameUrl();
}

QString EditorView::currentDocFileName(const QObject *caller) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return {};
        }
    }

    auto file = fileNameUrl();
    return file.url();
}

QUrl EditorView::currentDocWorkSpace(const QObject *caller) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return {};
        }
    }

    if (isWorkSpace()) {
        return QUrl::fromLocalFile(m_workSpaceName);
    } else {
        return {};
    }
}

QString EditorView::currentDocWorkSpaceName(const QObject *caller) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return {};
        }
    }

    if (isWorkSpace()) {
        return m_workSpaceName;
    } else {
        return {};
    }
}

bool EditorView::isReadOnly(const QObject *caller) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return true;
        }
    }

    return m_hex->isReadOnly();
}

bool EditorView::isInsertionMode(const QObject *caller) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    return m_hex->cursor()->insertionMode() ==
           QHexCursor::InsertionMode::InsertMode;
}

bool EditorView::isKeepSize(const QObject *caller) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return {};
        }
    }

    return m_hex->isKeepSize();
}

bool EditorView::isLocked(const QObject *caller) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return true;
        }
    }

    return m_hex->isLocked();
}

qsizetype EditorView::documentLines(const QObject *caller) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return -1;
        }
    }

    return m_hex->documentLines();
}

qsizetype EditorView::documentBytes(const QObject *caller) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return -1;
        }
    }

    return m_hex->documentBytes();
}

qsizetype EditorView::currentRow(const QObject *caller) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return -1;
        }
    }

    return m_hex->currentRow();
}

qsizetype EditorView::currentColumn(const QObject *caller) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return -1;
        }
    }

    return m_hex->currentColumn();
}

qsizetype EditorView::currentOffset(const QObject *caller) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return -1;
        }
    }

    return m_hex->currentOffset();
}

qsizetype EditorView::selectedLength(const QObject *caller) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return -1;
        }
    }

    return m_hex->cursor()->currentSelectionLength();
}

QByteArray EditorView::selectedBytes(const QObject *caller, qsizetype index) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return {};
        }
    }

    return m_hex->selectedBytes(index);
}

QByteArrayList EditorView::selectionBytes(const QObject *caller) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return {};
        }
    }

    return m_hex->selectedBytes();
}

qsizetype EditorView::selectionLength(const QObject *caller, qsizetype index) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return -1;
        }
    }

    auto cursor = m_hex->cursor();
    if (index >= 0 && index < cursor->selectionCount()) {
        return cursor->selectionLength(index);
    }
    return -1;
}

qsizetype EditorView::selectionCount(const QObject *caller) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return -1;
        }
    }

    return m_hex->selectionCount();
}

bool EditorView::stringVisible(const QObject *caller) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    return m_hex->asciiVisible();
}

bool EditorView::addressVisible(const QObject *caller) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    return m_hex->addressVisible();
}

bool EditorView::headerVisible(const QObject *caller) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    return m_hex->headerVisible();
}

quintptr EditorView::addressBase(const QObject *caller) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return 0;
        }
    }

    return m_hex->addressBase();
}

bool EditorView::isModified(const QObject *caller) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    return !m_hex->isSaved();
}

qint8 EditorView::readInt8(const QObject *caller, qsizetype offset) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return 0;
        }
    }

    return readBasicTypeContent<qint8>(this, offset, m_rwlock);
}

qint16 EditorView::readInt16(const QObject *caller, qsizetype offset) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return 0;
        }
    }

    return readBasicTypeContent<qint16>(this, offset, m_rwlock);
}

qint32 EditorView::readInt32(const QObject *caller, qsizetype offset) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return 0;
        }
    }

    return readBasicTypeContent<qint32>(this, offset, m_rwlock);
}

qint64 EditorView::readInt64(const QObject *caller, qsizetype offset) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return 0;
        }
    }

    return readBasicTypeContent<qint64>(this, offset, m_rwlock);
}

quint8 EditorView::readUInt8(const QObject *caller, qsizetype offset) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return 0;
        }
    }

    return readBasicTypeContent<quint8>(this, offset, m_rwlock);
}

quint16 EditorView::readUInt16(const QObject *caller, qsizetype offset) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return 0;
        }
    }

    return readBasicTypeContent<quint16>(this, offset, m_rwlock);
}

quint32 EditorView::readUInt32(const QObject *caller, qsizetype offset) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return 0;
        }
    }

    return readBasicTypeContent<quint32>(this, offset, m_rwlock);
}

quint64 EditorView::readUInt64(const QObject *caller, qsizetype offset) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return 0;
        }
    }

    return readBasicTypeContent<quint64>(this, offset, m_rwlock);
}

float EditorView::readFloat(const QObject *caller, qsizetype offset) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return qQNaN();
        }
    }

    return readBasicTypeContent<float>(this, offset, m_rwlock);
}

double EditorView::readDouble(const QObject *caller, qsizetype offset) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return qQNaN();
        }
    }

    return readBasicTypeContent<double>(this, offset, m_rwlock);
}

QString EditorView::readString(const QObject *caller, qsizetype offset,
                               const QString &encoding) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return {};
        }
    }

    QReadLocker locker(&m_rwlock);
    auto doc = m_hex->document();
    auto pos = doc->findNext(offset, QByteArray(1, 0));
    if (pos < 0) {
        pos = doc->findNext(offset, QByteArray(1, '\n'));
        if (pos < 0) {
            return {};
        }
    }
    auto len = pos - offset;
    if (len > 1024 * 1024 * copyLimit()) {
        return {};
    }
    auto buffer = doc->read(offset, len);
    return Utilities::decodingString(buffer,
                                     Utilities::encodingForName(encoding));
}

QByteArray EditorView::readBytes(const QObject *caller, qsizetype offset,
                                 qsizetype count) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return {};
        }
    }
    if (count > 1024 * 1024 * copyLimit()) {
        return {};
    }
    QReadLocker locker(&m_rwlock);
    return m_hex->document()->read(offset, count);
}

WingHex::SearchPage
EditorView::findStrings(const QObject *caller,
                        const WingHex::StringsQuery &query) {
    return search(caller, query);
}

WingHex::SearchPage EditorView::findString(const QObject *caller,
                                           const WingHex::StringQuery &query) {
    return search(caller, query);
}

WingHex::SearchPage EditorView::findRegex(const QObject *caller,
                                          const WingHex::RegexQuery &query) {
    return search(caller, query);
}

WingHex::SearchPage
EditorView::findPattern(const QObject *caller,
                        const WingHex::BinaryPatternQuery &query) {
    return search(caller, query);
}

WingHex::SearchPage
EditorView::findNumeric(const QObject *caller,
                        const WingHex::NumericQuery &query) {
    return search(caller, query);
}

WingHex::SearchPage EditorView::search(const QObject *caller,
                                       const SearchPattern &query) {
    if (caller != &PluginSystem::instance() &&
        checkErrAndReport(caller, __func__)) {
        return {};
    }
    QReadLocker locker(&m_rwlock);
    const auto document = m_hex->document();
    if (!document) {
        return {};
    }
    const auto captured = document->buffer()->readSession(
        std::numeric_limits<quint64>::max(), true);
    if (!captured.session) {
        SearchPage page;
        page.error = SearchError::ReadFailed;
        return page;
    }
    auto page = Search::run(*captured.session, query, m_searchIdentity);
    if (document->buffer()->revision() != captured.session->revision()) {
        page = {};
        page.error = SearchError::SourceChanged;
    }
    return page;
}

qsizetype EditorView::findNext(const QObject *caller, qsizetype begin,
                               const QByteArray &ba) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return -1;
        }
    }
    QReadLocker locker(&m_rwlock);
    return m_hex->document()->findNext(begin, ba);
}

qsizetype EditorView::findPrevious(const QObject *caller, qsizetype begin,
                                   const QByteArray &ba) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return -1;
        }
    }
    QReadLocker locker(&m_rwlock);
    return m_hex->document()->findPrevious(begin, ba);
}

QString EditorView::bookMarkComment(const QObject *caller, qsizetype pos) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return {};
        }
    }

    return m_hex->document()->bookMark(pos);
}

bool EditorView::existBookMark(const QObject *caller, qsizetype pos) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    return m_hex->document()->existBookMark(pos);
}

bool EditorView::setLockedFile(const QObject *caller, bool b) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (!checkThreadAff()) {
            return false;
        }
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    return m_hex->setLockedFile(b);
}

bool EditorView::setKeepSize(const QObject *caller, bool b) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (!checkThreadAff()) {
            return false;
        }
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    return m_hex->setKeepSize(b);
}

bool EditorView::setStringVisible(const QObject *caller, bool b) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (!checkThreadAff()) {
            return false;
        }
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    m_hex->setAsciiVisible(b);
    return true;
}

bool EditorView::setAddressVisible(const QObject *caller, bool b) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (!checkThreadAff()) {
            return false;
        }
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    m_hex->setAddressVisible(b);
    return true;
}

bool EditorView::setHeaderVisible(const QObject *caller, bool b) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (!checkThreadAff()) {
            return false;
        }
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    m_hex->setHeaderVisible(b);
    return true;
}

bool EditorView::setAddressBase(const QObject *caller, quintptr base) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (!checkThreadAff()) {
            return false;
        }
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    m_hex->setAddressBase(base);
    return true;
}

bool EditorView::beginMarco(const QObject *caller, const QString &txt) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (!checkThreadAff()) {
            return false;
        }
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    m_hex->document()->beginMarco(txt);
    return true;
}

bool EditorView::endMarco(const QObject *caller) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (!checkThreadAff()) {
            return false;
        }
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    m_hex->document()->endMarco();
    return true;
}

bool EditorView::writeInt8(const QObject *caller, qsizetype offset,
                           qint8 value) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    return writeBasicTypeContent(this, offset, value, nullptr, m_rwlock);
}

bool EditorView::writeInt16(const QObject *caller, qsizetype offset,
                            qint16 value) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    return writeBasicTypeContent(this, offset, value, nullptr, m_rwlock);
}

bool EditorView::writeInt32(const QObject *caller, qsizetype offset,
                            qint32 value) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    return writeBasicTypeContent(this, offset, value, nullptr, m_rwlock);
}

bool EditorView::writeInt64(const QObject *caller, qsizetype offset,
                            qint64 value) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    return writeBasicTypeContent(this, offset, value, nullptr, m_rwlock);
}

bool EditorView::writeUInt8(const QObject *caller, qsizetype offset,
                            quint8 value) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    return writeBasicTypeContent(this, offset, value, nullptr, m_rwlock);
}

bool EditorView::writeUInt16(const QObject *caller, qsizetype offset,
                             quint16 value) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    return writeBasicTypeContent(this, offset, value, nullptr, m_rwlock);
}

bool EditorView::writeUInt32(const QObject *caller, qsizetype offset,
                             quint32 value) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    return writeBasicTypeContent(this, offset, value, nullptr, m_rwlock);
}

bool EditorView::writeUInt64(const QObject *caller, qsizetype offset,
                             quint64 value) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    return writeBasicTypeContent(this, offset, value, nullptr, m_rwlock);
}

bool EditorView::writeFloat(const QObject *caller, qsizetype offset,
                            float value) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    return writeBasicTypeContent(this, offset, value, nullptr, m_rwlock);
}

bool EditorView::writeDouble(const QObject *caller, qsizetype offset,
                             double value) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    return writeBasicTypeContent(this, offset, value, nullptr, m_rwlock);
}

bool EditorView::writeString(const QObject *caller, qsizetype offset,
                             const QString &value, const QString &encoding) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    auto doc = m_hex->document();
    auto unicode =
        Utilities::encodingString(value, Utilities::encodingForName(encoding));
    auto cmd = doc->MakeReplace(nullptr, m_hex->cursor(), offset, unicode);
    if (cmd) {
        QWriteLocker l(&m_rwlock);
        doc->pushMakeUndo(cmd);
        return true;
    }
    return false;
}

bool EditorView::writeBytes(const QObject *caller, qsizetype offset,
                            const QByteArray &data) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    auto doc = m_hex->document();
    auto cmd = doc->MakeReplace(nullptr, m_hex->cursor(), offset, data);
    if (cmd) {
        QWriteLocker l(&m_rwlock);
        doc->pushMakeUndo(cmd);
        return true;
    }
    return false;
}

bool EditorView::insertInt8(const QObject *caller, qsizetype offset,
                            qint8 value) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    return insertBasicTypeContent(this, offset, value, nullptr, m_rwlock);
}

bool EditorView::insertInt16(const QObject *caller, qsizetype offset,
                             qint16 value) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    return insertBasicTypeContent(this, offset, value, nullptr, m_rwlock);
}

bool EditorView::insertInt32(const QObject *caller, qsizetype offset,
                             qint32 value) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    return insertBasicTypeContent(this, offset, value, nullptr, m_rwlock);
}

bool EditorView::insertInt64(const QObject *caller, qsizetype offset,
                             qint64 value) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    return insertBasicTypeContent(this, offset, value, nullptr, m_rwlock);
}

bool EditorView::insertUInt8(const QObject *caller, qsizetype offset,
                             quint8 value) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    return insertBasicTypeContent(this, offset, value, nullptr, m_rwlock);
}

bool EditorView::insertUInt16(const QObject *caller, qsizetype offset,
                              quint16 value) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    return insertBasicTypeContent(this, offset, value, nullptr, m_rwlock);
}

bool EditorView::insertUInt32(const QObject *caller, qsizetype offset,
                              quint32 value) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    return insertBasicTypeContent(this, offset, value, nullptr, m_rwlock);
}

bool EditorView::insertUInt64(const QObject *caller, qsizetype offset,
                              quint64 value) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    return insertBasicTypeContent(this, offset, value, nullptr, m_rwlock);
}

bool EditorView::insertFloat(const QObject *caller, qsizetype offset,
                             float value) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    return insertBasicTypeContent(this, offset, value, nullptr, m_rwlock);
}

bool EditorView::insertDouble(const QObject *caller, qsizetype offset,
                              double value) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    return insertBasicTypeContent(this, offset, value, nullptr, m_rwlock);
}

bool EditorView::insertString(const QObject *caller, qsizetype offset,
                              const QString &value, const QString &encoding) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    auto doc = m_hex->document();
    auto unicode =
        Utilities::encodingString(value, Utilities::encodingForName(encoding));
    auto cmd = doc->MakeInsert(nullptr, m_hex->cursor(), offset, unicode);
    if (cmd) {
        QWriteLocker l(&m_rwlock);
        doc->pushMakeUndo(cmd);
        return true;
    }
    return false;
}

bool EditorView::insertBytes(const QObject *caller, qsizetype offset,
                             const QByteArray &data) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    auto doc = m_hex->document();
    auto cmd = doc->MakeInsert(nullptr, m_hex->cursor(), offset, data);
    if (cmd) {
        QWriteLocker l(&m_rwlock);
        doc->pushMakeUndo(cmd);
        return true;
    }
    return false;
}

bool EditorView::appendInt8(const QObject *caller, qint8 value) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    return appendBasicTypeContent(this, value, nullptr, m_rwlock);
}

bool EditorView::appendInt16(const QObject *caller, qint16 value) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    return appendBasicTypeContent(this, value, nullptr, m_rwlock);
}

bool EditorView::appendInt32(const QObject *caller, qint32 value) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    return appendBasicTypeContent(this, value, nullptr, m_rwlock);
}

bool EditorView::appendInt64(const QObject *caller, qint64 value) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    return appendBasicTypeContent(this, value, nullptr, m_rwlock);
}

bool EditorView::appendUInt8(const QObject *caller, quint8 value) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    return appendBasicTypeContent(this, value, nullptr, m_rwlock);
}

bool EditorView::appendUInt16(const QObject *caller, quint16 value) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    return appendBasicTypeContent(this, value, nullptr, m_rwlock);
}

bool EditorView::appendUInt32(const QObject *caller, quint32 value) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    return appendBasicTypeContent(this, value, nullptr, m_rwlock);
}

bool EditorView::appendUInt64(const QObject *caller, quint64 value) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    return appendBasicTypeContent(this, value, nullptr, m_rwlock);
}

bool EditorView::appendFloat(const QObject *caller, float value) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    return appendBasicTypeContent(this, value, nullptr, m_rwlock);
}

bool EditorView::appendDouble(const QObject *caller, double value) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    return appendBasicTypeContent(this, value, nullptr, m_rwlock);
}

bool EditorView::appendString(const QObject *caller, const QString &value,
                              const QString &encoding) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    auto doc = m_hex->document();
    auto unicode =
        Utilities::encodingString(value, Utilities::encodingForName(encoding));
    auto cmd = doc->MakeAppend(nullptr, m_hex->cursor(), unicode);
    if (cmd) {
        QWriteLocker l(&m_rwlock);
        doc->pushMakeUndo(cmd);
        return true;
    }
    return false;
}

bool EditorView::appendBytes(const QObject *caller, const QByteArray &data) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    auto doc = m_hex->document();
    auto cmd = doc->MakeAppend(nullptr, m_hex->cursor(), data);
    if (cmd) {
        QWriteLocker l(&m_rwlock);
        doc->pushMakeUndo(cmd);
        return true;
    }
    return false;
}

bool EditorView::removeBytes(const QObject *caller, qsizetype offset,
                             qsizetype len) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    auto doc = m_hex->document();
    auto cmd = doc->MakeRemove(nullptr, m_hex->cursor(), offset, len);
    if (cmd) {
        QWriteLocker l(&m_rwlock);
        doc->pushMakeUndo(cmd);
        return true;
    }
    return false;
}

bool EditorView::moveTo(const QObject *caller, qsizetype line, qsizetype column,
                        int nibbleindex, bool clearSelection) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (!checkThreadAff()) {
            return false;
        }
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    m_hex->cursor()->moveTo(line, column, nibbleindex, clearSelection);
    return true;
}

bool EditorView::moveTo(const QObject *caller, qsizetype offset,
                        bool clearSelection) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (!checkThreadAff()) {
            return false;
        }
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    m_hex->cursor()->moveTo(offset, clearSelection);
    return true;
}

bool EditorView::select(const QObject *caller, qsizetype offset,
                        qsizetype length, SelectionMode mode) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (!checkThreadAff()) {
            return false;
        }
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    auto cursor = m_hex->cursor();
    cursor->moveTo(offset);
    QHexCursor::SelectionMode smode;
    switch (mode) {
    case WingHex::SelectionMode::Add:
        smode = QHexCursor::SelectionAdd;
        break;
    case WingHex::SelectionMode::Remove:
        smode = QHexCursor::SelectionRemove;
        break;
    case WingHex::SelectionMode::Single:
        smode = QHexCursor::SelectionNormal;
        break;
    }
    cursor->select(length, smode);
    return true;
}

bool EditorView::setInsertionMode(const QObject *caller, bool isinsert) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (!checkThreadAff()) {
            return false;
        }
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    m_hex->cursor()->setInsertionMode(isinsert ? QHexCursor::InsertMode
                                               : QHexCursor::OverwriteMode);
    return true;
}

bool EditorView::metadata(const QObject *caller, qsizetype begin,
                          qsizetype length, const QColor &fgcolor,
                          const QColor &bgcolor, const QString &comment) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (!checkThreadAff()) {
            return false;
        }
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    if (begin < 0 || length <= 0 ||
        length > std::numeric_limits<qsizetype>::max() - begin) {
        return false;
    }

    auto doc = m_hex->document();
    auto cmd = doc->metadata()->MakeMetadata(nullptr, begin, begin + length - 1,
                                             fgcolor, bgcolor, comment);
    if (cmd) {
        doc->pushMakeUndo(cmd);
        return true;
    }

    return false;
}

bool EditorView::removeMetadata(const QObject *caller, qsizetype offset) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (!checkThreadAff()) {
            return false;
        }
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    auto doc = m_hex->document();
    auto cmd = doc->metadata()->MakeRemoveMetadata(nullptr, offset);
    if (cmd) {
        doc->pushMakeUndo(cmd);
        return true;
    }

    return false;
}

bool EditorView::clearMetadata(const QObject *caller) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (!checkThreadAff()) {
            return false;
        }
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    auto doc = m_hex->document();
    auto cmd = doc->metadata()->MakeClear(nullptr);
    if (cmd) {
        doc->pushMakeUndo(cmd);
        return true;
    }

    return false;
}

bool EditorView::setMetaVisible(const QObject *caller, bool b) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (!checkThreadAff()) {
            return false;
        }
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    auto doc = m_hex->document();
    doc->setMetafgVisible(b);
    doc->setMetabgVisible(b);
    doc->setMetaCommentVisible(b);
    return true;
}

bool EditorView::setMetafgVisible(const QObject *caller, bool b) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (!checkThreadAff()) {
            return false;
        }
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    auto doc = m_hex->document();
    doc->setMetafgVisible(b);
    return true;
}

bool EditorView::setMetabgVisible(const QObject *caller, bool b) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (!checkThreadAff()) {
            return false;
        }
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    auto doc = m_hex->document();
    doc->setMetabgVisible(b);
    return true;
}

bool EditorView::setMetaCommentVisible(const QObject *caller, bool b) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (!checkThreadAff()) {
            return false;
        }
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    auto doc = m_hex->document();
    doc->setMetaCommentVisible(b);
    return true;
}

qint64 EditorView::bookMarkCount(const QObject *caller) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (!checkThreadAff()) {
            return -1;
        }
        if (checkErrAndReport(caller, __func__)) {
            return -1;
        }
    }

    auto doc = m_hex->document();
    return doc->bookMarksCount();
}

qint64 EditorView::bookMarkPos(const QObject *caller, qsizetype index) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (!checkThreadAff()) {
            return -1;
        }
        if (checkErrAndReport(caller, __func__)) {
            return -1;
        }
    }

    auto doc = m_hex->document();
    if (index < 0 || index >= doc->bookMarksCount()) {
        return -1;
    }
    return doc->bookMarkPos(index);
}

qint64 EditorView::metadataCount(const QObject *caller) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (!checkThreadAff()) {
            return -1;
        }
        if (checkErrAndReport(caller, __func__)) {
            return -1;
        }
    }

    auto doc = m_hex->document();
    auto meta = doc->metadata();
    return meta->size();
}

MetadataInfo EditorView::metadataInfoByIndex(const QObject *caller,
                                             qsizetype index) {
    MetadataInfo info{-1, -1, {}, {}, {}};
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (!checkThreadAff()) {
            return info;
        }
        if (checkErrAndReport(caller, __func__)) {
            return info;
        }
    }

    auto doc = m_hex->document();
    auto meta = doc->metadata();
    if (index < 0 || index >= meta->size()) {
        return info;
    }

    auto r = meta->at(index);
    info.begin = r.begin;
    info.end = r.end;
    info.foreground = r.foreground;
    info.background = r.background;
    info.comment = r.comment;
    return info;
}

MetadataInfo EditorView::metadataInfo(const QObject *caller, qsizetype offset) {
    MetadataInfo info{-1, -1, {}, {}, {}};
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (!checkThreadAff()) {
            return info;
        }
        if (checkErrAndReport(caller, __func__)) {
            return info;
        }
    }

    auto doc = m_hex->document();
    auto meta = doc->metadata();
    auto r = meta->getIndex(offset);
    if (r >= 0) {
        auto m = meta->at(r);
        info.begin = m.begin;
        info.end = m.end;
        info.foreground = m.foreground;
        info.background = m.background;
        info.comment = m.comment;
    }
    return info;
}

bool EditorView::addBookMark(const QObject *caller, qsizetype pos,
                             const QString &comment) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (!checkThreadAff()) {
            return false;
        }
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    auto doc = m_hex->document();
    auto cmd = doc->MakeAddBookMark(nullptr, pos, comment);
    if (cmd) {
        doc->pushMakeUndo(cmd);
        return true;
    }
    return false;
}

bool EditorView::modBookMark(const QObject *caller, qsizetype pos,
                             const QString &comment) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (!checkThreadAff()) {
            return false;
        }
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    auto doc = m_hex->document();
    auto cmd = doc->MakeModBookMark(nullptr, pos, comment);
    if (cmd) {
        doc->pushMakeUndo(cmd);
        return true;
    }
    return false;
}

bool EditorView::removeBookMark(const QObject *caller, qsizetype pos) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (!checkThreadAff()) {
            return false;
        }
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    auto doc = m_hex->document();
    auto cmd = doc->MakeRemoveBookMark(nullptr, pos);
    if (cmd) {
        doc->pushMakeUndo(cmd);
        return true;
    }
    return false;
}

bool EditorView::clearBookMark(const QObject *caller) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (!checkThreadAff()) {
            return false;
        }
        if (checkErrAndReport(caller, __func__)) {
            return false;
        }
    }

    auto doc = m_hex->document();
    auto cmd = doc->MakeClearBookMark(nullptr);
    if (cmd) {
        doc->pushMakeUndo(cmd);
        return true;
    }
    return false;
}

void EditorView::toast(const QObject *caller, const QPixmap &icon,
                       const QString &message) {
    PluginSystem::instance().toast(caller, icon, message);
}

void EditorView::logTrace(const QObject *caller, const QString &message) {
    PluginSystem::instance().logTrace(caller, message);
}

void EditorView::logDebug(const QObject *caller, const QString &message) {
    PluginSystem::instance().logDebug(caller, message);
}

HexPosition EditorView::selectionEnd(const QObject *caller, qsizetype index) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return {};
        }
    }

    HexPosition pos;
    auto cursor = m_hex->cursor();
    if (index >= 0 && index < cursor->selectionCount()) {
        auto qpos = cursor->selectionEnd(index);
        pos.line = qpos.line;
        pos.column = qpos.column;
        pos.lineWidth = qpos.lineWidth;
        pos.nibbleindex = qpos.nibbleindex;
    }
    return pos;
}

HexPosition EditorView::selectionStart(const QObject *caller, qsizetype index) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return {};
        }
    }

    HexPosition pos;
    auto cursor = m_hex->cursor();
    if (index >= 0 && index < cursor->selectionCount()) {
        auto qpos = cursor->selectionStart(index);
        pos.line = qpos.line;
        pos.column = qpos.column;
        pos.lineWidth = qpos.lineWidth;
        pos.nibbleindex = qpos.nibbleindex;
    }
    return pos;
}

HexPosition EditorView::currentPos(const QObject *caller) {
    auto &plgsys = PluginSystem::instance();
    if (caller != &plgsys) {
        if (checkErrAndReport(caller, __func__)) {
            return {};
        }
    }

    HexPosition pos;
    auto cursor = m_hex->cursor();
    pos.line = cursor->currentLine();
    pos.column = cursor->currentColumn();
    pos.lineWidth = m_hex->document()->hexLineWidth();
    pos.nibbleindex = cursor->currentNibble();
    return pos;
}

void EditorView::logWarn(const QObject *caller, const QString &message) {
    PluginSystem::instance().logWarn(caller, message);
}

void EditorView::logError(const QObject *caller, const QString &message) {
    PluginSystem::instance().logError(caller, message);
}

void EditorView::logInfo(const QObject *caller, const QString &message) {
    PluginSystem::instance().logInfo(caller, message);
}

bool EditorView::raiseDockWidget(const QObject *caller, QWidget *w) {
    return PluginSystem::instance().raiseDockWidget(caller, w);
}

void EditorView::msgAboutQt(const QObject *caller, QWidget *parent,
                            const QString &title) {
    return PluginSystem::instance().msgAboutQt(caller, parent, title);
}

QMessageBox::StandardButton
EditorView::msgInformation(const QObject *caller, QWidget *parent,
                           const QString &title, const QString &text,
                           QMessageBox::StandardButtons buttons,
                           QMessageBox::StandardButton defaultButton) {
    return PluginSystem::instance().msgInformation(caller, parent, title, text,
                                                   buttons, defaultButton);
}

QMessageBox::StandardButton
EditorView::msgQuestion(const QObject *caller, QWidget *parent,
                        const QString &title, const QString &text,
                        QMessageBox::StandardButtons buttons,
                        QMessageBox::StandardButton defaultButton) {
    return PluginSystem::instance().msgQuestion(caller, parent, title, text,
                                                buttons, defaultButton);
}

QMessageBox::StandardButton
EditorView::msgWarning(const QObject *caller, QWidget *parent,
                       const QString &title, const QString &text,
                       QMessageBox::StandardButtons buttons,
                       QMessageBox::StandardButton defaultButton) {
    return PluginSystem::instance().msgWarning(caller, parent, title, text,
                                               buttons, defaultButton);
}

QMessageBox::StandardButton
EditorView::msgCritical(const QObject *caller, QWidget *parent,
                        const QString &title, const QString &text,
                        QMessageBox::StandardButtons buttons,
                        QMessageBox::StandardButton defaultButton) {
    return PluginSystem::instance().msgCritical(caller, parent, title, text,
                                                buttons, defaultButton);
}

void EditorView::msgAbout(const QObject *caller, QWidget *parent,
                          const QString &title, const QString &text) {
    return PluginSystem::instance().msgAbout(caller, parent, title, text);
}

QMessageBox::StandardButton
EditorView::msgbox(const QObject *caller, QWidget *parent,
                   QMessageBox::Icon icon, const QString &title,
                   const QString &text, QMessageBox::StandardButtons buttons,
                   QMessageBox::StandardButton defaultButton) {
    return PluginSystem::instance().msgbox(caller, parent, icon, title, text,
                                           buttons, defaultButton);
}

QString EditorView::dlgGetText(const QObject *caller, QWidget *parent,
                               const QString &title, const QString &label,
                               QLineEdit::EchoMode echo, const QString &text,
                               bool *ok,
                               Qt::InputMethodHints inputMethodHints) {
    return PluginSystem::instance().dlgGetText(
        caller, parent, title, label, echo, text, ok, inputMethodHints);
}

QString EditorView::dlgGetMultiLineText(const QObject *caller, QWidget *parent,
                                        const QString &title,
                                        const QString &label,
                                        const QString &text, bool *ok,
                                        Qt::InputMethodHints inputMethodHints) {
    return PluginSystem::instance().dlgGetMultiLineText(
        caller, parent, title, label, text, ok, inputMethodHints);
}

QString EditorView::dlgGetItem(const QObject *caller, QWidget *parent,
                               const QString &title, const QString &label,
                               const QStringList &items, int current,
                               bool editable, bool *ok,
                               Qt::InputMethodHints inputMethodHints) {
    return PluginSystem::instance().dlgGetItem(caller, parent, title, label,
                                               items, current, editable, ok,
                                               inputMethodHints);
}

int EditorView::dlgGetInt(const QObject *caller, QWidget *parent,
                          const QString &title, const QString &label, int value,
                          int minValue, int maxValue, int step, bool *ok) {
    return PluginSystem::instance().dlgGetInt(
        caller, parent, title, label, value, minValue, maxValue, step, ok);
}

double EditorView::dlgGetDouble(const QObject *caller, QWidget *parent,
                                const QString &title, const QString &label,
                                double value, double minValue, double maxValue,
                                int decimals, bool *ok, double step) {
    return PluginSystem::instance().dlgGetDouble(caller, parent, title, label,
                                                 value, minValue, maxValue,
                                                 decimals, ok, step);
}

QString EditorView::dlgGetExistingDirectory(const QObject *caller,
                                            QWidget *parent,
                                            const QString &caption,
                                            const QString &dir,
                                            QFileDialog::Options options) {
    return PluginSystem::instance().dlgGetExistingDirectory(
        caller, parent, caption, dir, options);
}

QString EditorView::dlgGetOpenFileName(const QObject *caller, QWidget *parent,
                                       const QString &caption,
                                       const QString &dir,
                                       const QString &filter,
                                       QString *selectedFilter,
                                       QFileDialog::Options options) {
    return PluginSystem::instance().dlgGetOpenFileName(
        caller, parent, caption, dir, filter, selectedFilter, options);
}

QStringList
EditorView::dlgGetOpenFileNames(const QObject *caller, QWidget *parent,
                                const QString &caption, const QString &dir,
                                const QString &filter, QString *selectedFilter,
                                QFileDialog::Options options) {
    return PluginSystem::instance().dlgGetOpenFileNames(
        caller, parent, caption, dir, filter, selectedFilter, options);
}

QString EditorView::dlgGetSaveFileName(const QObject *caller, QWidget *parent,
                                       const QString &caption,
                                       const QString &dir,
                                       const QString &filter,
                                       QString *selectedFilter,
                                       QFileDialog::Options options) {
    return PluginSystem::instance().dlgGetSaveFileName(
        caller, parent, caption, dir, filter, selectedFilter, options);
}

QColor EditorView::dlgGetColor(const QObject *caller, const QString &caption,
                               QWidget *parent) {
    return PluginSystem::instance().dlgGetColor(caller, caption, parent);
}

AppTheme EditorView::currentAppTheme(const QObject *caller) {
    return PluginSystem::instance().currentAppTheme(caller);
}

EditorView *EditorView::cloneParent() const { return m_cloneParent; }

EditorView *EditorView::clone() {
    if (isCloneFile()) {
        return this->cloneParent()->clone();
    }

    auto cloneIndex = findAvailCloneIndex();
    if (cloneIndex < 0) {
        return nullptr;
    }

    auto ev = new EditorView(this->parentWidget());
    connect(ev, &EditorView::destroyed, this, [this, ev] {
        this->m_cloneChildren[this->m_cloneChildren.indexOf(ev)] = nullptr;
    });

    connect(ev, &EditorView::sigOnCutFile, this, &EditorView::sigOnCutFile);
    connect(ev, &EditorView::sigOnCutHex, this, &EditorView::sigOnCutHex);
    connect(ev, &EditorView::sigOnCopyFile, this, &EditorView::sigOnCopyFile);
    connect(ev, &EditorView::sigOnCopyHex, this, &EditorView::sigOnCopyHex);
    connect(ev, &EditorView::sigOnPasteFile, this, &EditorView::sigOnPasteFile);
    connect(ev, &EditorView::sigOnPasteHex, this, &EditorView::sigOnPasteHex);
    connect(ev, &EditorView::sigOnDelete, this, &EditorView::sigOnDelete);
    connect(ev, &EditorView::sigOnFindFile, this, &EditorView::sigOnFindFile);
    connect(ev, &EditorView::sigOnGoToLine, this, &EditorView::sigOnGoToLine);
    connect(ev, &EditorView::sigOnFill, this, &EditorView::sigOnFill);
    connect(ev, &EditorView::sigOnMetadata, this, &EditorView::sigOnMetadata);
    connect(ev, &EditorView::sigOnBookMark, this, &EditorView::sigOnBookMark);
    connect(ev, &EditorView::sigOnEncoding, this, &EditorView::sigOnEncoding);
    connect(ev, &EditorView::sigOnCheckSum, this, &EditorView::sigOnCheckSum);

    auto doc = m_hex->document();

    ev->m_cloneParent = this;
    ev->m_hex->setDocument(doc, ev->m_hex->cursor());

    ev->setWindowTitle(this->windowTitle() + QStringLiteral(" : ") +
                       QString::number(cloneIndex + 1));

    if (!m_workSpaceName.isEmpty()) {
        auto tab = ev->tabWidget();
        tab->setStyleSheet(
            QStringLiteral("QLabel {text-decoration: underline;}"));
    }

    ev->m_docType = DocumentType::Cloned;
    ev->m_iconCaches.insert(ev->m_hexContainer,
                            this->m_iconCaches.value(this->m_hexContainer));
    for (auto p = m_others.constKeyValueBegin();
         p != m_others.constKeyValueEnd(); ++p) {
        auto cw = p->second->clone();
        if (cw) {
            ev->registerView(p->first, cw, this->m_iconOrigin.value(p->second));
        }
    }
    ev->updateIcon();
    this->m_cloneChildren[cloneIndex] = ev;
    return ev;
}

void EditorView::scrollHexView(const QPoint &p) {
    m_hex->horizontalScrollBar()->setValue(p.x());
    m_hex->verticalScrollBar()->setValue(p.y());
}

QPoint EditorView::scrollHexViewValue() const {
    return {m_hex->horizontalScrollBar()->value(),
            m_hex->verticalScrollBar()->value()};
}

void EditorView::setCursorPos(const QPair<qsizetype, qsizetype> &p) {
    auto [line, col] = p;
    auto render = m_hex->renderer();
    if (line < 0 || col < 0 || line > render->documentLastLine()) {
        return;
    }
    if (line == render->documentLastLine()) {
        if (col > render->documentLastColumn()) {
            return;
        }
    } else {
        if (col >= render->hexLineWidth()) {
            return;
        }
    }
    m_hex->cursor()->moveTo(line, col, 1, true);
}

QPair<qsizetype, qsizetype> EditorView::cursorPosValue() const {
    auto pos = m_hex->cursor()->position();
    return {pos.line, pos.column};
}

bool EditorView::isNewFile() const {
    Q_ASSERT(m_docType != DocumentType::InValid);
    if (isCloneFile()) {
        return this->cloneParent()->isNewFile();
    }
    return m_isNewFile;
}

bool EditorView::isCloneFile() const {
    return m_docType == EditorView::DocumentType::Cloned;
}

bool EditorView::isExtensionFile() const {
    if (isCloneFile()) {
        return this->cloneParent()->isExtensionFile();
    }
    return m_docType == EditorView::DocumentType::Extension;
}

bool EditorView::isCommonFile() const {
    if (isCloneFile()) {
        return this->cloneParent()->isCommonFile();
    }
    return m_docType == EditorView::DocumentType::File;
}

int EditorView::cloneIndex() const {
    if (isCloneFile()) {
        return m_cloneParent->m_cloneChildren.indexOf(this);
    }
    return -1;
}

bool EditorView::isDocumentOpen() const {
    return m_docType != DocumentType::InValid && (!isClosed() || dockManager());
}

bool EditorView::isSaved() const {
    if (isCloneFile()) {
        return this->cloneParent()->isSaved();
    }
    return m_hex->isSaved() && !m_hex->document()->isMetaDataUnsaved() &&
           !checkHasUnsavedState();
}

FindResultModel::FindData &EditorView::findResult() { return m_findData; }

QMap<CryptographicHash::Algorithm, QString> &EditorView::checkSumResult() {
    return m_checkSumData;
}

void EditorView::setFontSize(qreal size) { m_hex->setFontSize(size); }

bool EditorView::isWorkSpace() const {
    Q_ASSERT(m_docType != DocumentType::InValid);
    if (isCloneFile()) {
        return this->cloneParent()->isWorkSpace();
    }
    return !m_workSpaceName.isEmpty();
}

QUrl EditorView::fileNameUrl() const {
    Q_ASSERT(m_docType != DocumentType::InValid);
    if (isCloneFile()) {
        return this->cloneParent()->fileNameUrl();
    }
    return m_fileName;
}

QUrl EditorView::openedFileUrl() const {
    const auto *view = isCloneFile() ? cloneParent() : this;
    return view->isWorkSpace() ? WingHex::workspaceUrl(view->workSpaceName())
                               : view->fileNameUrl();
}

QStringConverter::Encoding EditorView::stringEncoding() const {
    return m_hex->renderer()->stringEncoding();
}

void EditorView::setStringEncoding(QStringConverter::Encoding enc) {
    m_hex->renderer()->setStringEncoding(enc);
}

int EditorView::hexLineWidth() const {
    return m_hex->document()->hexLineWidth();
}

void EditorView::setHexLineWidth(int v) {
    const auto &hexline = Utilities::hexLineValues();
    if (std::find(hexline.begin(), hexline.end(), v) == hexline.end()) {
        v = 16;
    }
    m_hex->document()->setHexLineWidth(v);
}

bool EditorView::eventFilter(QObject *watched, QEvent *event) {
    auto type = event->type();
    if (type == QEvent::Wheel) {
        if (watched == this->tabWidget()) {
            auto e = static_cast<QWheelEvent *>(event);
            if (e->modifiers() == Qt::ControlModifier) {
                auto delta = e->angleDelta();
                if (delta.x() == 0) {
                    auto y = delta.y();
                    if (y != 0) {
                        switchViewStackLoop(y < 0);
                        return true;
                    }
                }
            }
        }
    }
    return ads::CDockWidget::eventFilter(watched, event);
}

QStringList EditorView::pluginDataNames() const { return m_pluginData.keys(); }

void EditorView::cleanUpPluginData() {
    QMap<QString, QByteArray> pluginData;
    for (auto p = m_others.keyBegin(); p != m_others.keyEnd(); ++p) {
        auto n = *p;
        auto d = m_pluginData.value(n);
        if (!d.isEmpty()) {
            pluginData.insert(n, d);
        }
    }
    m_pluginData = pluginData;
    m_cleanUpedPluginData = true;
    updateDocSavedFlag(false);
}

bool EditorView::needCleanUpPluginData() {
    if (!isWorkSpace()) {
        return false;
    }
    for (auto p = m_pluginData.keyBegin(); p != m_pluginData.keyEnd(); ++p) {
        auto r = m_others.contains(*p);
        if (!r) {
            return true;
        }
    }
    return false;
}

const QList<EditorView *> &EditorView::instances() { return m_instances; }

bool EditorView::isAllClosed() {
    return m_instances.isEmpty() ||
           std::all_of(
               m_instances.begin(), m_instances.end(),
               [](EditorView *editor) -> bool { return editor->isClosed(); });
}

EditorView::ScrollDataPoints &EditorView::scrollPoints() {
    return m_scrollPoints;
}

const CryptoAlgorithms &EditorView::checkSumVisible() const {
    return m_checkSumVisible;
}

void EditorView::resetCheckSumVisible() {
    m_checkSumVisible.assign(CryptoAlgorithms::PreallocatedSize, true);
}

QString EditorView::workSpaceName() const { return m_workSpaceName; }

EditorViewContext *EditorView::editorContext() const { return m_context; }

bool EditorView::isNewFileUrl(const QUrl &url) {
    if (!url.isLocalFile()) {
        return false;
    }
    return newFileAuthority().compare(url.authority(), Qt::CaseInsensitive) ==
           0;
}

QString EditorView::newFileAuthority() { return QStringLiteral("WingNew"); }

QString EditorView::infoFileName() const {
    QString fileName;
    auto fName = this->fileNameUrl();
    if (isNewFile()) {
        fileName = fName.fileName();
    } else if (isExtensionFile()) {
        fileName = fName.authority() + fName.path();
    } else {
        fileName = fName.fileName();
    }
    return fileName;
}

QString EditorView::infoTooltip() const {
    RecentFileManager::RecentInfo info;
    info.isWorkSpace = isWorkSpace();
    info.url =
        info.isWorkSpace ? QUrl::fromLocalFile(workSpaceName()) : fileNameUrl();
    return RecentHistory::getDisplayTooltip(info, false);
}

QString EditorView::infoPath() const {
    if (isNewFile()) {
        return infoFileName();
    }
    if (isWorkSpace()) {
        return workSpaceName();
    }
    const auto url = fileNameUrl();
    return url.isLocalFile() ? url.toLocalFile() : url.toDisplayString();
}

void EditorView::focusInEvent(QFocusEvent *event) {
    auto cur = m_stack->currentWidget();
    if (cur) {
        if (cur == m_hexContainer) {
            m_hex->setFocus(event->reason());
        } else {
            cur->setFocus(event->reason());
        }
    }
    ads::CDockWidget::focusInEvent(event);
}
