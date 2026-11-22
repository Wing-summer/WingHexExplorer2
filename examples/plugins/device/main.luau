-- SPDX-License-Identifier: AGPL-3.0-only
local plugin = require("@b/plugin")
local host = require("@b/winghex")
local Tail = assert(plugin.DevicePlugin):extend()
local io = assert(plugin.io)
function Tail:plugin_name() return "Luau Tail Window" end
function Tail:plugin_comment() return "Read-only view of the final 4096 file bytes" end
function Tail:plugin_icon() return host.standard_icon(host.StandardIcon.Device) end
function Tail:supported_file_icon() return self:plugin_icon() end
function Tail:supported_file_ext_display_name() return "File tail (Luau, read-only)" end
function Tail:on_open_file_begin() return "" end -- Use the host file dialog.
function Tail:on_open_file(path)
    local backend = io.open_file(path, 1) -- QIODevice::ReadOnly
    local size = int64(backend:size())
    local window = int64(4096)
    local length = if size < window then size else window
    local start = size - length
    if not backend:seek(start) then backend:close(); return nil end
    local object = { writable = false, sequential = false, keep_size = true }
    function object:read(count)
        local remaining = length - (int64(backend:pos()) - start)
        local requested = int64(count)
        return backend:read(if requested < remaining then requested else remaining)
    end
    function object:size() return length end
    function object:seek(position)
        local offset = int64(position)
        return offset >= int64(0) and offset <= length and backend:seek(start + offset)
    end
    function object:close() backend:close(); return true end
    return object
end
function Tail:on_close_file() return true end
return Tail:new()
