-- Copyright (C) 2026 WingSummer
-- SPDX-License-Identifier: BSD-3-Clause
-- This entry is independent: copy it elsewhere or run it while a folder is open.
local values = { 3, 5, 8 }
local total = 0
for _, value in values do
    total += value
end
assert(total == 16)
print("standalone: ok (sum = " .. tostring(total) .. ")")
