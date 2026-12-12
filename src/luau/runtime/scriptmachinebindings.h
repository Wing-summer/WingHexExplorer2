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

#ifndef QTLUAU_INTEGRATIONS_WINGHEX_SCRIPTMACHINEBINDINGS_H
#define QTLUAU_INTEGRATIONS_WINGHEX_SCRIPTMACHINEBINDINGS_H

#include <QDialog>
#include <QMainWindow>
#include <QUrl>

#include "qtluau/value_conversion.hpp"
#include "qtluau/value_ref.hpp"
#include "qtluau/widget_wrappers.hpp"

#include "generated_bindings.hpp"
#include "scriptfilesystem.h"
#include "scriptmachine.h"
#include "scriptwindowfactory.h"
#include "src/class/settings/settingmanager.h"

class ScriptMachineBindings {
    using Codec = WingScriptBind::ScriptBindingEngine::ObjectCodec;
    using Value = WingScriptBind::Value;
    using ObjectValue = WingScriptBind::ObjectValue;

    template <class T>
    inline static ObjectValue object(T value) {
        auto storage = std::make_shared<T>(std::move(value));
        return {WingScriptBind::typeInfo<T>(), storage, storage.get()};
    }

    template <class T>
    inline static bool readObject(const luabridge::LuaRef &value,
                                  ObjectValue &result) {
        if (value.isInstance<T>()) {
            result = object<T>(value.unsafe_cast<T>());
            return true;
        }
        return false;
    }

    template <class T>
    inline static bool pushObject(lua_State *L, const ObjectValue &value) {
        if (WingScriptBind::sameType(value.type,
                                     WingScriptBind::typeInfo<T>())) {
            qtluau::qtToLua(L, *static_cast<const T *>(value.pointer)).push();
            return true;
        }
        return false;
    }

