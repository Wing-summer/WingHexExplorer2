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

#include "documentchoice.h"

#include <QAbstractProxyModel>
#include <QCompleter>
#include <QLineEdit>

DocumentChoice::DocumentChoice(QWidget *parent) : QComboBox(parent) {
    setEditable(true);
    setInsertPolicy(QComboBox::NoInsert);
    lineEdit()->setClearButtonEnabled(true);
    auto completion = completer();
    completion->setCaseSensitivity(Qt::CaseInsensitive);
    completion->setFilterMode(Qt::MatchContains);
    completion->setCompletionMode(QCompleter::PopupCompletion);
    // Keep the source row identity when different documents share a name.
    disconnect(completion, nullptr, this, nullptr);
    connect(completion,
            QOverload<const QModelIndex &>::of(&QCompleter::activated), this,
            &DocumentChoice::activateCompletion);
    connect(lineEdit(), &QLineEdit::editingFinished, this,
            &DocumentChoice::restoreSelection);
}

void DocumentChoice::activateCompletion(const QModelIndex &index) {
    auto source = index;
    while (const auto proxy =
               qobject_cast<const QAbstractProxyModel *>(source.model())) {
        source = proxy->mapToSource(source);
    }
    if (source.isValid() && source.model() == model()) {
        setCurrentIndex(source.row());
        Q_EMIT activated(source.row());
    }
}

void DocumentChoice::restoreSelection() {
    setEditText(itemText(currentIndex()));
}

void DocumentChoice::showPopup() {
    Q_EMIT sigOnAboutToShowPopup();
    QComboBox::showPopup();
}
