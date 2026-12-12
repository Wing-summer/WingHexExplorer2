--!strict
-- Copyright (C) 2026 WingSummer
-- SPDX-License-Identifier: BSD-3-Clause
local api = require("./ribbon_api")
local host = require("@b/winghex")
local qt = require("@b/qt")

export type ToolButton = api.ToolButton
export type ButtonOptions = api.ButtonOptions
export type ToolBox = api.ToolBox
export type RibbonToolBox = api.RibbonToolBox
export type Categories = api.Categories

local Ribbon = {
    Category = table.freeze({
        File = "File",
        Edit = "Edit",
        View = "View",
        Script = "Script",
        Plugin = "Plugin",
        Settings = "Setting",
        About = "About",
    }),
}

function Ribbon.create_button_options(icon: (host.Icon | number)?, tooltip: Text?, shortcut: Text?): ButtonOptions
    return { icon = icon, tooltip = tooltip, shortcut = shortcut }
end

function Ribbon.create_tool_button(text: Text, on_clicked: (() -> ())?, options: ButtonOptions?): ToolButton
    local button = qt.QToolButton.new()
    button:set_text(text)
    if options then
        local icon = options.icon
        if icon ~= nil then
            local value = if type(icon) == "number" then host.standard_icon(icon) else icon
            button:set_icon(value)
        end
        if options.tooltip then
            button:set_tool_tip(options.tooltip)
        end
        if options.shortcut then
            button:set_shortcut(options.shortcut)
        end
    end
    if on_clicked then
        button:connect("clicked", on_clicked)
    end
    return button
end

function Ribbon.create_toolbox(name: Text, ...: ToolButton): ToolBox
    return { name = tostring(name), tools = { ... } }
end

function Ribbon.create_ribbon_toolbox(category: Text, name_or_first: (Text | ToolBox)?, ...: ToolBox): RibbonToolBox
    local display_name = tostring(category)
    local toolboxes = { ... }
    if type(name_or_first) == "table" then
        table.insert(toolboxes, 1, name_or_first)
    elseif name_or_first then
        display_name = tostring(name_or_first)
    end
    return { category = tostring(category), display_name = display_name, toolboxes = toolboxes }
end

return table.freeze(Ribbon) :: api.Module
