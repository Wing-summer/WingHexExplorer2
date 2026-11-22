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

#ifndef PLUGINSETTINGDIALOG_H
#define PLUGINSETTINGDIALOG_H

#include <QListWidget>
#include <QPushButton>
#include <QTextBrowser>
#include <QWidget>

#include "WingPlugin/settingpage.h"

#include "class/plugin/pluginsystem.h"
#include "class/util/changedstringlist.h"
#include "luau/plugin/scriptpluginpackage.h"

namespace Ui {
class PluginSettingDialog;
}

class PluginSettingDialog : public WingHex::SettingPage {
    Q_OBJECT

public:
    explicit PluginSettingDialog(QWidget *parent = nullptr);
    virtual ~PluginSettingDialog() override;

private:
    Ui::PluginSettingDialog *ui;
    QListWidgetItem *m_sysCertItem = nullptr;

    QList<QList<int>> m_host;
    QList<QList<int>> m_dep;
    ChangedStringList m_devChanged;
    ChangedStringList m_plgChanged;

private:
    void reload();

    // SettingPage interface
public:
    virtual QIcon categoryIcon() const override;
    virtual QString name() const override;
    virtual QString id() const override;

    virtual bool containUnsavedChanges() const override;
    virtual void highlightUnsavedChange() override;
    virtual void discard() override;
    virtual void restore() override;

private:
    void populatePluginLists(PluginSystem &pluginSystem);
    void showCertificate(const QListWidgetItem *item);
    void updateSaveTabTitle(QObject *sender);
    void createPluginStandardMenu(QListWidget *widget);
    void updateDevelopmentPlugin();
    const ScriptPluginPackage *bundleFor(const QListWidget *list) const;
    void appendPluginOrigin(QListWidget *list, QTextBrowser *details);

    void resetChangedList();
    void resetUIChanged();

    void loadPluginInfo(const QListWidgetItem &item, QTextBrowser *details);
    void showPluginDetails(const QListWidgetItem *item, QListWidget *list,
                           QTextBrowser *details);
    void highlightDependencies(const QListWidgetItem *item, bool highlighted);
    static void recordCheckChange(const QListWidgetItem &item,
                                  ChangedStringList &changes,
                                  QPushButton &saveButton);
    void onPluginCheckChanged(QListWidgetItem *item);
    void onDeviceCheckChanged(QListWidgetItem *item);
    void onPluginSelectionChanged(QListWidgetItem *current,
                                  QListWidgetItem *previous);
    void onDeviceSelectionChanged(QListWidgetItem *current);
    void savePlugins();
    void saveDevices();

private:
    QString getWrappedText(const QString &content);
    void appendWrappedText(QTextBrowser *t, const QString &header,
                           const QString &content);

private slots:
    void onAnchorClicked(const QUrl &url);
};

#endif // PLUGINSETTINGDIALOG_H
