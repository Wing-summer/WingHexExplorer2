-- Copyright (C) 2026 WingSummer
-- SPDX-License-Identifier: BSD-3-Clause
-- A binary fixture stored as Luau source; NUL and non-ASCII bytes are intentional.
return "WING" .. string.char(0) .. "Luau" .. string.char(10, 0, 127, 128, 255)
