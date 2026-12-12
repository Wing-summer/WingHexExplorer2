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

#include "scriptpluginadapters.h"

#include <cstring>
#include <stdexcept>
#include <utility>

#include <QTextDocument>
#include <QThread>
#include <QVBoxLayout>

#include "qtluau/value_conversion.hpp"
#include "qtluau/widget_wrappers.hpp"

namespace {
template <class T>
std::optional<T> decode(const luabridge::LuaRef &value) {
    try {
        return qtluau::qtFromLua<T>(value);
    } catch (const std::exception &) {
        return std::nullopt;
    }
}

} // namespace

QIcon ScriptPluginValue::iconValue(ScriptPluginRuntime &runtime,
                                   const luabridge::LuaRef &result) {
    if (result.isNil()) {
        return {};
    }
    if (const auto path = decode<QString>(result)) {
        return QIcon(*path);
    }
    if (const auto boxed = result.cast<qtluau::VariantBox>();
        boxed && boxed->value.canConvert<QIcon>()) {
        return boxed->value.value<QIcon>();
    }
    if (const auto value = decode<QIcon>(result)) {
        return *value;
    }
    runtime.fail(QStringLiteral("Invalid icon result"));
    return {};
}

bool ScriptPluginValue::boolean(ScriptPluginRuntime &runtime,
                                const luabridge::LuaRef &result,
                                bool fallback) {
    if (result.isNil()) {
        return fallback;
    }
    if (const auto value = result.cast<bool>()) {
        return *value;
    }
    runtime.fail(QStringLiteral("Invalid boolean callback result"));
    return false;
}

QWidget *ScriptPluginValue::widget(ScriptPluginRuntime &runtime,
                                   const luabridge::LuaRef &value) {
    const auto result = value.cast<qtluau::QtWidgetRef>();
    if (!result) {
        throw std::runtime_error("Expected a Qt widget");
    }
    auto *object = result->get();
    if (!object || object->thread() != QThread::currentThread()) {
        throw std::runtime_error("Invalid plugin widget");
    }
    runtime.trackWidget(object);
    return object;
}

QString ScriptPluginValue::stringField(ScriptPluginRuntime &runtime,
                                       const luabridge::LuaRef &object,
                                       const char *name) {
    const auto value = decode<QString>(runtime.field(object, name));
    if (!value) {
        throw std::runtime_error("Missing plugin description string");
    }
    return *value;
}

std::optional<QString>
ScriptPluginValue::decodeString(const luabridge::LuaRef &value) {
    return decode<QString>(value);
}

ScriptSettingPage::ScriptSettingPage(
    std::shared_ptr<ScriptPluginRuntime> runtime, luabridge::LuaRef description)
    : m_runtime(std::move(runtime)), m_description(std::move(description)) {
    m_id = ScriptPluginValue::stringField(*m_runtime, m_description, "id")
               .trimmed();
    m_name = ScriptPluginValue::stringField(*m_runtime, m_description, "name")
                 .trimmed();
    m_icon = ScriptPluginValue::iconValue(
        *m_runtime, m_runtime->field(m_description, "icon"));
    m_showInRibbon = ScriptPluginValue::boolean(
        *m_runtime, m_runtime->field(m_description, "show_in_ribbon"));
    auto *content = ScriptPluginValue::widget(
        *m_runtime, m_runtime->field(m_description, "widget"));
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(content);
    m_runtime->trackWidget(this);
}

QString ScriptSettingPage::name() const { return m_name; }

QString ScriptSettingPage::id() const { return m_id; }

QIcon ScriptSettingPage::categoryIcon() const { return m_icon; }

bool ScriptSettingPage::showInRibbon() const { return m_showInRibbon; }

void ScriptSettingPage::restore() {
    m_runtime->callObject(m_description, "restore");
}

void ScriptSettingPage::discard() {
    m_runtime->callObject(m_description, "discard");
}

bool ScriptSettingPage::containUnsavedChanges() const {
    return ScriptPluginValue::boolean(
        *m_runtime,
        m_runtime->callObject(m_description, "contain_unsaved_changes"));
}

void ScriptSettingPage::highlightUnsavedChange() {
    m_runtime->callObject(m_description, "highlight_unsaved_change");
}

void ScriptView::toggled(bool visible) {
    m_runtime->callObject(m_object, "toggled", {m_runtime->value(visible)});
}

