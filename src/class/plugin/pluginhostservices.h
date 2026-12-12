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

#ifndef PLUGINHOSTSERVICES_H
#define PLUGINHOSTSERVICES_H

#include <QList>
#include <QMenu>
#include <QSharedPointer>

#include "WingPlugin/iwingplugin.h"
#include "WingPlugin/settingpage.h"
#include "WingPlugin/wingeditorviewwidget.h"
#include "WingPlugin/wingplugin_global.h"

// The host installs these contributions only after registration succeeds.
class PluginHostServices final
    : public WingHex::IWingPlugin::HostServiceRegistrar {
public:
    explicit PluginHostServices(bool uiAvailable);

    virtual bool uiAvailable() const override;
    virtual void
    subscribe(WingHex::IWingPlugin::RegisteredEvents mask) override;
    virtual void
    addRibbonToolBox(const WingHex::WingRibbonToolBoxInfo &toolBox) override;
    virtual void
    addDockWidget(const WingHex::WingDockWidgetInfo &dock) override;
    virtual void setHexContextMenu(QMenu *menu) override;
    virtual void addSettingPage(WingHex::SettingPage *page) override;
    virtual void addEditorViewWidget(
        const QSharedPointer<WingHex::WingEditorViewWidget::Creator> &creator)
        override;

public:
    WingHex::IWingPlugin::RegisteredEvents events;
    QList<WingHex::WingRibbonToolBoxInfo> ribbonTools;
    QList<WingHex::WingDockWidgetInfo> dockWidgets;
    QMenu *hexContextMenu = nullptr;
    QList<WingHex::SettingPage *> settingPages;
    QList<QSharedPointer<WingHex::WingEditorViewWidget::Creator>>
        editorViewWidgets;

private:
    const bool m_uiAvailable;
};

#endif // PLUGINHOSTSERVICES_H
