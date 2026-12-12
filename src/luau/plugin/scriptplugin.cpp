/*==============================================================================
** Copyright (C) 2026-2029 WingSummer
**
** This program is free software: you can redistribute it and/or modify it under
** the terms of the GNU Affero General Public License as published by the Free
** Software Foundation, version 3.
**
** This program is distributed in the hope that it will be useful, but WITHOUT
** ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
** FOR A PARTICULAR PURPOSE. See the GNU Affero General Public License for more
** details.
**
** You should have received a copy of the GNU Affero General Public License
** along with this program. If not, see <https://www.gnu.org/licenses/>.
** =============================================================================
*/

#include "scriptplugin.h"

#include <cmath>
#include <limits>
#include <stdexcept>

#include <QByteArray>
#include <QMenu>
#include <QPainter>
#include <QToolButton>

#include "WingPlugin/hexeditorcontext.h"
#include "qtluau/value_conversion.hpp"
#include "qtluau/widget_wrappers.hpp"

#include "pluginpaintcontext.h"
#include "qt_extensions.hpp"
#include "scriptpluginadapters.h"

namespace {
QString formatNumberTableItem(ScriptPluginRuntime *runtime,
                              const luabridge::LuaRef &item,
                              const QByteArray &bytes, bool littleEndian) {
    Q_ASSERT(runtime);
    if (!runtime->active() || runtime->isExecuting() || runtime->isPaused()) {
        return QString();
    }
    const auto result =
        runtime->callObject(item, "format",
                            {qtluau::qtToLua(runtime->state(), bytes),
                             runtime->value(littleEndian)});
    if (!runtime->active()) {
        return QString();
    }
    const auto formatted = ScriptPluginValue::decodeString(result);
    if (!formatted) {
        runtime->fail(
            QStringLiteral("Number-table formatter must return text"));
        return QString();
    }
    return *formatted;
}

QString text(ScriptPluginRuntime &runtime, const char *method) {
    const auto result = runtime.call(method);
    if (result.isNil()) {
        return {};
    }
    if (const auto value = ScriptPluginValue::decodeString(result)) {
        return *value;
    }
    runtime.fail(QStringLiteral("Invalid string result: %1")
                     .arg(QString::fromUtf8(method)));
    return {};
}

QIcon icon(ScriptPluginRuntime &runtime, const char *method) {
    return ScriptPluginValue::iconValue(runtime, runtime.call(method));
}

const QList<luabridge::LuaRef> entries(const luabridge::LuaRef &array) {
    QList<luabridge::LuaRef> result;
    if (array.isNil()) {
        return result;
    }
    constexpr int maxEntries = 4096;
    if (!array.isTable()) {
        throw std::runtime_error("Expected a list");
    }
    const auto count = array.length();
    if (count > maxEntries) {
        throw std::runtime_error("Plugin description list is too long");
    }
    result.reserve(count);
    for (int i = 1; i <= count; ++i) {
        const auto item = array.rawget(i);
        if (item.isNil()) {
            throw std::runtime_error("Expected a dense list");
        }
        result.append(item);
    }
    int keys = 0;
    for (luabridge::Iterator it(array); !it.isNil(); ++it) {
        if (++keys > count) {
            throw std::runtime_error(
                "Unexpected key in plugin description list");
        }
    }
    return result;
}

} // namespace

ScriptPlugin::ScriptPlugin(std::shared_ptr<ScriptPluginPackage> package)
    : m_runtime(
          std::make_shared<ScriptPluginRuntime>(std::move(package), this)) {}

ScriptPluginResult ScriptPlugin::prepare(LuauDebugger *debugger) {
    QString error;
    const auto prepared = m_runtime->prepare(debugger);
    if (!prepared) {
        return prepared;
    }
    m_name = text(*m_runtime, "plugin_name").trimmed();
    m_comment = text(*m_runtime, "plugin_comment");
    m_icon = icon(*m_runtime, "plugin_icon");
    if (!m_runtime->active() || m_name.isEmpty()) {
        error = m_runtime->error().isEmpty()
                    ? QStringLiteral("Invalid plugin metadata")
                    : m_runtime->error();
        return {ScriptPluginError::Initialization, error, {}};
    }
    return {};
}

