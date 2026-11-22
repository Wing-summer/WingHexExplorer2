-- Copyright (C) 2026 WingSummer
-- SPDX-License-Identifier: BSD-3-Clause
local memory = {}

-- Pure Luau: usable by an ordinary script as well as a device plugin.
function memory.create(bytes: string)
    local position = 0
    local closed = false
    local device = { writable = false, sequential = false, keep_size = true }

    function device:read(count: number)
        assert(not closed, "Device is closed")
        assert(count >= 0 and count == math.floor(count), "Invalid read length")
        local last = math.min(position + count, #bytes)
        local result = string.sub(bytes, position + 1, last)
        position = last
        return result
    end

    function device:size()
        return #bytes
    end

    function device:seek(offset: number)
        if closed or offset < 0 or offset > #bytes or offset ~= math.floor(offset) then
            return false
        end
        position = offset
        return true
    end

    function device:close()
        closed = true
        return true
    end

    return device
end

return table.freeze(memory)
