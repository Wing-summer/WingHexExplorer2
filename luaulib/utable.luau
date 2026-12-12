--!strict
-- Copyright (C) 2026 WingSummer
-- SPDX-License-Identifier: BSD-3-Clause
local api = require("./utable_api")
export type Map<V, K = never> = api.Map<V, K>

-- The bound method checks its receiver. Other userdata retain their identity.
local to_utf8 = ustring("").to_utf8
local function normalize(key: any): any
    if type(key) == "userdata" then
        local ok, text = pcall(to_utf8, key)
        if ok then return text end
    end
    return key
end

local map_meta = table.freeze({
    __index = function(map, key)
        return rawget(map, normalize(key))
    end,
    __newindex = function(map, key, value)
        rawset(map, normalize(key), value)
    end,
})

local function new(source: {[any]: any}?)
    local map = {}
    if source ~= nil then
        for key, value in next, source do
            local normalized = normalize(key)
            assert(rawget(map, normalized) == nil, "Duplicate UTF-8 key in utable")
            rawset(map, normalized, value)
        end
    end
    return setmetatable(map, map_meta)
end

local utable = table.clone(table)
utable.new = new
function utable.create(count, value)
    return setmetatable(table.create(count, value), map_meta)
end
function utable.pack(...)
    return setmetatable(table.pack(...), map_meta)
end

return table.freeze(setmetatable(utable, table.freeze({
    __call = function(_, source) return new(source) end,
}))) :: api.Module
