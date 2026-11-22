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

#ifndef REQUESTGENERATION_H
#define REQUESTGENERATION_H

#include <QtTypes>

// Used by the thread that issues requests and consumes their results.
class RequestGeneration final {
public:
    using Id = quint64;

    inline Id advance() { return ++m_current; }

    inline Id current() const { return m_current; }

    inline bool isCurrent(Id id) const { return id == m_current; }

private:
    Id m_current = 0;
};

#endif // REQUESTGENERATION_H
