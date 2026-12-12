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

#include "pluginhostservices.h"

PluginHostServices::PluginHostServices(bool uiAvailable)
    : m_uiAvailable(uiAvailable) {}

bool PluginHostServices::uiAvailable() const { return m_uiAvailable; }

void PluginHostServices::subscribe(
    WingHex::IWingPlugin::RegisteredEvents mask) {
    events |= mask;
}

void PluginHostServices::addRibbonToolBox(
    const WingHex::WingRibbonToolBoxInfo &toolBox) {
    ribbonTools.append(toolBox);
}

void PluginHostServices::addDockWidget(
    const WingHex::WingDockWidgetInfo &dock) {
    dockWidgets.append(dock);
}

void PluginHostServices::setHexContextMenu(QMenu *menu) {
    hexContextMenu = menu;
}

void PluginHostServices::addSettingPage(WingHex::SettingPage *page) {
    settingPages.append(page);
}

void PluginHostServices::addEditorViewWidget(
    const QSharedPointer<WingHex::WingEditorViewWidget::Creator> &creator) {
    editorViewWidgets.append(creator);
}
