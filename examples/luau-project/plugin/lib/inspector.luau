--!strict
-- Copyright (C) 2026 WingSummer
-- SPDX-License-Identifier: BSD-3-Clause
local qt = require("@b/qt")
local plugin = require("@b/plugin")
local host = require("@b/winghex")
local bytes = require("@s/bytes")
local bundle = require("@s/bundle")
local analyze = require("./summary").analyze
local tr = require("./messages")

local Inspector = {}
local reader = assert(plugin.reader)
local ctl = assert(plugin.ctl)

local function action(layout: typeof(qt.QVBoxLayout.new()), id: string, label: string, callback: () -> ())
    local button = qt.QPushButton.new(tr(label))
    button:set_object_name(id)
    button:connect("clicked", callback)
    layout:add_widget(button)
end

function Inspector.describe(data: string): (string)
    local stats = analyze(data)
    return tr("%d bytes, %d printable, %d zero, checksum %02X",
        stats.length, stats.printable_bytes, stats.zero_bytes, stats.checksum8)
end

local function document_tab(output: typeof(qt.QPlainTextEdit.new())): (typeof(qt.QWidget.new()))
    local page = qt.QWidget.new()
    local layout = qt.QVBoxLayout.new()
    page:set_layout(layout)
    local offset = qt.QSpinBox.new()
    offset:set_object_name("LuauSummaryOffset")
    offset:set_range(0, 2147483647)
    offset:set_prefix(tr("Offset: "))
    layout:add_widget(offset)

    local kinds = {
        "Bytes (hex)",
        "Text",
        "Signed 8-bit",
        "Signed 16-bit",
        "Signed 32-bit",
        "Signed 64-bit",
        "Float",
        "Double",
    }
    local format = qt.QComboBox.new()
    format:set_object_name("LuauSummaryFormat")
    for index, kind in kinds do
        kinds[index] = tr(kind)
    end
    format:add_items(kinds)
    layout:add_widget(format)

    local input = qt.QLineEdit.new()
    input:set_object_name("LuauSummaryValue")
    input:set_placeholder_text(tr("Value to write"))
    layout:add_widget(input)

    local read_number = {
        reader.read_int8,
        reader.read_int16,
        reader.read_int32,
        reader.read_int64,
        reader.read_float,
        reader.read_double,
    }
    local write_number = { ctl.write_int8, ctl.write_int16, ctl.write_int32 }
    local widths = { 1, 2, 4, 8, 4, 8 }

    action(layout, "LuauSummaryRead", "Read", function()
        if not reader.is_current_doc_editing() then
            output:set_plain_text(tr("Open a document first."))
            return
        end
        local at = offset:value()
        local kind = format:current_index()
        if kind == 0 then
            local data = reader.read_bytes(at, 16)
            output:set_plain_text(bytes.to_hex(data) .. "\n" .. Inspector.describe(data))
        elseif kind == 1 then
            output:set_plain_text(reader.read_string(at))
        elseif #reader.read_bytes(at, widths[kind - 1]) == widths[kind - 1] then
            output:set_plain_text(tostring(read_number[kind - 1](at)))
        else
            output:set_plain_text(tr("The value extends past the document."))
        end
    end)

    action(layout, "LuauSummaryWrite", "Write", function()
        if not reader.is_current_doc_editing() then
            output:set_plain_text(tr("Open a document first."))
            return
        end
        local at = offset:value()
        local kind = format:current_index()
        local text = input:text():to_utf8()
        local written = false
        if kind == 0 then
            local ok, data = pcall(bytes.from_hex, text)
            if ok and buffer.len(data) > 0 then
                written = ctl.write_bytes(at, buffer.tostring(data))
            end
        elseif kind == 1 then
            written = text ~= "" and ctl.write_string(at, text)
        elseif kind == 5 then
            local ok, value = pcall(int64, text)
            if ok then
                written = ctl.write_int64(at, value)
            end
        else
            local value = tonumber(text)
            if value and value == value and math.abs(value) < math.huge then
                if kind >= 6 then
                    local write = if kind == 6 then ctl.write_float else ctl.write_double
                    written = write(at, value)
                else
                    local integer_limit = 2 ^ (8 * widths[kind - 1] - 1)
                    if value % 1 == 0 and value >= -integer_limit and value < integer_limit then
                        written = write_number[kind - 1](at, value)
                    end
                end
            end
        end
        output:set_plain_text(if written then tr("Value written") else tr("Write failed. Check the value and document status."))
    end)

    action(layout, "LuauSummaryStatus", "Document status", function()
        if not reader.is_current_doc_editing() then
            output:set_plain_text(tr("Open a document first."))
            return
        end
        output:set_plain_text(tr("Size: %s bytes\nOffset: %s\nRead-only: %s",
            tostring(reader.document_bytes()), tostring(reader.current_offset()),
            if reader.is_read_only() then tr("Yes") else tr("No")))
    end)
    return page