bool ScriptPlugin::init(const std::unique_ptr<QSettings> &settings) {
    return m_runtime->initialize(settings.get());
}

void ScriptPlugin::unload(std::unique_ptr<QSettings> &) { m_runtime->stop(); }

const QString ScriptPlugin::pluginName() const { return m_name; }

const QString ScriptPlugin::pluginComment() const { return m_comment; }

QIcon ScriptPlugin::pluginIcon() const { return m_icon; }

QString ScriptPlugin::retranslate(const QString &value) {
    const auto result = m_runtime->call(
        "retranslate", {qtluau::qtToLua(m_runtime->state(), value)});
    const auto translated = ScriptPluginValue::decodeString(result);
    return translated ? *translated : value;
}

void ScriptPlugin::onRegisterHostService(HostServiceRegistrar &services) {
    const auto events = m_runtime->call("on_register_events");
    if (!events.isNil()) {
        const auto mask = events.cast<double>();
        if (!events.isNumber() || !mask || !std::isfinite(*mask) || *mask < 0 ||
            *mask > std::numeric_limits<uint>::max() ||
            std::trunc(*mask) != *mask) {
            m_runtime->fail(QStringLiteral("Invalid on_register_events mask"));
        } else if (!services.subscribe(
                       RegisteredEvents::fromInt(static_cast<uint>(*mask)))) {
            m_runtime->fail(
                QStringLiteral("Unsupported on_register_events mask"));
        }
    }
    if (m_runtime->active() && services.uiAvailable()) {
        const auto ui = m_runtime->call("on_register_host_service");
        if (m_runtime->active() && !ui.isNil()) {
            try {
                collectUi(services, ui);
            } catch (const std::exception &error) {
                m_runtime->fail(QStringLiteral("on_register_host_service: %1")
                                    .arg(QString::fromUtf8(error.what())));
            }
        }
    }
    if (!m_runtime->active()) {
        m_runtime->stop();
        throw m_runtime->error();
    }
}

void ScriptPlugin::eventReady() { m_runtime->enqueueEvent("event_ready"); }

bool ScriptPlugin::eventClosing() {
    return ScriptPluginValue::boolean(*m_runtime,
                                      m_runtime->call("event_closing"), true);
}

void ScriptPlugin::eventSelectionChanged(const QByteArrayList &selections,
                                         bool preview) {
    m_runtime->enqueueEvent("event_selection_changed",
                            {qtluau::qtToLua(m_runtime->state(), selections),
                             m_runtime->value(preview)},
                            true);
}

void ScriptPlugin::eventCursorPositionChanged(
    const WingHex::HexPosition &position) {
    m_runtime->enqueueEvent("event_cursor_position_changed",
                            {qtluau::qtToLua(m_runtime->state(), position)},
                            true);
}

void ScriptPlugin::eventPluginFile(PluginFileEvent event, FileType type,
                                   const QUrl &url, int handle,
                                   const QUrl &oldUrl) {
    m_runtime->enqueueEvent(
        "event_plugin_file",
        {m_runtime->value(int(event)), m_runtime->value(int(type)),
         qtluau::qtToLua(m_runtime->state(), url), m_runtime->value(handle),
         qtluau::qtToLua(m_runtime->state(), oldUrl)});
}