void ScriptView::loadState(const QByteArray &state) {
    m_runtime->callObject(m_object, "load_state",
                          {qtluau::qtToLua(m_runtime->state(), state)});
}

QByteArray ScriptView::saveState() {
    const auto value =
        decode<QByteArray>(m_runtime->callObject(m_object, "save_state"));
    return value ? *value : QByteArray();
}

bool ScriptView::hasUnsavedState() {
    return ScriptPluginValue::boolean(
        *m_runtime, m_runtime->callObject(m_object, "has_unsaved_state"));
}

void ScriptView::setSaved() { m_runtime->callObject(m_object, "set_saved"); }

bool ScriptView::onClosing() {
    return ScriptPluginValue::boolean(
        *m_runtime, m_runtime->callObject(m_object, "on_closing"), true);
}

void ScriptView::onWorkSpaceNotify(bool workspace) {
    m_runtime->callObject(m_object, "on_work_space_notify",
                          {m_runtime->value(workspace)});
}

ScriptViewCreator::ScriptViewCreator(
    std::shared_ptr<ScriptPluginRuntime> runtime, luabridge::LuaRef description)
    : m_runtime(std::move(runtime)), m_description(std::move(description)) {
    m_id = ScriptPluginValue::stringField(*m_runtime, m_description, "id");
    m_name = ScriptPluginValue::stringField(*m_runtime, m_description, "name");
    m_icon = ScriptPluginValue::iconValue(
        *m_runtime, m_runtime->field(m_description, "icon"));
}

QIcon ScriptViewCreator::icon() const { return m_icon; }

QString ScriptViewCreator::name() const { return m_name; }

QString ScriptViewCreator::id() const { return m_id; }

WingHex::WingEditorViewWidget *
ScriptViewCreator::create(QWidget *parent) const {
    return createView(parent, {});
}

WingHex::WingEditorViewWidget *
ScriptViewCreator::createView(QWidget *parent,
                              const QList<luabridge::LuaRef> &arguments) const {
    if (!m_runtime->active() || m_runtime->isPaused()) {
        return nullptr;
    }
    const auto object =
        m_runtime->callObject(m_description, "create", arguments);
    if (!object.isTable()) {
        m_runtime->fail(QStringLiteral("View factory must return a table"));
        return nullptr;
    }
    try {
        return new ScriptView(sharedFromThis(), m_runtime, object, parent);
    } catch (const std::exception &error) {
        m_runtime->fail(QString::fromUtf8(error.what()));
        return nullptr;
    }
}

ScriptDevice::ScriptDevice(std::shared_ptr<ScriptPluginRuntime> runtime,
                           luabridge::LuaRef object)
    : m_runtime(std::move(runtime)), m_object(std::move(object)) {
    const auto writable = m_runtime->field(m_object, "writable").cast<bool>();
    const auto sequential =
        m_runtime->field(m_object, "sequential").cast<bool>();
    m_sequential = sequential && *sequential;
    for (const auto *name : {"read", "write", "seek", "size", "close"}) {
        const auto method = m_runtime->field(m_object, name);
        if (!method.isNil() && !method.isFunction()) {
            throw std::runtime_error("Device callback is not a function");
        }
        if (method.isNil() &&
            (QByteArray(name) == "read" || QByteArray(name) == "size" ||
             (QByteArray(name) == "write" && writable && *writable) ||
             (QByteArray(name) == "seek" && !m_sequential))) {
            throw std::runtime_error("Missing device callback");
        }
        m_methods.insert(name, method);
    }
    open(writable && *writable ? QIODevice::ReadWrite : QIODevice::ReadOnly);
}

luabridge::LuaRef ScriptDevice::object() const { return m_object; }

bool ScriptDevice::belongsTo(
    const std::shared_ptr<ScriptPluginRuntime> &runtime) const {
    return runtime == m_runtime;
}

bool ScriptDevice::closeDevice() {
    if (m_runtime->isPaused()) {
        return false;
    }
    if (!m_runtime->active()) {
        close();
        return true;
    }
    const auto result = call("close");
    const bool accepted = ScriptPluginValue::boolean(*m_runtime, result, true);
    if (accepted) {
        close();
    }
    return accepted;
}

bool ScriptDevice::isSequential() const { return m_sequential; }

