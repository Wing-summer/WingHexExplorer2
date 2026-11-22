-- Copyright (C) 2026 WingSummer
-- SPDX-License-Identifier: BSD-3-Clause
--!strict
local summary = {}

export type Result = {
    length: number,
    zero_bytes: number,
    printable_bytes: number,
    checksum8: number,
}

function summary.analyze(bytes: string): Result
    local zero_bytes, printable_bytes, checksum8 = 0, 0, 0
    for index = 1, #bytes do
        local value = string.byte(bytes, index)
        if value == 0 then
            zero_bytes += 1
        end
        if value >= 32 and value <= 126 then
            printable_bytes += 1
        end
        checksum8 = (checksum8 + value) % 256
    end
    return {
        length = #bytes,
        zero_bytes = zero_bytes,
        printable_bytes = printable_bytes,
        checksum8 = checksum8,
    }
end

return table.freeze(summary)
