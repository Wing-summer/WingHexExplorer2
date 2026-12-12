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

#ifndef SCRIPTPROJECTWIDGETS_H
#define SCRIPTPROJECTWIDGETS_H

#include <memory>

#include <QEvent>
#include <QHash>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QTextBrowser>

#include "framelessdialogbase.h"
#include "luau/scriptbuild.h"

class BundleTextBrowser final : public QTextBrowser {
    Q_OBJECT

public:
    explicit BundleTextBrowser(QWidget *parent);

protected:
    virtual QVariant loadResource(int, const QUrl &) override;
};

namespace Ui {
class ProjectDialog;
}

class ProjectDialog final : public FramelessDialogBase {
    Q_OBJECT

public:
    explicit ProjectDialog(const ScriptProject &project, QWidget *parent);

    virtual ~ProjectDialog() override;

    virtual void accept() override;

    ScriptProject project() const;

protected:
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    std::unique_ptr<Ui::ProjectDialog> ui;

    void connectResourceField(QLineEdit *edit, QPushButton *browse,
                              const QString &filter);
    void setupEntryField(QLineEdit *edit, QPushButton *browse);
    void setupCertificateField();
    void setupDependencies();
    void updateDependenciesTab();
    void updateRemoveDependency();
    void addDependency();
    void removeDependency();
    void appendDependency(const QString &id, const QString &version);
    bool updateDependencyValidation();
    void saveDependencies();
    void setupPathList(QListWidget *list, QPushButton *add, QPushButton *remove,
                       const QStringList &values, bool directories);

    void addPaths(QListWidget *list, bool directories);
    void addPathItem(QListWidget *list, const QString &relative,
                     bool directory);

    QString projectPath(const QString &path);

    static QStringList paths(const QListWidget *list);

private:
    ScriptProject m_project;
    QHash<QString, QLineEdit *> m_fields;
};

#endif // SCRIPTPROJECTWIDGETS_H
