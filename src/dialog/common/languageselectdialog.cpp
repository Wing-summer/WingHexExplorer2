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

#include "languageselectdialog.h"

#include <QAbstractItemView>
#include <QDialogButtonBox>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QLocale>
#include <QMap>
#include <QModelIndex>
#include <QPair>
#include <QPushButton>
#include <QSortFilterProxyModel>
#include <QStackedWidget>
#include <QStandardItemModel>
#include <QStringList>
#include <QVBoxLayout>
#include <QWidget>

LanguageSelectDialog::LanguageSelectDialog(const QSet<QString> &usedLocales,
                                           const QString &currentLocale,
                                           QWidget *parent)
    : FramelessDialogBase(parent) {
    auto *content = new QWidget;
    content->setWindowTitle(tr("Select language"));
    content->setMinimumSize(420, 360);
    auto *layout = new QVBoxLayout(content);

    auto *search = new QLineEdit(content);
    search->setPlaceholderText(tr("Search by language name or locale code"));
    search->setClearButtonEnabled(true);
    layout->addWidget(search);

    m_results = new QStackedWidget(content);
    m_languages = new QListView(m_results);
    m_languages->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_languages->setSelectionMode(QAbstractItemView::SingleSelection);
    m_results->addWidget(m_languages);

    m_noResults = new QLabel(tr("No matching languages"), m_results);
    m_noResults->setAlignment(Qt::AlignCenter);
    m_results->addWidget(m_noResults);
    layout->addWidget(m_results, 1);

    auto *buttonBox = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, content);
    layout->addWidget(buttonBox);

    buildUpContent(content);
    setWindowTitle(tr("Select language"));

    auto *sourceModel = new QStandardItemModel(this);
    auto used = usedLocales;

    QMap<QString, QString> otherLocales;
    const auto locales = QLocale::matchingLocales(
        QLocale::AnyLanguage, QLocale::AnyScript, QLocale::AnyTerritory);
    for (const auto &locale : locales) {
        const auto code = locale.name();
        if (locale.language() == QLocale::C || used.contains(code)) {
            continue;
        }
        const auto label =
            QStringLiteral("%1 — %2").arg(languageName(code), code);
        otherLocales.insert(label, code);
        used.insert(code);
    }
    if (!currentLocale.isEmpty() && !used.contains(currentLocale)) {
        const auto label = QStringLiteral("%1 — %2").arg(
            languageName(currentLocale), currentLocale);
        otherLocales.insert(label, currentLocale);
    }
    for (auto it = otherLocales.constBegin(); it != otherLocales.constEnd();
         ++it) {
        appendLocale(*sourceModel, it.value());
    }

    m_filter = new QSortFilterProxyModel(this);
    m_filter->setSourceModel(sourceModel);
    m_filter->setFilterRole(Qt::UserRole + 1);
    m_filter->setFilterKeyColumn(-1);
    m_filter->setFilterCaseSensitivity(Qt::CaseInsensitive);
    m_languages->setModel(m_filter);

    m_okButton = buttonBox->button(QDialogButtonBox::Ok);
    m_okButton->setEnabled(false);
    connect(buttonBox, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_languages, &QListView::doubleClicked, this, &QDialog::accept);
    connect(m_languages->selectionModel(), &QItemSelectionModel::currentChanged,
            m_okButton, [this](const QModelIndex &current) {
                m_okButton->setEnabled(current.isValid());
            });
    connect(search, &QLineEdit::textChanged, this,
            &LanguageSelectDialog::filterLanguages);

    QModelIndex sourceIndex = sourceModel->index(0, 0);
    for (int index = 0; index < sourceModel->rowCount(); ++index) {
        const auto itemIndex = sourceModel->index(index, 0);
        if (itemIndex.data(Qt::UserRole).toString() == currentLocale) {
            sourceIndex = itemIndex;
            break;
        }
    }
    m_languages->setCurrentIndex(m_filter->mapFromSource(sourceIndex));
    if (m_filter->rowCount() > 0) {
        m_results->setCurrentWidget(m_languages);
    } else {
        m_results->setCurrentWidget(m_noResults);
    }
    m_okButton->setEnabled(m_languages->currentIndex().isValid());
    search->setFocus();
}

QString LanguageSelectDialog::selectedLocale() const {
    return m_languages->currentIndex().data(Qt::UserRole).toString();
}

QString LanguageSelectDialog::languageName(const QString &localeName) {
    const QLocale locale(localeName);
    if (locale.name() != localeName || locale.language() == QLocale::C) {
        return localeName;
    }

    const auto nativeLanguage = locale.nativeLanguageName();
    if (nativeLanguage.isEmpty()) {
        return localeName;
    }

    const auto territoryName = locale.nativeTerritoryName();
    if (territoryName.isEmpty() ||
        locale.territory() == QLocale::AnyTerritory) {
        return nativeLanguage;
    }
    return QStringLiteral("%1 (%2)").arg(nativeLanguage, territoryName);
}

void LanguageSelectDialog::appendLocale(QStandardItemModel &model,
                                        const QString &localeName) {
    const QLocale locale(localeName);
    const auto label =
        QStringLiteral("%1 — %2").arg(languageName(localeName), localeName);
    auto *item = new QStandardItem(label);
    item->setEditable(false);
    item->setData(localeName, Qt::UserRole);
    item->setData(QStringList{label, locale.nativeLanguageName(),
                              locale.nativeTerritoryName(),
                              QLocale::languageToString(locale.language()),
                              QLocale::territoryToString(locale.territory()),
                              localeName}
                      .join(QLatin1Char(' ')),
                  Qt::UserRole + 1);
    model.appendRow(item);
}

void LanguageSelectDialog::filterLanguages(const QString &text) {
    m_filter->setFilterFixedString(text);
    const auto hasResults = m_filter->rowCount() > 0;
    if (hasResults) {
        m_results->setCurrentWidget(m_languages);
        if (!m_languages->currentIndex().isValid()) {
            m_languages->setCurrentIndex(m_filter->index(0, 0));
        }
    } else {
        m_results->setCurrentWidget(m_noResults);
    }
    m_okButton->setEnabled(hasResults && m_languages->currentIndex().isValid());
}