void ScriptPlugin::collectUi(HostServiceRegistrar &services,
                             const luabridge::LuaRef &ui) {
    if (!ui.isTable()) {
        throw std::runtime_error("Expected a host services table");
    }
    for (luabridge::Iterator it(ui); !it.isNil(); ++it) {
        const auto key = it.key();
        if (!key.isString()) {
            throw std::runtime_error("Expected a host service field name");
        }
        const auto field = qtluau::qtFromLua<QString>(key);
        const auto value = it.value();
        try {
            if (field == QStringLiteral("hex_context_menu")) {
                auto *menu = qobject_cast<QMenu *>(
                    ScriptPluginValue::widget(*m_runtime, value));
                if (!services.setHexContextMenu(menu)) {
                    throw std::runtime_error("Invalid hex context menu");
                }
            } else if (field == QStringLiteral("ribbon_tools")) {
                for (const auto &item : entries(value)) {
                    if (!services.addRibbonToolBox(ribbonTool(item))) {
                        throw std::runtime_error("Invalid Ribbon toolbox");
                    }
                }
            } else if (field == QStringLiteral("dock_widgets")) {
                for (const auto &item : entries(value)) {
                    if (!services.addDockWidget(dockWidget(item))) {
                        throw std::runtime_error("Invalid dock widget");
                    }
                }
            } else if (field == QStringLiteral("setting_pages")) {
                for (const auto &item : entries(value)) {
                    if (!services.addSettingPage(
                            new ScriptSettingPage(m_runtime, item))) {
                        throw std::runtime_error("Invalid setting page");
                    }
                }
            } else if (field == QStringLiteral("number_table_items")) {
                for (const auto &item : entries(value)) {
                    const auto displayName = ScriptPluginValue::stringField(
                        *m_runtime, item, "display_name");
                    if (!m_runtime->field(item, "format").isFunction()) {
                        throw std::runtime_error(
                            "Number-table item requires a format function");
                    }
                    const auto runtime = m_runtime;
                    if (!services.addNumberTableItem(
                            displayName,
                            [runtime, item](const QByteArray &bytes,
                                            bool littleEndian) {
                                return formatNumberTableItem(
                                    runtime.get(), item, bytes, littleEndian);
                            })) {
                        throw std::runtime_error("Invalid number table item");
                    }
                }
            } else if (field == QStringLiteral("editor_view_widgets")) {
                for (const auto &item : entries(value)) {
                    if (!m_runtime->field(item, "create").isFunction()) {
                        throw std::runtime_error("Expected a create function");
                    }
                    if (!services.addEditorViewWidget(
                            QSharedPointer<ScriptViewCreator>::create(m_runtime,
                                                                      item))) {
                        throw std::runtime_error("Invalid editor view");
                    }
                }
            } else {
                throw std::runtime_error("Unknown host service field");
            }
        } catch (const std::exception &error) {
            throw std::runtime_error(
                QStringLiteral("%1: %2")
                    .arg(field, QString::fromUtf8(error.what()))
                    .toStdString());
        }
    }
}

WingHex::WingRibbonToolBoxInfo
ScriptPlugin::ribbonTool(const luabridge::LuaRef &description) {
    WingHex::WingRibbonToolBoxInfo item;
    item.catagory =
        ScriptPluginValue::stringField(*m_runtime, description, "category");
    item.displayName =
        ScriptPluginValue::stringField(*m_runtime, description, "display_name");
    for (const auto &box :
         entries(m_runtime->field(description, "toolboxes"))) {
        WingHex::WingRibbonToolBoxInfo::Toolbox toolbox;
        toolbox.name = ScriptPluginValue::stringField(*m_runtime, box, "name");
        for (const auto &tool : entries(m_runtime->field(box, "tools"))) {
            auto *button = qobject_cast<QToolButton *>(
                ScriptPluginValue::widget(*m_runtime, tool));
            if (!button) {
                throw std::runtime_error("Ribbon tool must be a QToolButton");
            }
            toolbox.tools.append(button);
        }
        item.toolboxs.append(toolbox);
    }
    return item;
}

WingHex::WingDockWidgetInfo
ScriptPlugin::dockWidget(const luabridge::LuaRef &description) {
    WingHex::WingDockWidgetInfo item;
    item.widgetName =
        ScriptPluginValue::stringField(*m_runtime, description, "id");
    item.displayName =
        ScriptPluginValue::stringField(*m_runtime, description, "name");
    item.widget = ScriptPluginValue::widget(
        *m_runtime, m_runtime->field(description, "widget"));
    const auto area = m_runtime->field(description, "area");
    if (!area.isNil()) {
        const auto number = area.cast<double>();
        if (!area.isNumber() || !number || !std::isfinite(*number) ||
            std::trunc(*number) != *number || *number < 0 ||
            *number > int(Qt::DockWidgetArea_Mask)) {
            throw std::runtime_error("Invalid dock area");
        }
        item.area = static_cast<Qt::DockWidgetArea>(int(*number));
    }
    return item;
}

