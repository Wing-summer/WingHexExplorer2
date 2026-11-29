-- SPDX-License-Identifier: AGPL-3.0-only
--!strict
local plugin = require("@b/plugin")
local qt = require("@b/qt")
local host = require("@b/winghex")
local Inspector = assert(plugin.Plugin):extend()

type InspectorState = {
    button: typeof(qt.QToolButton.new()),
}

function Inspector:plugin_name()
    return "Luau Byte Inspector"
end

function Inspector:plugin_comment()
    return "Ribbon action and byte statistics service"
end

local function inspector_icon()
    return host.standard_icon(host.StandardIcon.Device)
end

function Inspector:plugin_icon()
    return inspector_icon()
end

local function summarize(bytes: string)
    local zeros, printable = 0, 0
    for index = 1, #bytes do
        local byte = string.byte(bytes, index)
        if byte == 0 then
            zeros += 1
        end
        if byte >= 32 and byte <= 126 then
            printable += 1
        end
    end
    return {length = #bytes, zeros = zeros, printable = printable}
end

function Inspector.init(self: InspectorState)
    self.button = qt.QToolButton.new()
    self.button:set_text("Inspect bytes")
    self.button:set_property("icon", inspector_icon())
    self.button:connect("clicked", function()
        local result = summarize("A\0B")
        self.button:set_text(string.format("%d bytes, %d NUL", result.length, result.zeros))
    end)
    return true
end

function Inspector.registered_ribbon_tools(self: InspectorState)
    return {{
        category = "LuauByteInspector",
        display_name = "Byte inspector",
        toolboxes = {{name = "Sample", tools = {self.button}}},
    }}
end

plugin.service.export({byte_summary = function(_, bytes: string)
    return summarize(bytes)
end})

return Inspector:new()
