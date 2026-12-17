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
**
** The original License is MIT from Dax89/QHexView. I have modified a lot so I
** decide to change the Open Source License. You can use the original library
** under MIT. Thanks for Dax89's efforts.
** =============================================================================
*/

#ifndef TEXTEDITCOMMAND_H
#define TEXTEDITCOMMAND_H

#include <memory>

#include <QByteArray>
#include <QString>

#include "document/commands/undocommandbase.h"
#include "document/qhexcursor.h"
#include "document/qhexdocument.h"

class TextEditCommand final : public UndoCommandBase {
public:
    static std::unique_ptr<TextEditCommand>
    create(QHexDocument *doc, QHexCursor *cursor, qsizetype offset,
           qsizetype removed, const QByteArray &bytes);

private:
    explicit TextEditCommand(const QString &title);
};

#endif // TEXTEDITCOMMAND_H
