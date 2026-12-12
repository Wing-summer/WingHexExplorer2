--!strict
-- Copyright (C) 2026 WingSummer
-- SPDX-License-Identifier: BSD-3-Clause
local api = require("./hostservice_api")

local plugin = require("@b/plugin")

export type Widget = api.Widget
export type Menu = api.Menu
export type Events = api.Events
export type Services = api.Services
export type SettingPage = api.SettingPage
export type NumberTableItem = api.NumberTableItem
export type NumberTableFormatter = api.NumberTableFormatter

local HostService = {
    Event = table.freeze({
        None = 0,
        AppReady = 1,
        AppClosing = 2,
        SelectionChanged = 4,
        CursorPositionChanged = 8,
        FileOpened = 16,
        FileSaved = 32,
        FileSwitched = 64,
        FileClosed = 128,
        PluginFileOpened = 256,
        PluginFileClosed = 512,
        HexEditorViewPaint = 1024,
    }),
}

function HostService.events(...: number): number
    return bit32.bor(...)
end

function HostService.create(): Services
    return {}
end

function HostService.create_setting_page(id: Text, name: Text, widget: api.Widget): SettingPage
    return { id = tostring(id), name = tostring(name), widget = widget }
end

function HostService.create_number_table_item(display_name: Text, format: NumberTableFormatter): NumberTableItem
    return { display_name = tostring(display_name), format = format }
end

function HostService.set_hex_context_menu(services: Services, menu: api.Menu)
    services.hex_context_menu = menu
end

function HostService.add_ribbon_toolbox(services: Services, item: plugin.WingRibbonDescription)
    local items = services.ribbon_tools or {}
    table.insert(items, item)
    services.ribbon_tools = items
end

function HostService.add_dock_widget(services: Services, item: plugin.WingDockDescription)
    local items = services.dock_widgets or {}
    table.insert(items, item)
    services.dock_widgets = items
end

function HostService.add_setting_page(services: Services, item: plugin.WingSettingDescription)
    local items = services.setting_pages or {}
    table.insert(items, item)
    services.setting_pages = items
end

function HostService.add_number_table_item(services: Services, item: NumberTableItem)
    local items = services.number_table_items or {}
    table.insert(items, item)
    services.number_table_items = items
end

function HostService.add_editor_view_widget(services: Services, item: plugin.WingViewFactory)
    local items = services.editor_view_widgets or {}
    table.insert(items, item)
    services.editor_view_widgets = items
end

return table.freeze(HostService) :: api.Module
