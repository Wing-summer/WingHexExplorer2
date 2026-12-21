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

#ifndef SEARCH_H
#define SEARCH_H

#include <variant>

#include <QCoreApplication>
#include <QList>
#include <QString>
#include <QStringList>
#include <QUuid>

#include "QHexView/document/buffer/qhexreadsession.h"
#include "WingPlugin/searchtypes.h"

using SearchPattern =
    std::variant<WingHex::StringsQuery, WingHex::StringQuery,
                 WingHex::RegexQuery, WingHex::BinaryPatternQuery,
                 WingHex::NumericQuery>;
enum class SearchScope { Entire, Before, After, Selection };

struct SearchQuery {
    SearchPattern pattern;
    SearchScope scope = SearchScope::Entire;
};

struct SearchRange {
    qint64 begin;
    qint64 end;
};

struct SearchValidation {
    QString message;
    qsizetype position = -1;
    int minimum = 0;
    int maximum = 0;
};

class Search {
    Q_DECLARE_TR_FUNCTIONS(Search)
public:
    static SearchValidation validate(const SearchPattern &pattern);
    static WingHex::SearchPage run(const QHexReadSession &session,
                                   const SearchPattern &pattern,
                                   const QUuid &identity,
                                   const QList<SearchRange> &ranges = {});
    static QStringList encodingNames(int mask);
    static QString modeName(const SearchPattern &pattern);
    static QString expression(const SearchPattern &pattern);
};
#endif // SEARCH_H
