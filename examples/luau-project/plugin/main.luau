--!strict
-- Copyright (C) 2026 WingSummer
-- SPDX-License-Identifier: BSD-3-Clause
local plugin = require("@b/plugin")
local qt = require("@b/qt")
local host = require("@b/winghex")
local ribbon = require("@s/ribbon")
local dock = require("@s/dock")
local hostservice = require("@s/hostservice")
local editorview = require("@s/editorview")
local summary = require("./lib/summary")
local inspector = require("./lib/inspector")
local tr = require("./lib/messages")
local Demo = assert(plugin.Plugin):extend()
local sample = string.char(0, 65, 122, 255)

type DemoState = {
    button: typeof(qt.QToolButton.new()),
    status: typeof(qt.QLabel.new()),
    inspector: typeof(inspector.create(sample)),
    clicks: number,
    ready: boolean,
}

function Demo:plugin_name()
    return tr("Luau Byte Summary")
end

function Demo:plugin_comment()
    return tr("Test Ribbon tools, editor integration, and byte services")
end

function Demo:plugin_icon()
    return host.standard_icon(host.StandardIcon.Plugin)
end

local function inspect_clicked(self: DemoState)
    self.clicks += 1
    self.status:set_text(tr("%d samples inspected", self.clicks))
    self.inspector.show(sample)
end

local function inspect_document(self: DemoState)
    self.inspector.show_document()
end

function Demo.init(self: DemoState)
    self.clicks = 0
    self.ready = false
    return true
end

local function create_tools(self: DemoState)
    self.status = qt.QLabel.new(tr("Inspect a sample from the Ribbon"))
    self.inspector = inspector.create(sample)
    self.button = ribbon.create_tool_button(tr("Inspect sample"), function()
        inspect_clicked(self)
    end, ribbon.create_button_options(host.StandardIcon.Plugin,
        tr("Open the byte inspector"), "Ctrl+Alt+I"))
    self.button:set_object_name("LuauSummaryInspect")
end

function Demo.unload(self: DemoState)
    if self.inspector then
        self.inspector.window:close()
    end
end

local function add_ribbon_tools(services: plugin.HostServices, self: DemoState)
    local read = ribbon.create_tool_button(tr("Inspect document"), function()
        inspect_document(self)
    end, ribbon.create_button_options(host.StandardIcon.OpenFile))
    local summary_tools = ribbon.create_toolbox(tr("Summary"), self.button)
    local document_tools = ribbon.create_toolbox(tr("Document"), read)
    hostservice.add_ribbon_toolbox(services,
        ribbon.create_ribbon_toolbox(ribbon.Category.Plugin, summary_tools))
    hostservice.add_ribbon_toolbox(services,
        ribbon.create_ribbon_toolbox("LuauProjectExample", tr("Byte summary"), document_tools))
end

function Demo:on_register_events()
    local event = hostservice.Event
    return hostservice.events(event.AppReady, event.HexEditorViewPaint)
end

function Demo.event_ready(self: DemoState)
    self.ready = true
    if plugin.settings.get("log_ready") ~= false then
        plugin.log.info(tr("Byte summary plugin is ready"))
    end
end

local function hex_context_menu(self: DemoState)
    local menu = qt.QMenu.new()
    menu:set_title(tr("Byte summary"))
    menu:add_action(tr("Inspect document")):connect("triggered", function()
        inspect_document(self)
    end)
    menu:add_action(tr("Inspect sample")):connect("triggered", function()
        inspect_clicked(self)
    end)
    return menu
end

