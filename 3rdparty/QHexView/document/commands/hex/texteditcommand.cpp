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

#include "texteditcommand.h"

namespace {
QString textCommandNumber(qsizetype value) {
    return QStringLiteral("%1-0x%2").arg(QString::number(value),
                                         QString::number(value, 16).toUpper());
}

QString textCommandTitle(qsizetype offset, qsizetype removed,
                         qsizetype inserted) {
    const auto operation = !removed    ? QLatin1Char('+')
                           : !inserted ? QLatin1Char('-')
                                       : QLatin1Char('*');
    auto length = textCommandNumber(removed ? removed : inserted);
    if (removed && inserted && removed != inserted) {
        length += QStringLiteral(" -> ") + textCommandNumber(inserted);
    }
    return QStringLiteral("[T%1] {pos: %2} {len: %3}")
        .arg(operation)
        .arg(textCommandNumber(offset), length);
}
} // namespace

TextEditCommand::TextEditCommand(const QString &title)
    : UndoCommandBase(title) {}

std::unique_ptr<TextEditCommand>
TextEditCommand::create(QHexDocument *doc, QHexCursor *cursor, qsizetype offset,
                        qsizetype removed, const QByteArray &bytes) {
    Q_ASSERT(doc);
    Q_ASSERT(cursor);
    if (!removed && bytes.isEmpty()) {
        return nullptr;
    }

    // Prepare every child before modifying the selection or the undo stack.
    auto command = std::unique_ptr<TextEditCommand>(
        new TextEditCommand(textCommandTitle(offset, removed, bytes.size())));
    if (removed == bytes.size()) {
        if (!doc->MakeReplace(command.get(), cursor, offset, bytes)) {
            return nullptr;
        }
    } else {
        if (removed &&
            !doc->MakeRemove(command.get(), cursor, offset, removed)) {
            return nullptr;
        }
        if (!bytes.isEmpty() &&
            !doc->MakeInsert(command.get(), cursor, offset, bytes)) {
            return nullptr;
        }
    }
    return command;
}