void ScriptPlugin::onPaintHexEditorView(QPainter *painter, QWidget *target,
                                        WingHex::HexEditorContext *editor) {
    if (!m_runtime->active() || m_runtime->isExecuting()) {
        return;
    }
    auto *context = new PluginPaintContext(painter, nullptr);
    painter->save();
    qtluau::trackContextObject(m_runtime->state(), context);
    qtluau::pushExtensionObject(m_runtime->state(), context, true);
    auto argument = luabridge::LuaRef::fromStack(m_runtime->state(), -1);
    lua_pop(m_runtime->state(), 1);
    QVariantMap snapshot;
    if (editor) {
        snapshot.insert(QStringLiteral("document_lines"),
                        qint64(editor->documentLines()));
        snapshot.insert(QStringLiteral("document_last_line"),
                        qint64(editor->documentLastLine()));
        snapshot.insert(QStringLiteral("document_last_column"),
                        qint64(editor->documentLastColumn()));
        snapshot.insert(QStringLiteral("document_width"),
                        editor->documentWidth());
        snapshot.insert(QStringLiteral("line_height"), editor->lineHeight());
        snapshot.insert(QStringLiteral("border_size"), editor->borderSize());
        snapshot.insert(QStringLiteral("hex_line_width"),
                        editor->hexLineWidth());
        snapshot.insert(QStringLiteral("area_indent"), editor->areaIndent());
        snapshot.insert(QStringLiteral("address_width"),
                        editor->addressWidth());
        snapshot.insert(QStringLiteral("header_height"),
                        editor->headerHeight());
        snapshot.insert(QStringLiteral("hex_column_x"), editor->hexColumnX());
        snapshot.insert(QStringLiteral("string_column_x"),
                        editor->stringColumnX());
        snapshot.insert(QStringLiteral("end_column_x"), editor->endColumnX());
        snapshot.insert(QStringLiteral("cell_width"), editor->cellWidth());
        snapshot.insert(QStringLiteral("current_line"),
                        qint64(editor->currentLine()));
        snapshot.insert(QStringLiteral("current_column"),
                        editor->currentColumn());
        snapshot.insert(QStringLiteral("current_nibble"),
                        editor->currentNibble());
        snapshot.insert(QStringLiteral("current_selection_length"),
                        qint64(editor->currentSelectionLength()));
        snapshot.insert(QStringLiteral("selection_count"),
                        qint64(editor->selectionCount()));
        snapshot.insert(QStringLiteral("has_selection"),
                        editor->hasSelection());
        snapshot.insert(QStringLiteral("has_internal_selection"),
                        editor->hasInternalSelection());
        snapshot.insert(QStringLiteral("insertion_mode"),
                        editor->isInInsertionMode());
        snapshot.insert(QStringLiteral("string_area_visible"),
                        editor->stringAreaVisible());
        snapshot.insert(QStringLiteral("address_area_visible"),
                        editor->addressAreaVisible());
        snapshot.insert(QStringLiteral("header_area_visible"),
                        editor->headerAreaVisible());
        snapshot.insert(QStringLiteral("header_color"), editor->headerColor());
        snapshot.insert(QStringLiteral("address_color"),
                        editor->addressColor());
        snapshot.insert(QStringLiteral("bytes_background"),
                        editor->bytesBackground());
        snapshot.insert(QStringLiteral("bytes_alter_background"),
                        editor->bytesAlterBackground());
        snapshot.insert(QStringLiteral("bytes_color"), editor->bytesColor());
        snapshot.insert(QStringLiteral("selection_color"),
                        editor->selectionColor());
        snapshot.insert(QStringLiteral("selection_background"),
                        editor->selBackgroundColor());
        snapshot.insert(QStringLiteral("border_color"), editor->borderColor());
        snapshot.insert(QStringLiteral("doc_file_name"),
                        editor->docFileName().toString());
    }
    auto state = qtluau::variantToLua(m_runtime->state(), snapshot);
    state.push();
    lua_setreadonly(m_runtime->state(), -1, true);
    lua_pop(m_runtime->state(), 1);
    m_runtime->call("on_paint_hex_editor_view",
                    {argument,
                     luabridge::LuaRef(m_runtime->state(),
                                       qtluau::QtWidgetRef(target, false)),
                     state});
    context->expire();
    painter->restore();
}

