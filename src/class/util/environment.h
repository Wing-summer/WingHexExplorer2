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

#ifndef ENVIRONMENT_H
#define ENVIRONMENT_H

#include <QByteArray>
#include <QtEnvironmentVariables>

class Environment {
public:
    static inline bool flag(const char *name, bool defaultValue = false) {
        const auto value = qgetenv(name).trimmed();
        if (value.compare("true", Qt::CaseInsensitive) == 0) {
            return true;
        }
        if (value.compare("false", Qt::CaseInsensitive) == 0) {
            return false;
        }
        bool ok = false;
        const auto number = value.toLongLong(&ok, 0);
        return ok ? number != 0 : defaultValue;
    }
};

#endif // ENVIRONMENT_H
