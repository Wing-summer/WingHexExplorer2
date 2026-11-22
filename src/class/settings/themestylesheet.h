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

#ifndef THEMESTYLESHEET_H
#define THEMESTYLESHEET_H

#include <QColor>
#include <QHash>
#include <QPalette>
#include <QString>

class ThemeStyleSheet {
public:
    struct Settings {
        QHash<int, QString> standardIcons;
        QHash<QString, QColor> iconColors;
        QHash<QPalette::ColorRole, QColor> paletteColors;
    };

    static Settings extractSettings(QString &sheet);
};

#endif // THEMESTYLESHEET_H
