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

#ifndef MESSAGECOLORS_H
#define MESSAGECOLORS_H

#include <QList>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextFragment>

class MessageColors {
public:
    enum class Role { Information, Warning, Error };

public:
    static QColor foreground(Role role);

    static QTextCharFormat format(Role role);

    static void updateFormat(QTextCharFormat &format);

    static void updateDocument(QTextDocument *document);

private:
    static constexpr int RoleProperty = QTextFormat::UserProperty + 1;
};

#endif // MESSAGECOLORS_H
