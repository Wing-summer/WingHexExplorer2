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

#include "scriptprojectview.h"

#include <utility>

#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QHeaderView>
#include <QMenu>
#include <QUrl>
#include <QtConcurrent>

#include "class/file/fileutilities.h"
#include "class/file/showinshell.h"
#include "class/settings/thememanager.h"
#include "control/toast.h"
#include "luau/runtime/scriptfile.h"
#include "model/scriptfilesystemmodel.h"
#include "scripteditor.h"
#include "utilities.h"

ScriptProjectView::ScriptProjectView(QWidget *parent) : QTreeView(parent) {
    m_model = new ScriptFileSystemModel(this);
    m_model->setFilter(m_model->filter() | QDir::Hidden);
    m_filter = new ScriptProjectFilter(m_model, this);
    setModel(m_filter);
    setTextElideMode(Qt::ElideMiddle);
    setHeaderHidden(false);
    auto header = this->header();
    header->setStretchLastSection(false);
    header->setSectionResizeMode(ScriptFileSystemModel::Name,
                                 QHeaderView::Stretch);
    header->setSectionResizeMode(ScriptFileSystemModel::BuildStatus,
                                 QHeaderView::ResizeToContents);
    setAccessibleName(tr("Project files"));
    m_refreshTimer.setSingleShot(true);
    m_refreshTimer.setInterval(300);
    connect(&m_refreshTimer, &QTimer::timeout, this,
            &ScriptProjectView::refreshProject);
    connect(&m_analysis, &QFutureWatcher<ScriptProjectFiles>::finished, this,
            &ScriptProjectView::finishAnalysis);
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this,
            &ScriptProjectView::onFileChanged);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this,
            &ScriptProjectView::onDirectoryChanged);
    connect(this, &QTreeView::doubleClicked, this,
            &ScriptProjectView::requestFileOpen);
    connect(&ThemeManager::instance(), &ThemeManager::sigOnThemeChanged,
            viewport(), QOverload<>::of(&QWidget::update));
}

void ScriptProjectView::openProject(const ScriptProject &project) {
    m_requests.advance();
    clearWatchedPaths();
    m_project = project;
    setToolTip({});
    const auto root = m_model->setRootPath(m_project.root);
    m_model->setEntryPath(entryPath());
    m_filter->setInventory(m_project.root);
    setRootIndex(m_filter->mapFromSource(root));
    refreshProject();
    Q_EMIT sigOnProjectStateChanged();
}

void ScriptProjectView::closeProject() {
    m_requests.advance();
    m_refreshTimer.stop();
    clearWatchedPaths();
    m_project = {};
    setToolTip({});
    m_model->setEntryPath({});
    m_filter->setInventory({});
    m_model->setRootPath({});
    Q_EMIT sigOnProjectStateChanged();
}

QString ScriptProjectView::rootPath() const { return m_project.root; }

QString ScriptProjectView::entryPath() const {
    return m_project.root.isEmpty()
               ? QString()
               : FileUtilities::filePath(m_project.root, m_project.entry);
}

bool ScriptProjectView::isResource(const QString &path) const {
    if (m_project.resources.isEmpty() ||
        !FileUtilities::containsPath(m_project.root, path)) {
        return false;
    }
    const auto &root = m_project.root;
    for (const auto &relative : m_project.resources) {
        if (FileUtilities::containsPath(FileUtilities::filePath(root, relative),
                                        path)) {
            return true;
        }
    }
    return false;
}

bool ScriptProjectView::canOpenFile(const QString &path) const {
    return ScriptFiles::isEditableSource(path) ||
           ScriptFiles::kind(path) == ScriptFiles::Kind::Configuration ||
           (isResource(path) && Utilities::isTextFile(QFileInfo(path)) &&
            !ScriptFiles::isBundle(path) && !ScriptFiles::isProject(path) &&
            scriptChunkFormat(path) != ScriptChunkFormat::Bytecode);
}

void ScriptProjectView::requestFileOpen(const QModelIndex &index) {
    const auto source = m_filter->mapToSource(index);
    if (!source.isValid() || m_model->isDir(source)) {
        return;
    }
    const auto path = m_model->filePath(source);
    if (canOpenFile(path)) {
        Q_EMIT sigOnFileOpenRequested(path);
    }
}

