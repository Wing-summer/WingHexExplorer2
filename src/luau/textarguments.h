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

#ifndef TEXTARGUMENTS_H
#define TEXTARGUMENTS_H

// One-based input positions shared by the VM and language server.
// A zero last position includes all remaining arguments.
struct TextArguments {
    const char *library;
    const char *function;
    int first = 1;
    int last = 1;
    bool onFailure = false;
};

inline constexpr TextArguments BuiltinTextArguments[] = {
    {nullptr, "assert", 2, 2, true},
    {nullptr, "tonumber"},
    {"string", "byte"},
    {"string", "find", 1, 2},
    {"string", "format", 1, 0},
    {"string", "gmatch", 1, 2},
    {"string", "gsub", 1, 3},
    {"string", "len"},
    {"string", "lower"},
    {"string", "match", 1, 2},
    {"string", "rep"},
    {"string", "reverse"},
    {"string", "split", 1, 2},
    {"string", "sub"},
    {"string", "upper"},
    {"table", "concat", 2, 2},
    {"utf8", "codepoint"},
    {"utf8", "codes"},
    {"utf8", "len"},
    {"utf8", "offset"},
};

#endif // TEXTARGUMENTS_H