    inline static void adaptText(Value &value, bool includeUtf8) {
        if (value.kind == Value::Kind::Bytes) {
            // Keep the original bytes for other parameters during overload
            // fallback.
            if (value.bytes.isNull()) {
                value.bytes = QByteArray("");
            }
            value.object = object<QString>(
                QAnyStringView(QUtf8StringView(value.bytes)).toString());
            value.kind = Value::Kind::Object;
        } else if (includeUtf8 && value.kind == Value::Kind::Object &&
                   value.bytes.isNull() && value.object.pointer &&
                   WingScriptBind::sameType(
                       value.object.type,
                       WingScriptBind::typeInfo<QString>())) {
            const auto &text =
                *static_cast<const QString *>(value.object.pointer);
            value.bytes = text.toUtf8();
            value.kind = Value::Kind::Utf8Text;
        } else if (value.kind == Value::Kind::Sequence) {
            for (auto &entry : value.sequence) {
                adaptText(entry, includeUtf8);
            }
        } else if (value.kind == Value::Kind::Table) {
            for (auto &entry : value.entries) {
                adaptText(entry.first, includeUtf8);
                adaptText(entry.second, includeUtf8);
            }
        }
    }

public:
    inline static Codec initialize(lua_State *L, Codec fallback,
                                   WingLuauRequire &require, bool ui,
                                   PluginIOService &ioService) {
        if (!ui) {
#include "headless_initializers.inc"
        } else {
            bindings::registerEagerModules(L);
        }
        bindings::bind__plugin_device_io_io(L, &ioService);
        const auto modules = bindings::moduleFiles();

        // The statically linked factory is registered by the host.
        const QStringList internalMods{"cffi"};
        for (auto it = modules.cbegin(); it != modules.cend(); ++it) {
            const auto name = it.key();
            if (name.isEmpty()) {
                continue;
            }
            if (internalMods.contains(name) ||
                (!ui && (name == QStringLiteral("qt") ||
                         name == QStringLiteral("dialogs") ||
                         name == QStringLiteral("clipboard") ||
                         name == QStringLiteral("toast")))) {
                continue;
            }
            const bool registered =
                require.registerBuiltinLoader(name, [name](lua_State *caller) {
                    return qtluau::loadRegisteredModule(
                        caller, name, &bindings::registerModule);
                });
            if (!registered) {
                throw std::runtime_error(
                    "Cannot register generated builtin loader");
            }
        }
#include SCRIPTMACHINE_LUAU_CALLBACKS
        if (ui) {
            qtluau::setUiWidgetResolver(&ScriptWindowFactory::create);
        }
        ScriptFileSystem::setFileSystemAccessPolicy(
            {[] {
                 return SettingManager::instance().scriptFileEnableOverwrite();
             },
             [] {
                 return SettingManager::instance().scriptFileSystemWrite();
             }});
        if (ui) {
            qtluau::setUiWidgetCreatedCallback(&ScriptWindowFactory::created);
            qtluau::setUiWidgetFinalizer(&ScriptWindowFactory::finalize);
            qtluau::setWidgetContentResolver(&ScriptWindowFactory::content);
            qtluau::setWidgetContentMutators(&ScriptWindowFactory::setContent,
                                             &ScriptWindowFactory::takeContent);
            qtluau::setWindowMenuAccessors(&ScriptWindowFactory::menu,
                                           &ScriptWindowFactory::setMenu);
        }
        Codec codec;
        codec.typeName = [previous = fallback.typeName](
                             const WingScriptBind::TypeInfo &type) {
            using namespace WingScriptBind;
            if (sameType(type, typeInfo<QColor>())) {
                return QStringLiteral("_qt_QColor");
            }
            if (sameType(type, typeInfo<QFont>())) {
                return QStringLiteral("_qt_QFont");
            }
            if (sameType(type, typeInfo<QChar>())) {
                return QStringLiteral("_qt_QChar");
            }
            if (sameType(type, typeInfo<QUrl>())) {
                return QStringLiteral("_qt_QUrl");
            }
            if (sameType(type, typeInfo<QVariant>())) {
                return QStringLiteral("_qtluau_QVariant");
            }
            if (sameType(type, typeInfo<WingHex::HexPosition>())) {
                return QStringLiteral("_ext_hex_HexPosition");
            }
            if (sameType(type, typeInfo<WingHex::MetadataInfo>())) {
                return QStringLiteral("_ext_hex_MetadataInfo");
            }
            return previous ? previous(type) : QStringLiteral("unknown");
        };
        codec.read = [previous = fallback.read](lua_State *state, int index,
                                                ObjectValue &result) {
            const auto value = luabridge::LuaRef::fromStack(state, index);
            if (value.isInstance<qtluau::QtValueRef<QString>>()) {
                result = object<QString>(
                    value.unsafe_cast<qtluau::QtValueRef<QString>>().value());
                return true;
            }
            if (value.isInstance<qtluau::VariantBox>()) {
                result = object<QVariant>(
                    value.unsafe_cast<qtluau::VariantBox>().value);
                return true;
            }
            if (readObject<QColor>(value, result) ||
                readObject<QFont>(value, result) ||
                readObject<QUrl>(value, result) ||
                readObject<QChar>(value, result) ||
                readObject<WingHex::HexPosition>(value, result) ||
                readObject<WingHex::MetadataInfo>(value, result)) {
                return true;
            }
            return previous && previous(state, index, result);
        };
        codec.push = [previous = fallback.push](lua_State *state,
                                                const ObjectValue &value) {
            if (pushObject<QString>(state, value) ||
                pushObject<QColor>(state, value) ||
                pushObject<QFont>(state, value) ||
                pushObject<QUrl>(state, value) ||
                pushObject<QChar>(state, value) ||
                pushObject<QVariant>(state, value) ||
                pushObject<WingHex::HexPosition>(state, value) ||
                pushObject<WingHex::MetadataInfo>(state, value)) {
                return true;
            }
            return previous && previous(state, value);
        };
        codec.adaptArguments = [previous = fallback.adaptArguments](
                                   QList<Value> &values, bool includeUtf8) {
            if (previous) {
                previous(values, includeUtf8);
            }
            for (auto &value : values) {
                adaptText(value, includeUtf8);
            }
        };
        codec.readValue = [previous = fallback.readValue](
                              lua_State *state, int index, Value &result) {
            if (lua_type(state, index) == LUA_TUSERDATA) {
                if (qtluau::isUnsignedInteger64(state, index)) {
                    std::uint64_t number = 0;
                    qtluau::readUnsignedInteger64(state, index, number);
                    result = WingScriptBind::detail::toValue(number);
                    return true;
                }
                if (qtluau::isInteger64(state, index)) {
                    std::int64_t number = 0;
                    qtluau::readInteger64(state, index, number);
                    result = WingScriptBind::detail::toValue(number);
                    return true;
                }
                auto value = luabridge::LuaRef::fromStack(state, index);
                if (value.isInstance<qtluau::QtValueRef<QByteArray>>()) {
                    result = WingScriptBind::detail::toValue(
                        value.unsafe_cast<qtluau::QtValueRef<QByteArray>>()
                            .value());
                    return true;
                }
                if (value.isInstance<qtluau::VariantBox>()) {
                    const auto box = value.unsafe_cast<qtluau::VariantBox>();
                    const auto type = box.value.metaType().id();
                    if (type == QMetaType::ULongLong ||
                        type == QMetaType::ULong) {
                        result = WingScriptBind::detail::toValue(
                            box.value.toULongLong());
                        return true;
                    }
                    if (type == QMetaType::LongLong ||
                        type == QMetaType::Long) {
                        result = WingScriptBind::detail::toValue(
                            box.value.toLongLong());
                        return true;
                    }
                }
            }
            return previous && previous(state, index, result);
        };
        codec.pushValue = [previous = fallback.pushValue](lua_State *state,
                                                          const Value &value) {
            if (value.kind == Value::Kind::Signed &&
                (value.signedNumber < -qtluau::MaxSafeInteger ||
                 value.signedNumber > qtluau::MaxSafeInteger)) {
                qtluau::qtToLua(state, value.signedNumber).push();
                return true;
            }
            if (value.kind == Value::Kind::Unsigned &&
                value.unsignedNumber > quint64(qtluau::MaxSafeInteger)) {
                qtluau::qtToLua(state, value.unsignedNumber).push();
                return true;
            }
            return previous && previous(state, value);
        };
        return codec;
    }

    inline static QHash<QString, QString> definitions() {
        return bindings::definitionFiles();
    }
};

#endif // QTLUAU_INTEGRATIONS_WINGHEX_SCRIPTMACHINEBINDINGS_H
