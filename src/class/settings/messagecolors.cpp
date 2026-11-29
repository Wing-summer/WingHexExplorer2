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

#include "messagecolors.h"

#include "thememanager.h"

QColor MessageColors::foreground(Role role) {
    const bool dark =
        ThemeManager::instance().currentTheme() == ThemeManager::Theme::Dark;
    switch (role) {
    case Role::Information:
        return dark ? QColor(0x91, 0xdc, 0xa2) : QColor(0x23, 0x5d, 0x36);
    case Role::Warning:
        return dark ? QColor(0xff, 0xd7, 0x5f) : QColor(0x80, 0x54, 0x00);
    case Role::Error:
        return dark ? QColor(0xff, 0x91, 0x91) : QColor(0xa0, 0x20, 0x20);
    }
    return {};
}

QTextCharFormat MessageColors::format(Role role) {
    QTextCharFormat result;
    result.setProperty(RoleProperty, int(role));
    result.setForeground(foreground(role));
    return result;
}

void MessageColors::updateFormat(QTextCharFormat &format) {
    if (format.hasProperty(RoleProperty)) {
        format.setForeground(
            foreground(Role(format.intProperty(RoleProperty))));
    }
}

void MessageColors::updateDocument(QTextDocument *document) {
    struct Change {
        int position;
        int length;
        QTextCharFormat format;
    };

    QList<Change> changes;
    for (auto block = document->begin(); block.isValid();
         block = block.next()) {
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const auto fragment = it.fragment();
            auto format = fragment.charFormat();
            if (format.hasProperty(RoleProperty)) {
                updateFormat(format);
                changes.append(
                    {fragment.position(), fragment.length(), format});
            }
        }
    }
    if (changes.isEmpty()) {
        return;
    }
    QTextCursor cursor(document);
    cursor.beginEditBlock();
    for (const auto &change : std::as_const(changes)) {
        cursor.setPosition(change.position);
        cursor.setPosition(change.position + change.length,
                           QTextCursor::KeepAnchor);
        cursor.setCharFormat(change.format);
    }
    cursor.endEditBlock();
}
