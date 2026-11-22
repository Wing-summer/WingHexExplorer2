--!strict
-- Copyright (C) 2026 WingSummer
-- SPDX-License-Identifier: BSD-3-Clause
local api = require("./url_api")
local host = require("@b/winghex")

export type Url = api.Url

return table.freeze({
    file_url = host.file_url,
    device_url = host.device_url,
    workspace_url = host.workspace_url,
}) :: api.Module