void ScriptProjectView::contextMenuEvent(QContextMenuEvent *event) {
    const auto index = event->reason() == QContextMenuEvent::Keyboard
                           ? currentIndex()
                           : indexAt(event->pos());
    const auto source = m_filter->mapToSource(index);
    const bool hasItem = source.isValid();
    const auto path = hasItem ? m_model->filePath(source) : m_project.root;
    if (!QFileInfo::exists(path)) {
        event->ignore();
        return;
    }

    QMenu menu(this);
    auto &theme = ThemeManager::instance();
    if (hasItem && !m_model->isDir(source) && canOpenFile(path)) {
        menu.addAction(theme.standardIcon(ThemeManager::StandardIcon::OpenFile),
                       tr("Open file"), this,
                       [this, path] { Q_EMIT sigOnFileOpenRequested(path); });
    }
    menu.addAction(theme.standardIcon(ThemeManager::StandardIcon::FileManager),
                   tr("Show in file manager"), this, [this, path, hasItem] {
                       if (hasItem) {
                           ShowInShell::showInGraphicalShell(this, path, false);
                       } else {
                           QDesktopServices::openUrl(QUrl::fromLocalFile(path));
                       }
                   });
    menu.addSeparator();
    const auto copyIcon = theme.standardIcon(ThemeManager::StandardIcon::Copy);
    menu.addAction(copyIcon, tr("Copy path"), this,
                   [this, path] { copyPath(QDir::toNativeSeparators(path)); });
    if (hasItem) {
        const auto relative =
            FileUtilities::relativeFilePath(m_project.root, path);
        menu.addAction(copyIcon, tr("Copy relative path"), this,
                       [this, relative] { copyPath(relative); });
    }
    event->accept();
    menu.exec(event->globalPos());
}

void ScriptProjectView::copyPath(const QString &path) {
    QApplication::clipboard()->setText(path);
    Toast::toast(window(),
                 ThemeManager::instance().standardPixmap(
                     ThemeManager::StandardIcon::Copy),
                 tr("Copy to clipboard"));
}

void ScriptProjectView::reloadProject() {
    m_requests.advance();
    refreshProject();
}

void ScriptProjectView::refreshProject() {
    m_refreshTimer.stop();
    if (m_project.root.isEmpty()) {
        return;
    }
    const auto disk = ScriptBuild::openProject(m_project.path);
    if (disk && disk.project.metadata != m_project.metadata) {
        m_project = disk.project;
        m_model->setEntryPath(entryPath());
        Q_EMIT sigOnProjectStateChanged();
    }
    if (m_analysis.isRunning()) {
        return;
    }
    m_analysisRequest = m_requests.current();
    QMap<QString, QByteArray> sources;
    const auto &root = m_project.root;
    for (const auto *editor : ScriptEditor::instances()) {
        const auto path = editor->fileName();
        if (editor->isModified() && FileUtilities::containsPath(root, path)) {
            sources.insert(FileUtilities::relativeFilePath(root, path),
                           editor->editor()->toPlainText().toUtf8());
        }
    }
    m_analysis.setFuture(
        QtConcurrent::run(&ScriptBuild::collect, m_project, sources));
}

void ScriptProjectView::finishAnalysis() {
    if (m_project.root.isEmpty()) {
        return;
    }
    if (!m_requests.isCurrent(m_analysisRequest)) {
        if (!m_refreshTimer.isActive()) {
            refreshProject();
        }
        return;
    }
    const auto files = m_analysis.result();
    const auto diagnostic = files ? files.warnings.join('\n') : files.message;
    setToolTip(diagnostic.isEmpty() ? QString()
                                    : QStringLiteral("<p>") +
                                          diagnostic.toHtmlEscaped().replace(
                                              '\n', QStringLiteral("<br>")) +
                                          QStringLiteral("</p>"));
    const auto inventory =
        files.modules | files.resources | files.configurations;
    m_model->setProjectFiles(m_project.root, m_project, files);
    m_filter->setInventory(m_project.root, inventory);
    updateWatchedPaths(inventory);
    viewport()->update();
}

void ScriptProjectView::clearWatchedPaths() {
    const auto paths = m_watcher.files() + m_watcher.directories();
    if (!paths.isEmpty()) {
        m_watcher.removePaths(paths);
    }
}

void ScriptProjectView::updateWatchedPaths(const QSet<QString> &inventory) {
    const auto &root = m_project.root;
    QStringList watched{root, m_project.path};
    for (const auto &path : inventory) {
        const auto absolute = FileUtilities::filePath(root, path);
        watched.append(absolute);
        watched.append(FileUtilities::absoluteParentPath(absolute));
    }
    for (const auto &resource : std::as_const(m_project.resources)) {
        watched.append(FileUtilities::filePath(root, resource));
    }
    watched.removeDuplicates();
    clearWatchedPaths();
    m_watcher.addPaths(watched);
}

void ScriptProjectView::scheduleRefresh() {
    if (!m_project.root.isEmpty()) {
        m_requests.advance();
        m_refreshTimer.start();
    }
}

void ScriptProjectView::onFileChanged(const QString &path) {
    if (m_project.root.isEmpty()) {
        return;
    }
    const auto name = FileUtilities::fileName(path);
    if (name == QStringLiteral(".luaurc") ||
        name == QStringLiteral(".config.luau") || path == m_project.path) {
        Q_EMIT sigOnProjectConfigurationChanged(m_project.root);
    }
    scheduleRefresh();
}

void ScriptProjectView::onDirectoryChanged() {
    if (m_project.root.isEmpty()) {
        return;
    }
    Q_EMIT sigOnProjectConfigurationChanged(m_project.root);
    scheduleRefresh();
}
