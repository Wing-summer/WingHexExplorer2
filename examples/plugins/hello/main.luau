-- SPDX-License-Identifier: AGPL-3.0-only
--!strict
local plugin = require("@b/plugin")
local hostservice = require("@s/hostservice")
local ribbon = require("@s/ribbon")
local host = require("@b/winghex")
local Inspector = assert(plugin.Plugin):extend()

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

function Inspector:on_register_host_service(): plugin.HostServices
    local button = ribbon.create_tool_button("Inspect bytes", nil,
        ribbon.create_button_options(inspector_icon()))
    button:connect("clicked", function()
        local result = summarize("A\0B")
        button:set_text(string.format("%d bytes, %d NUL", result.length, result.zeros))
    end)
    local services = hostservice.create()
    hostservice.add_ribbon_toolbox(services,
        ribbon.create_ribbon_toolbox("LuauByteInspector", "Byte inspector",
            ribbon.create_toolbox("Sample", button)))
    return services
end

plugin.service.export({byte_summary = function(_, bytes: string)
    return summarize(bytes)
end})

return Inspector:new()
