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

#ifndef FINDDIALOG_H
#define FINDDIALOG_H

#include <memory>

#include <QButtonGroup>
#include <QCheckBox>
#include <QDialog>
#include <QGroupBox>
#include <QList>
#include <QSpinBox>
#include <QWidget>

#include "class/search.h"

namespace Ui {
class FindDialog;
}

class FindDialog : public QDialog {
    Q_OBJECT
public:
    struct State {
        WingHex::StringsQuery strings;
        WingHex::StringQuery string;
        WingHex::RegexQuery regex;
        WingHex::BinaryPatternQuery binary;
        WingHex::NumericQuery numeric;
        int tab = 0;
        SearchScope scope = SearchScope::Entire;
    };

public:
    explicit FindDialog(const State &state, bool hasSelection,
                        QWidget *parent = nullptr);
    virtual ~FindDialog() override;

public:
    State state() const;
    SearchQuery query() const;
    void accept() override;

private:
    struct Choice {
        QCheckBox *box = nullptr;
        int mask = 0;
    };

    struct Filters {
        QList<Choice> encodings, categories;
        QSpinBox *minimum = nullptr;
        QCheckBox *terminated = nullptr;
    };

private:
    void initialize(const State &initial, bool hasSelection);
    void setupScopes(bool hasSelection, SearchScope scope);
    void addScope(const QString &text, SearchScope scope);
    void setupStringPage(const WingHex::StringQuery &initial);
    void setupRegexPage(const WingHex::RegexQuery &initial);
    void setupPatternPage(const WingHex::BinaryPatternQuery &initial);
    void setupNumberPage(const WingHex::NumericQuery &initial);
    Filters createStringFilters() const;
    Filters createRegexFilters() const;
    static int choiceMask(const QList<Choice> &choices);
    static void setChoiceMask(const QList<Choice> &choices, int mask);
    void applyFilters(const Filters &filters, int encodings, int categories,
                      int minimum, bool terminated);
    void setupConnections();
    void watchFilters(const Filters &filters);
    void focusPage();
    bool validate();
    bool currentInputIsEmpty() const;
    void invalidInput();
    void refreshTheme();
    void refreshHintColor();

private:
    std::unique_ptr<Ui::FindDialog> ui;
    QButtonGroup *m_scopeGroup = nullptr;
    Filters m_strings, m_regex;
};
#endif // FINDDIALOG_H
