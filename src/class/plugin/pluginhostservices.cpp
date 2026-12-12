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

#include <algorithm>
#include <utility>

PluginHostServices::PluginHostServices(bool uiAvailable)
    : m_uiAvailable(uiAvailable) {}

bool PluginHostServices::uiAvailable() const { return m_uiAvailable; }

bool PluginHostServices::subscribe(
    WingHex::IWingPlugin::RegisteredEvents mask) {
    auto unknown = mask;
    for (const auto event : SupportedEvents) {
        unknown.setFlag(event, false);
    }
    if (unknown) {
        return false;
    }
    events |= mask;
    return true;
}

bool PluginHostServices::addRibbonToolBox(
    const WingHex::WingRibbonToolBoxInfo &toolBox) {
    if (!m_uiAvailable || toolBox.toolboxs.isEmpty()) {
        return false;
    }
    auto item = toolBox;
    item.catagory = item.catagory.trimmed();
    if (item.catagory.isEmpty()) {
        return false;
    }
    item.displayName = item.displayName.trimmed();
    if (item.displayName.isEmpty()) {
        item.displayName = item.catagory;
    }
    for (auto &group : item.toolboxs) {
        group.name = group.name.trimmed();
        if (group.name.isEmpty() || group.tools.isEmpty() ||
            group.tools.contains(nullptr)) {
            return false;
        }
    }
    ribbonTools.append(std::move(item));
    return true;
}

bool PluginHostServices::addDockWidget(
    const WingHex::WingDockWidgetInfo &dock) {
    if (!m_uiAvailable || !dock.widget) {
        return false;
    }
    switch (dock.area) {
    case Qt::NoDockWidgetArea:
    case Qt::LeftDockWidgetArea:
    case Qt::RightDockWidgetArea:
    case Qt::TopDockWidgetArea:
    case Qt::BottomDockWidgetArea:
    case Qt::DockWidgetArea_Mask:
        break;
    default:
        return false;
    }
    auto item = dock;
    item.widgetName = item.widgetName.trimmed();
    const auto &id = item.widgetName;
    if (id.isEmpty() || !std::all_of(id.cbegin(), id.cend(), [](QChar ch) {
            return ch.isLetterOrNumber();
        })) {
        return false;
    }
    for (const auto &existing : std::as_const(dockWidgets)) {
        if (existing.widgetName == id || existing.widget == item.widget) {
            return false;
        }
    }
    item.displayName = item.displayName.trimmed();
    if (item.displayName.isEmpty()) {
        item.displayName = id;
    }
    dockWidgets.append(std::move(item));
    return true;
}

bool PluginHostServices::setHexContextMenu(QMenu *menu) {
    if (!m_uiAvailable || !menu || hexContextMenu) {
        return false;
    }
    hexContextMenu = menu;
    return true;
}

bool PluginHostServices::addSettingPage(WingHex::SettingPage *page) {
    if (!m_uiAvailable || !page || settingPages.contains(page) ||
        page->name().trimmed().isEmpty()) {
        return false;
    }
    settingPages.append(page);
    return true;
}

bool PluginHostServices::addNumberTableItem(
    const QString &displayName, const NumberTableFormatter &formatter) {
    if (!m_uiAvailable || !formatter) {
        return false;
    }
    const auto name = displayName.trimmed();
    if (name.isEmpty()) {
        return false;
    }
    numberTableItems.append({name, formatter});
    return true;
}

bool PluginHostServices::addEditorViewWidget(
    const QSharedPointer<WingHex::WingEditorViewWidget::Creator> &creator) {
    if (!m_uiAvailable || !creator) {
        return false;
    }
    const auto id = creator->id().trimmed();
    if (id.isEmpty() ||
        std::any_of(editorViewWidgets.cbegin(), editorViewWidgets.cend(),
                    [&id](const auto &entry) { return entry.id == id; })) {
        return false;
    }
    editorViewWidgets.append({id, creator->name().trimmed(), creator});
    return true;
}
