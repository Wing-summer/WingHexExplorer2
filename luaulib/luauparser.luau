--!strict
-- Copyright (C) 2026 WingSummer
-- SPDX-License-Identifier: BSD-3-Clause
local api = require("./luauparser_api")
local parser = require("./vendor/luauparser/parser")

export type Options = api.Options
export type Result = api.Result
export type ParseError = api.ParseError
export type AstStat = api.AstStat
export type AstExpr = api.AstExpr
export type AstType = api.AstType

return parser :: api.Module
