--!strict
-- Copyright (C) 2026 WingSummer
-- SPDX-License-Identifier: BSD-3-Clause
local api = require("./editorview_api")

export type Widget = api.Widget
export type Document = api.Document
export type ViewState = api.ViewState
export type ViewFactory = api.ViewFactory
export type CreateView = api.CreateView
export type Icon = api.Icon

local EditorView = {}

function EditorView.create_view_state(widget: api.Widget, document: api.Document?): ViewState
    return { widget = widget, modified_document = document }
end

function EditorView.create_editor_view_widget(
    id: Text,
    name: Text,
    create: CreateView,
    icon: Icon?
): ViewFactory
    return { id = tostring(id), name = tostring(name), create = create, icon = icon }
end

return table.freeze(EditorView) :: api.Module