ScriptDevicePlugin::ScriptDevicePlugin(
    std::shared_ptr<ScriptPluginPackage> package)
    : m_runtime(
          std::make_shared<ScriptPluginRuntime>(std::move(package), this)) {}

ScriptPluginResult ScriptDevicePlugin::prepare(LuauDebugger *debugger) {
    QString error;
    const auto prepared = m_runtime->prepare(debugger);
    if (!prepared) {
        return prepared;
    }
    m_name = text(*m_runtime, "plugin_name").trimmed();
    m_comment = text(*m_runtime, "plugin_comment");
    m_icon = icon(*m_runtime, "plugin_icon");
    if (!m_runtime->active() || m_name.isEmpty()) {
        error = m_runtime->error().isEmpty()
                    ? QStringLiteral("Invalid device plugin metadata")
                    : m_runtime->error();
        return {ScriptPluginError::Initialization, error, {}};
    }
    return {};
}

bool ScriptDevicePlugin::init(const std::unique_ptr<QSettings> &settings) {
    if (!m_runtime->initialize(settings.get())) {
        return false;
    }
    m_deviceName =
        text(*m_runtime, "supported_file_ext_display_name").trimmed();
    m_deviceIcon = icon(*m_runtime, "supported_file_icon");
    if (m_deviceName.isEmpty()) {
        m_runtime->fail(QStringLiteral("Invalid device display name"));
    }
    return m_runtime->active();
}

void ScriptDevicePlugin::unload(std::unique_ptr<QSettings> &) {
    m_runtime->stop();
}

const QString ScriptDevicePlugin::pluginName() const { return m_name; }

const QString ScriptDevicePlugin::pluginComment() const { return m_comment; }

QIcon ScriptDevicePlugin::pluginIcon() const { return m_icon; }

QString ScriptDevicePlugin::retranslate(const QString &value) {
    const auto result = m_runtime->call(
        "retranslate", {qtluau::qtToLua(m_runtime->state(), value)});
    const auto translated = ScriptPluginValue::decodeString(result);
    return translated ? *translated : value;
}

QString ScriptDevicePlugin::supportedFileExtDisplayName() const {
    return m_deviceName;
}

QIcon ScriptDevicePlugin::supportedFileIcon() const { return m_deviceIcon; }

QString ScriptDevicePlugin::onOpenFileBegin() {
    if (m_runtime->isPaused()) {
        return {};
    }
    return text(*m_runtime, "on_open_file_begin");
}

WingHex::WingIODevice *ScriptDevicePlugin::onOpenFile(const QString &path) {
    if (m_runtime->isPaused()) {
        return nullptr;
    }
    const auto result = m_runtime->call(
        "on_open_file", {qtluau::qtToLua(m_runtime->state(), path)});
    if (result.isNil()) {
        return nullptr;
    }
    if (!result.isTable()) {
        m_runtime->fail(QStringLiteral("Device open must return a table"));
        return nullptr;
    }
    try {
        return new ScriptDevice(m_runtime, result);
    } catch (const std::exception &error) {
        m_runtime->fail(QString::fromUtf8(error.what()));
        return nullptr;
    }
}

bool ScriptDevicePlugin::onCloseFile(WingHex::WingIODevice *device) {
    if (m_runtime->isPaused()) {
        return false;
    }
    auto *script = dynamic_cast<ScriptDevice *>(device);
    if (!script || !script->belongsTo(m_runtime)) {
        return false;
    }
    if (m_runtime->active() &&
        !ScriptPluginValue::boolean(
            *m_runtime, m_runtime->call("on_close_file", {script->object()}))) {
        return false;
    }
    return script->closeDevice();
}

ScriptPluginRuntime *scriptPluginRuntime(const QObject *object) {
    if (auto *plugin = qobject_cast<const ScriptPlugin *>(object)) {
        return plugin->runtime();
    }
    if (auto *device = qobject_cast<const ScriptDevicePlugin *>(object)) {
        return device->runtime();
    }
    return nullptr;
}

void ScriptPlugin::onRegisterScriptService(WingScriptBind::ScopeBuilder scope) {
    m_runtime->registerDefinitions(scope);
}

void ScriptDevicePlugin::onRegisterScriptService(
    WingScriptBind::ScopeBuilder scope) {
    m_runtime->registerDefinitions(scope);
}
