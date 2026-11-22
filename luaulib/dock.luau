--!strict
-- Copyright (C) 2026 WingSummer
-- SPDX-License-Identifier: BSD-3-Clause
local api = require("./dock_api")

export type Widget = api.Widget
export type DockWidget = api.DockWidget
export type Areas = api.Areas

local Dock = {
    Area = table.freeze({
        None = 0,
        Left = 1,
        Right = 2,
        Top = 4,
        Bottom = 8,
    }),
}

function Dock.create_dock_widget(id: string, name_or_widget: string | Widget, widget_or_area: (Widget | number)?, area: number?): DockWidget
    if type(name_or_widget) == "string" then
        assert(widget_or_area and type(widget_or_area) ~= "number", "A Dock widget is required")
        return { id = id, name = name_or_widget, widget = widget_or_area, area = area or Dock.Area.None }
    end
    local position = if type(widget_or_area) == "number" then widget_or_area else Dock.Area.None
    return { id = id, name = "", widget = name_or_widget, area = position }
end

return table.freeze(Dock) :: api.Module
