/*==============================================================================
 ** Copyright (C) 2026-2029 WingSummer
 **
 ** This program is free software: you can redistribute it and/or modify it
 ** under the terms of the GNU Affero General Public License as published by the
 ** Free Software Foundation, version 3.
 **
 ** This program is distributed in the hope that it will be useful, but WITHOUT
 ** ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 ** FITNESS FOR A PARTICULAR PURPOSE. See the GNU Affero General Public License
 ** for more details.
 **
 ** You should have received a copy of the GNU Affero General Public License
 ** along with this program. If not, see <https://www.gnu.org/licenses/>.
 ** =============================================================================
 */

#ifndef OPERATIONSTATUS_H
#define OPERATIONSTATUS_H

#include <functional>
#include <utility>

#include <QString>

class OperationStatus {
public:
    inline OperationStatus(QString &text, QString message,
                           std::function<void(bool)> refresh)
        : m_text(text), m_previous(std::exchange(text, std::move(message))),
          m_refresh(std::move(refresh)) {
        m_refresh(true);
    }

    inline ~OperationStatus() { finish(); }

    Q_DISABLE_COPY_MOVE(OperationStatus)

    inline void setText(QString message) {
        m_text = std::move(message);
        m_refresh(true);
    }

    inline void finish() {
        if (m_refresh) {
            m_text = std::move(m_previous);
            auto refresh = std::exchange(m_refresh, {});
            refresh(false);
        }
    }

private:
    QString &m_text;
    QString m_previous;
    std::function<void(bool)> m_refresh;
};

#endif // OPERATIONSTATUS_H
