-- Copyright (C) 2026 WingSummer
-- SPDX-License-Identifier: BSD-3-Clause
local plugin = require("@b/plugin")
local host = require("@b/winghex")
local memory = require("./lib/memory")
local sample = require("./lib/sample")
local Demo = assert(plugin.DevicePlugin):extend()

function Demo:plugin_name()
    return "Luau Project Memory"
end

function Demo:plugin_comment()
    return "Read-only binary sample with an independent cursor per open"
end

function Demo:plugin_icon()
    return host.standard_icon(host.StandardIcon.Device)
end

function Demo:supported_file_ext_display_name()
    return "Luau example memory"
end

function Demo:supported_file_icon()
    return host.standard_icon(host.StandardIcon.Device)
end

function Demo:on_open_file_begin()
    return "LuauProjectSample.bin"
end

function Demo:on_open_file(_path)
    -- A virtual device: no external file is opened or modified.
    return memory.create(sample)
end

function Demo:on_close_file(_device)
    return true
end

return Demo:new()