bool ScriptDevice::keepSize() const {
    return ScriptPluginValue::boolean(*m_runtime,
                                      m_runtime->field(m_object, "keep_size"));
}

bool ScriptDevice::defaultIsKeepSize() const {
    return ScriptPluginValue::boolean(*m_runtime,
                                      m_runtime->field(m_object, "keep_size"));
}

bool ScriptDevice::defaultIsLocked() const {
    return ScriptPluginValue::boolean(*m_runtime,
                                      m_runtime->field(m_object, "locked"));
}

bool ScriptDevice::defaultIsOverwrite() const {
    return ScriptPluginValue::boolean(*m_runtime,
                                      m_runtime->field(m_object, "overwrite"));
}

qint64 ScriptDevice::size() const {
    if (!m_runtime->active() || m_runtime->isPaused()) {
        return 0;
    }
    const auto result = call("size");
    const auto value = decode<qint64>(result);
    if (!value || *value < 0) {
        m_runtime->fail(QStringLiteral("Invalid device size"));
        return 0;
    }
    return *value;
}

bool ScriptDevice::seek(qint64 position) {
    if (!m_runtime->active() || m_runtime->isPaused() || m_sequential ||
        position < 0) {
        return false;
    }
    const auto result =
        call("seek", {qtluau::qtToLua(m_runtime->state(), position)});
    return ScriptPluginValue::boolean(*m_runtime, result) &&
           QIODevice::seek(position);
}

qint64 ScriptDevice::readData(char *destination, qint64 maximum) {
    if (!m_runtime->active() || m_runtime->isPaused()) {
        setErrorString(m_runtime->error());
        return -1;
    }
    const auto result =
        call("read", {qtluau::qtToLua(m_runtime->state(), maximum)});
    if (result.isNil() && m_runtime->active()) {
        const auto message =
            decode<QString>(m_runtime->field(m_object, "error_string"));
        setErrorString(message ? *message
                               : QStringLiteral("Device read failed"));
        return -1;
    }
    const auto bytes = decode<QByteArray>(result);
    if (!bytes || bytes->size() > maximum) {
        m_runtime->fail(QStringLiteral("Invalid device read result"));
        setErrorString(m_runtime->error());
        return -1;
    }
    std::memcpy(destination, bytes->constData(), size_t(bytes->size()));
    return bytes->size();
}

qint64 ScriptDevice::writeData(const char *source, qint64 length) {
    if (!m_runtime->active() || m_runtime->isPaused()) {
        setErrorString(m_runtime->error());
        return -1;
    }
    const auto result =
        call("write",
             {qtluau::qtToLua(m_runtime->state(), QByteArray(source, length))});
    const auto written = decode<qint64>(result);
    if (!written || *written < -1 || *written > length) {
        m_runtime->fail(QStringLiteral("Invalid device write result"));
        setErrorString(m_runtime->error());
        return -1;
    }
    return *written;
}

luabridge::LuaRef
ScriptDevice::call(const char *name,
                   const QList<luabridge::LuaRef> &arguments) const {
    return m_runtime->callFunction(
        m_object, m_methods.value(name, luabridge::LuaRef(m_runtime->state())),
        arguments);
}

ScriptView::ScriptView(QSharedPointer<const ScriptViewCreator> creator,
                       std::shared_ptr<ScriptPluginRuntime> runtime,
                       luabridge::LuaRef object, QWidget *parent)
    : WingEditorViewWidget(creator.data(), parent),
      m_creator(std::move(creator)), m_runtime(std::move(runtime)),
      m_object(std::move(object)) {
    const auto modifiedDocument =
        m_runtime->field(m_object, "modified_document");
    if (!modifiedDocument.isNil()) {
        const auto document = decode<QTextDocument *>(modifiedDocument);
        if (!document || !*document) {
            throw std::runtime_error("Expected a Qt text document");
        }
        connect(*document, &QTextDocument::modificationChanged, this,
                &ScriptView::savedStateChanged, Qt::QueuedConnection);
    }
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(ScriptPluginValue::widget(
        *m_runtime, m_runtime->field(m_object, "widget")));
    m_runtime->trackWidget(this);
}

WingHex::WingEditorViewWidget *ScriptView::clone() {
    return m_creator->createView(parentWidget(), {m_object});
}
