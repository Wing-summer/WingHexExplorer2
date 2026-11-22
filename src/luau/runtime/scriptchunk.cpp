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

#include "scriptchunk.h"

#include <utility>

#include <QCryptographicHash>
#include <QtEndian>

#include "Luau/Bytecode.h"

#include "class/file/fileutilities.h"

ScriptDataResult readScriptData(const QString &path, qsizetype sizeLimit) {
    auto result = FileUtilities::readData(path, sizeLimit);
    if (!result) {
        if (result.error == FileUtilities::ReadError::Size) {
            return {ScriptChunkError::Size,
                    QStringLiteral("Script file exceeds size limit"),
                    {}};
        }
        return {
            ScriptChunkError::Read,
            QStringLiteral("Cannot read script file: %1").arg(result.message),
            {}};
    }
    return {ScriptChunkError::None, {}, std::move(result.bytes)};
}

ScriptFileResult readScriptFile(const QString &path) {
    const auto format = scriptChunkFormat(path);
    if (!format) {
        return {{ScriptChunkError::Format,
                 QStringLiteral("Unsupported script extension"),
                 {}},
                {}};
    }
    return {readScriptData(path, DefaultScriptFileSizeLimit), *format};
}

namespace {
const QByteArray BytecodeMagic("WINGLBC\0", 8);
constexpr qsizetype BytecodeHeaderSize = 48;
} // namespace

ScriptDataResult compileScriptData(const QByteArray &source,
                                   const Luau::CompileOptions &options) {
    if (options.optimizationLevel < 0 || options.optimizationLevel > 2 ||
        options.debugLevel < 0 || options.debugLevel > 2) {
        return {ScriptChunkError::Compile,
                QStringLiteral("Invalid compiler levels"),
                {}};
    }
    if (source.size() > DefaultScriptFileSizeLimit) {
        return {ScriptChunkError::Size,
                QStringLiteral("Script exceeds size limit"),
                {}};
    }
    const auto compiled = Luau::compile(source.toStdString(), options);
    if (compiled.empty() || compiled.front() == 0) {
        return {ScriptChunkError::Compile,
                compiled.empty()
                    ? QStringLiteral("Compilation failed")
                    : QString::fromUtf8(compiled.data() + 1,
                                        qsizetype(compiled.size() - 1)),
                {}};
    }
    QByteArray payload(compiled.data(), qsizetype(compiled.size()));
    if (payload.size() > DefaultScriptFileSizeLimit - BytecodeHeaderSize) {
        return {ScriptChunkError::Size,
                QStringLiteral("Bytecode exceeds size limit"),
                {}};
    }
    QByteArray result = BytecodeMagic;
    result.append(char(1)); // Container version.
    result.append(char(options.optimizationLevel));
    result.append(char(options.debugLevel));
    result.append(char(0)); // Reserved.
    char length[4];
    qToLittleEndian<quint32>(quint32(payload.size()), length);
    result.append(length, 4);
    result.append(
        QCryptographicHash::hash(payload, QCryptographicHash::Sha256));
    result.append(payload);
    return {ScriptChunkError::None, {}, result};
}

ScriptDataResult decodeScriptBytecode(const QByteArray &bytes) {
    if (!bytes.startsWith(BytecodeMagic) || bytes.size() < BytecodeHeaderSize ||
        bytes[8] != 1 || quint8(bytes[9]) > 2 || quint8(bytes[10]) > 2 ||
        bytes[11] != 0 ||
        qFromLittleEndian<quint32>(bytes.constData() + 12) !=
            quint32(bytes.size() - BytecodeHeaderSize)) {
        return {ScriptChunkError::Format,
                QStringLiteral("Invalid Wing Luau bytecode header"),
                {}};
    }
    const auto payload = bytes.sliced(BytecodeHeaderSize);
    if (QCryptographicHash::hash(payload, QCryptographicHash::Sha256) !=
        bytes.sliced(16, 32)) {
        return {ScriptChunkError::Format,
                QStringLiteral("Wing Luau bytecode checksum mismatch"),
                {}};
    }
    if (payload.isEmpty()) {
        return {ScriptChunkError::EmptyBytecode,
                QStringLiteral("Empty Luau bytecode"),
                {}};
    }
    const auto version = quint8(payload[0]);
    if (version < LBC_VERSION_MIN || version > LBC_VERSION_MAX) {
        return {ScriptChunkError::Version,
                QStringLiteral("Unsupported Luau bytecode version: %1")
                    .arg(version),
                {}};
    }
    return {ScriptChunkError::None, {}, payload};
}

ScriptChunkResult loadScriptChunk(lua_State *state, const QByteArray &bytes,
                                  const QString &name, ScriptChunkFormat format,
                                  const Luau::CompileOptions &options) {
    if (!state) {
        return {ScriptChunkError::Load, QStringLiteral("Missing script state")};
    }
    if (bytes.size() > DefaultScriptFileSizeLimit) {
        return {ScriptChunkError::Size,
                QStringLiteral("Script chunk exceeds size limit")};
    }
    QByteArray payload;
    if (format == ScriptChunkFormat::Bytecode) {
        const auto decoded = decodeScriptBytecode(bytes);
        if (!decoded) {
            return {decoded.error, decoded.message};
        }
        payload = decoded.bytes;
    }
    std::string compiled;
    const auto &input = format == ScriptChunkFormat::Bytecode ? payload : bytes;
    const char *data = input.constData();
    size_t size = size_t(input.size());
    if (format == ScriptChunkFormat::Source) {
        compiled = Luau::compile(std::string(data, size), options);
        data = compiled.data();
        size = compiled.size();
        if (!size || data[0] == 0) {
            return {ScriptChunkError::Compile,
                    size ? QString::fromUtf8(data + 1, qsizetype(size - 1))
                         : QStringLiteral("Compilation failed")};
        }
    } else {
        if (!size) {
            return {ScriptChunkError::EmptyBytecode,
                    QStringLiteral("Empty Luau bytecode")};
        }
        const auto version = static_cast<unsigned char>(data[0]);
        if (version < LBC_VERSION_MIN || version > LBC_VERSION_MAX) {
            return {ScriptChunkError::Version,
                    QStringLiteral("Unsupported Luau bytecode version: %1")
                        .arg(version)};
        }
    }
    const int top = lua_gettop(state);
    const auto chunk = name.toUtf8();
    if (luau_load(state, chunk.constData(), data, size, 0) != LUA_OK) {
        size_t length = 0;
        const auto *error = lua_tolstring(state, -1, &length);
        const auto message = error ? QString::fromUtf8(error, qsizetype(length))
                                   : QStringLiteral("Chunk loading failed");
        lua_settop(state, top);
        return {ScriptChunkError::Load, message};
    }
    return {};
}
