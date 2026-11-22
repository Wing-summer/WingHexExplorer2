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

#ifndef SCRIPTPROJECTVIEW_H
#define SCRIPTPROJECTVIEW_H

#include <QContextMenuEvent>
#include <QFileSystemWatcher>
#include <QFutureWatcher>
#include <QSet>
#include <QTimer>
#include <QTreeView>

#include "class/util/requestgeneration.h"
#include "luau/scriptbuild.h"
#include "model/scriptfilesystemmodel.h"
#include "scriptprojectfilter.h"

class ScriptProjectView final : public QTreeView {
    Q_OBJECT
public:
    explicit ScriptProjectView(QWidget *parent = nullptr);

    void openProject(const ScriptProject &project);
    void closeProject();
    void reloadProject();
    void scheduleRefresh();

public:
    inline const ScriptProject &project() const { return m_project; }

    QString rootPath() const;
    QString entryPath() const;
    bool isResource(const QString &path) const;
    bool canOpenFile(const QString &path) const;

signals:
    void sigOnProjectStateChanged();
    void sigOnProjectConfigurationChanged(const QString &root);
    void sigOnFileOpenRequested(const QString &path);

protected:
    virtual void contextMenuEvent(QContextMenuEvent *event) override;

private:
    void copyPath(const QString &path);
    void requestFileOpen(const QModelIndex &index);
    void refreshProject();
    void finishAnalysis();
    void onFileChanged(const QString &path);
    void onDirectoryChanged();
    void clearWatchedPaths();
    void updateWatchedPaths(const QSet<QString> &inventory);

private:
    ScriptFileSystemModel *m_model = nullptr;
    ScriptProjectFilter *m_filter = nullptr;
    ScriptProject m_project;
    RequestGeneration m_requests;
    RequestGeneration::Id m_analysisRequest = 0;
    QFutureWatcher<ScriptProjectFiles> m_analysis;
    QFileSystemWatcher m_watcher;
    QTimer m_refreshTimer;
};
#endif // SCRIPTPROJECTVIEW_H
