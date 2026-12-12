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

#include "scriptbundleapi.h"

#include <cstring>
#include <optional>
#include <utility>

#include <QDir>
#include <QJsonArray>
#include <QJsonObject>

#include "lua.h"
#include "lualib.h"

#include "qtluau/value_conversion.hpp"

#include "class/file/fileutilities.h"
#include "luau/plugin/scriptpluginpackage.h"
#include "luauscheduler.h"
#include "scriptchunk.h"

namespace {
void pushJson(lua_State *state, const QJsonValue &value) {
    if (value.isObject()) {
        lua_newtable(state);
        const auto object = value.toObject();
        for (auto it = object.begin(); it != object.end(); ++it) {
            pushJson(state, it.value());
            lua_setfield(state, -2, it.key().toUtf8().constData());
        }
        lua_setreadonly(state, -1, true);
    } else if (value.isArray()) {
        lua_newtable(state);
        int index = 1;
        for (auto &&item : value.toArray()) {
            pushJson(state, item);
            lua_rawseti(state, -2, index++);
        }
        lua_setreadonly(state, -1, true);
    } else if (value.isString()) {
        const auto text = value.toString().toUtf8();
        lua_pushlstring(state, text.constData(), size_t(text.size()));
    } else if (value.isDouble()) {
        lua_pushnumber(state, value.toDouble());
    } else if (value.isBool()) {
        lua_pushboolean(state, value.toBool());
    } else {
        lua_pushnil(state);
    }
}

LuauThreadData *context(lua_State *state) {
    return static_cast<LuauThreadData *>(lua_getthreaddata(state));
}

int bundleInfo(lua_State *state) {
    const auto *data = context(state);
    const auto *bundle = data ? data->bundle() : nullptr;
    const auto *project = data ? data->project() : nullptr;
    if (bundle) {
        pushJson(state, bundle->metadata());
    } else if (project) {
        pushJson(state, project->metadata);
    } else {
        lua_pushnil(state);
    }
    return 1;
}

QString resourcePath(lua_State *state) {
    auto path = luabridge::Stack<qtluau::QtArgument<QString>>::get(state, 1);
    if (!path) {
        luaL_argerror(state, 1, "Expected string or ustring");
    }
    return std::move(path->value);
}

int bundleRead(lua_State *state) {
    const auto path = resourcePath(state);
    const auto *data = context(state);
    const auto *bundle = data ? data->bundle() : nullptr;
    const auto *project = data ? data->project() : nullptr;
    std::optional<QByteArray> bytes;
    if (bundle && bundle->resources().contains(path)) {
        bytes = bundle->readResource(path);
    } else if (project && project->resources.contains(path)) {
        const auto actual = FileUtilities::readableFile(project->root, path);
        auto read = readScriptData(actual, 16 * 1024 * 1024);
        if (read) {
            bytes = std::move(read.bytes);
        }
    }
    if (!bytes) {
        luaL_error(state, "Resource is not declared or not readable");
    }
    auto *buffer = lua_newbuffer(state, size_t(bytes->size()));
    std::memcpy(buffer, bytes->constData(), size_t(bytes->size()));
    return 1;
}

int bundleList(lua_State *state) {
    const auto *data = context(state);
    const auto *bundle = data ? data->bundle() : nullptr;
    const auto *project = data ? data->project() : nullptr;
    if (!bundle && !project) {
        luaL_error(state, "No bundle or project resource context");
    }
    const auto prefix =
        lua_isnoneornil(state, 1) ? QString{} : resourcePath(state);
    if (!prefix.isEmpty() &&
        (QDir::isAbsolutePath(prefix) || prefix != QDir::cleanPath(prefix) ||
         prefix == QStringLiteral("..") ||
         prefix.startsWith(QStringLiteral("../")))) {
        luaL_error(state, "Invalid resource directory");
    }
    lua_newtable(state);
    int index = 1;
    auto names =
        bundle ? bundle->resources().values() : project->resources.values();
    names.sort();
    for (const auto &name : std::as_const(names)) {
        if (!prefix.isEmpty() && name != prefix &&
            !name.startsWith(prefix + '/')) {
            continue;
        }
        const auto text = name.toUtf8();
        lua_pushlstring(state, text.constData(), size_t(text.size()));
        lua_rawseti(state, -2, index++);
    }
    return 1;
}
} // namespace

void installScriptBundleApi(lua_State *state) {
    lua_getglobal(state, "winghex");
    lua_newtable(state);
    lua_pushcfunction(state, bundleInfo, "bundle.info");
    lua_setfield(state, -2, "info");
    lua_pushcfunction(state, bundleRead, "bundle.read");
    lua_setfield(state, -2, "read");
    lua_pushcfunction(state, bundleList, "bundle.list");
    lua_setfield(state, -2, "list");
    lua_setreadonly(state, -1, true);
    lua_rawsetfield(state, -2, "bundle");
    lua_pop(state, 1);
}
