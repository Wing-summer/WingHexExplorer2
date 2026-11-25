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

#ifndef LANGUAGESELECTDIALOG_H
#define LANGUAGESELECTDIALOG_H

#include <QLabel>
#include <QListView>
#include <QPushButton>
#include <QSet>
#include <QSortFilterProxyModel>
#include <QStackedWidget>
#include <QStandardItemModel>
#include <QString>

#include "dialog/framelessdialogbase.h"

class LanguageSelectDialog final : public FramelessDialogBase {
    Q_OBJECT

public:
    explicit LanguageSelectDialog(const QSet<QString> &usedLocales,
                                  const QString &currentLocale,
                                  QWidget *parent = nullptr);

    QString selectedLocale() const;
    static QString languageName(const QString &locale);

private:
    void appendLocale(QStandardItemModel &model, const QString &locale);
    void filterLanguages(const QString &text);

private:
    QListView *m_languages = nullptr;
    QPushButton *m_okButton = nullptr;
    QSortFilterProxyModel *m_filter = nullptr;
    QStackedWidget *m_results = nullptr;
    QLabel *m_noResults = nullptr;
};

#endif // LANGUAGESELECTDIALOG_H
