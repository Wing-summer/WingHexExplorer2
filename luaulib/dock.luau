--!strict
-- Copyright (C) 2026 WingSummer
-- SPDX-License-Identifier: BSD-3-Clause
local api = require("./dock_api")
local Area = require("@b/qt").Qt.DockWidgetArea

export type Widget = api.Widget
export type DockWidget = api.DockWidget
export type Areas = api.Areas

local Dock = {
    Area = table.freeze({
        None = Area.NoDockWidgetArea,
        Left = Area.LeftDockWidgetArea,
        Right = Area.RightDockWidgetArea,
        Top = Area.TopDockWidgetArea,
        Bottom = Area.BottomDockWidgetArea,
    }),
}

function Dock.create_dock_widget(id: Text, name_or_widget: Text | Widget, widget_or_area: (Widget | number)?, area: number?): DockWidget
    if widget_or_area and type(widget_or_area) ~= "number" then
        return { id = tostring(id), name = tostring(name_or_widget), widget = widget_or_area, area = area or Dock.Area.None }
    end
    assert(type(name_or_widget) ~= "string", "A Dock widget is required")
    return { id = tostring(id), name = "", widget = name_or_widget :: Widget, area = widget_or_area or Dock.Area.None }
end

return table.freeze(Dock) :: api.Module
