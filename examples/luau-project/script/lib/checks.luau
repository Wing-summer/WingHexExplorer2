-- Copyright (C) 2026 WingSummer
-- SPDX-License-Identifier: BSD-3-Clause
local summary = require("./summary")
local sample = "WING" .. string.char(0) .. "Luau" .. string.char(10, 0, 127, 128, 255)
local checks = {}

function checks.run()
    local result = summary.analyze(sample)
    assert(result.length == 14 and result.zero_bytes == 2 and result.printable_bytes == 8)
    local known = summary.analyze(string.char(0, 65, 122, 255))
    assert(known.length == 4 and known.zero_bytes == 1 and known.checksum8 == 186)

    return result
end

return table.freeze(checks)