local function setting_page(id: string, name: string, label: string, key: string, default: boolean, in_ribbon: boolean): (plugin.WingSettingDescription)
    local widget = qt.QWidget.new()
    local layout = qt.QVBoxLayout.new()
    widget:set_layout(layout)
    local option = qt.QCheckBox.new(tr(label))
    option:set_object_name(id .. "Option")
    layout:add_widget(option)
    local save = qt.QPushButton.new(tr("Save"))
    save:set_object_name(id .. "Save")
    layout:add_widget(save)
    local function stored(): (boolean)
        local value = plugin.settings.get(key)
        return if type(value) == "boolean" then value else default
    end
    local function restore(_page: plugin.WingSettingDescription)
        option:set_checked(stored())
    end
    save:connect("clicked", function()
        plugin.settings.set(key, option:is_checked())
    end)
    option:set_checked(stored())
    local page = hostservice.create_setting_page(id, tr(name), widget)
    page.icon = host.standard_icon(host.StandardIcon.Settings)
    page.show_in_ribbon = in_ribbon
    page.restore = restore
    page.discard = restore
    page.contain_unsaved_changes = function(_page: plugin.WingSettingDescription)
        return option:is_checked() ~= stored()
    end
    page.highlight_unsaved_change = function(_page: plugin.WingSettingDescription)
        option:set_focus()
    end
    return page
end

local function create_summary_view(_factory: plugin.WingViewFactory): (plugin.WingViewState)
    local widget = qt.QWidget.new()
    local layout = qt.QVBoxLayout.new()
    widget:set_layout(layout)
    local notes = qt.QLineEdit.new()
    notes:set_object_name("LuauSummaryNotes")
    notes:set_placeholder_text(tr("Notes"))
    layout:add_widget(notes)
    local description = qt.QLabel.new("")
    layout:add_widget(description)
    local saved = ustring("")
    local state = editorview.create_view_state(widget)
    state.load_state = function(_state: plugin.WingViewState, data: string | bytearray)
        saved = ustring(if type(data) == "string" then data else data:to_std_string())
        notes:set_text(saved)
    end
    state.save_state = function(_state: plugin.WingViewState)
        return notes:text():to_bytearray()
    end
    state.has_unsaved_state = function(_state: plugin.WingViewState)
        return not notes:text():equals(saved)
    end
    state.set_saved = function(_state: plugin.WingViewState)
        saved = notes:text()
    end
    state.on_work_space_notify = function(_state: plugin.WingViewState, workspace: boolean)
        notes:set_placeholder_text(tr(if workspace then "Workspace notes" else "Notes"))
    end
    state.toggled = function(_state: plugin.WingViewState, visible: boolean)
        if visible then
            description:set_text(inspector.describe(plugin.reader.read_bytes(0, 16)))
        end
    end
    return state
end

function Demo.on_register_host_service(self: DemoState): plugin.HostServices
    create_tools(self)
    local services = hostservice.create()
    add_ribbon_tools(services, self)
    hostservice.add_dock_widget(services,
        dock.create_dock_widget("LuauSummaryDock", tr("Byte summary"), self.status, dock.Area.Left))
    hostservice.set_hex_context_menu(services, hex_context_menu(self))
    hostservice.add_setting_page(services,
        setting_page("LuauSummarySettings", "Byte summary", "Show a label in the hex editor", "mark_editor", false, true))
    hostservice.add_setting_page(services,
        setting_page("LuauSummaryNotifications", "Notifications", "Log when the app is ready", "log_ready", true, false))
    hostservice.add_editor_view_widget(services,
        editorview.create_editor_view_widget("LuauSummaryView", tr("Byte summary"),
            create_summary_view, host.standard_icon(host.StandardIcon.Plugin)))
    return services
end

function Demo:on_paint_hex_editor_view(painter)
    if plugin.settings.get("mark_editor") == true then
        painter:draw_text(8, 16, tr("Byte summary"))
    end
end

plugin.service.export({
    analyze = function(_, bytes: string)
        return summary.analyze(bytes)
    end,
    click_count = function(self: DemoState)
        return self.clicks
    end,
    ready = function(self: DemoState)
        return self.ready
    end,
    read_bytes = function(_, offset: number, count: number)
        return plugin.reader.read_bytes(offset, count)
    end,
    write_bytes = function(_, offset: number, bytes: string)
        return plugin.ctl.write_bytes(offset, bytes)
    end,
    echo = function(_, value: unknown)
        return value
    end,
})

return Demo:new()