end

local function host_tab(dialog: typeof(qt.QDialog.new()), output: typeof(qt.QPlainTextEdit.new())): (typeof(qt.QWidget.new()))
    local page = qt.QWidget.new()
    local layout = qt.QVBoxLayout.new()
    page:set_layout(layout)
    action(layout, "LuauSummaryBundle", "Inspect bundle", function()
        local info = assert(bundle.info(), "Missing plugin bundle metadata")
        local files = bundle.list("assets")
        local license = buffer.tostring(bundle.read("assets/LICENSE"))
        output:set_plain_text(table.concat({
            info.name .. " (" .. info.id .. ")",
            table.concat(files, "\n"),
            license,
        }, "\n\n"))
    end)
    action(layout, "LuauSummaryLog", "Write a log message", function()
        plugin.log.info(tr("Byte summary test message"))
    end)
    action(layout, "LuauSummaryToast", "Show a notification", function()
        local pixmap = qt.QPixmap.new()
        pixmap:load_from_data(host.standard_icon_data(host.StandardIcon.Plugin))
        plugin.toast.show(pixmap, tr("Byte summary test message"))
    end)
    action(layout, "LuauSummaryMessage", "Show a message", function()
        qt.QMessageBox.information(dialog, tr("Byte summary"), tr("Byte summary test message"))
    end)
    action(layout, "LuauSummaryInput", "Request text", function()
        local text, accepted = qt.QInputDialog.get_text(dialog, tr("Byte summary"), tr("Test text"))
        if accepted then
            output:set_plain_text(text)
        end
    end)
    action(layout, "LuauSummaryFile", "Choose a file", function()
        local path = qt.QFileDialog.get_open_file_name(dialog, tr("Choose a file"))
        if not path:is_empty() then
            output:set_plain_text(path)
        end
    end)
    action(layout, "LuauSummaryColor", "Choose a color", function()
        local value = host.get_color(tr("Choose a color"), dialog)
        if value:is_valid() then
            output:set_plain_text(value:name())
        end
    end)
    return page
end

function Inspector.create(sample: string)
    local dialog = qt.QDialog.new()
    dialog:set_object_name("LuauSummaryInspector")
    dialog:set_window_title(tr("Byte summary"))
    dialog:resize(480, 420)
    local layout = qt.QVBoxLayout.new()
    dialog:set_layout(layout)
    local tabs = qt.QTabWidget.new()
    layout:add_widget(tabs)
    local output = qt.QPlainTextEdit.new()
    output:set_object_name("LuauSummaryOutput")
    output:set_read_only(true)
    layout:add_widget(output)

    local example = qt.QWidget.new()
    local sample_layout = qt.QVBoxLayout.new()
    example:set_layout(sample_layout)
    sample_layout:add_widget(qt.QLabel.new(bytes.to_hex(sample)))
    action(sample_layout, "LuauSummarySample", "Inspect sample", function()
        output:set_plain_text(Inspector.describe(sample))
    end)
    tabs:add_tab(example, tr("Sample"))
    tabs:add_tab(document_tab(output), tr("Document"))
    tabs:add_tab(host_tab(dialog, output), tr("Host tools"))

    local function show()
        dialog:show()
        dialog:raise()
    end
    return {
        window = dialog,
        show_document = function()
            tabs:set_current_index(1)
            if reader.is_current_doc_editing() then
                local data = reader.read_bytes(0, 16)
                output:set_plain_text(bytes.to_hex(data) .. "\n" .. Inspector.describe(data))
            else
                output:set_plain_text(tr("Open a document first."))
            end
            show()
        end,
        show = function(data: string)
            tabs:set_current_index(0)
            output:set_plain_text(Inspector.describe(data))
            show()
        end,
    }
end

return Inspector
