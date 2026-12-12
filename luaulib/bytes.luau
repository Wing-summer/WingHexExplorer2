-- Copyright (C) 2026 WingSummer
-- SPDX-License-Identifier: BSD-3-Clause
local api = require("./bytes_api")
export type Bytes = api.Bytes

local host = require("@b/winghex")
local vendor = require("./vendor/bytes/lib")
local Bytes = { decode_utf8 = host.decode_utf8 }

function Bytes.string(value: Bytes): string
    if type(value) == "string" then return value end
    if typeof(value) == "buffer" then return buffer.tostring(value) end
    return value:to_std_string()
end

function Bytes.buffer(value: Bytes): buffer
    if typeof(value) == "buffer" then return value end
    return buffer.fromstring(Bytes.string(value))
end
function Bytes.from_hex(value: Bytes): buffer
    local text = Bytes.string(value)
    assert(#text % 2 == 0, "Hex input must contain pairs of digits")
    return vendor.fromhex(buffer.fromstring(text))
end
function Bytes.to_hex(value: Bytes): string
    return buffer.tostring(vendor.tohex(Bytes.buffer(value)))
end
return table.freeze(Bytes) :: api.Module
