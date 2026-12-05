/*==============================================================================
** Copyright (C) 2024-2027 WingSummer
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
#ifndef QHEXREGIONOBJECT_H
#define QHEXREGIONOBJECT_H

#include <algorithm>
#include <type_traits>
#include <utility>

#include <QMutex>
#include <QVarLengthArray>
#include <QVector>

namespace REQUIRE_CHECK {

template <typename, typename = void>
struct has_greater_equal : std::false_type {};

template <typename T>
struct has_greater_equal<
    T, std::void_t<decltype(std::declval<T>() >= std::declval<T>())>>
    : std::true_type {};

// Repeat for other operators
template <typename, typename = void>
struct has_greater : std::false_type {};

template <typename T>
struct has_greater<T,
                   std::void_t<decltype(std::declval<T>() > std::declval<T>())>>
    : std::true_type {};

template <typename, typename = void>
struct has_less_equal : std::false_type {};

template <typename T>
struct has_less_equal<
    T, std::void_t<decltype(std::declval<T>() <= std::declval<T>())>>
    : std::true_type {};

template <typename, typename = void>
struct has_less : std::false_type {};

template <typename T>
struct has_less<T, std::void_t<decltype(std::declval<T>() < std::declval<T>())>>
    : std::true_type {};

template <typename T, typename = void>
struct has_equal : std::false_type {};

template <typename T>
struct has_equal<T,
                 std::void_t<decltype(std::declval<T>() == std::declval<T>())>>
    : std::true_type {};

template <typename, typename = void>
struct has_not_equal : std::false_type {};

template <typename T>
struct has_not_equal<
    T, std::void_t<decltype(std::declval<T>() != std::declval<T>())>>
    : std::true_type {};

} // namespace REQUIRE_CHECK

template <typename T, typename P>
struct QHexRegionObject {
    static_assert(REQUIRE_CHECK::has_greater<T>::value,
                  "Operator > is required");
    static_assert(REQUIRE_CHECK::has_less<T>::value, "Operator < is required");
    static_assert(REQUIRE_CHECK::has_greater_equal<T>::value,
                  "Operator >= is required");
    static_assert(REQUIRE_CHECK::has_less_equal<T>::value,
                  "Operator <= is required");
    static_assert(REQUIRE_CHECK::has_equal<T>::value,
                  "Operator == is required");
    static_assert(REQUIRE_CHECK::has_not_equal<T>::value,
                  "Operator != is required");

    using Super = QHexRegionObject<T, P>;

    inline static T next(const T &obj) {
        T ret(obj);
        ++ret;
        return ret;
    }

    inline static T prev(const T &obj) {
        T ret(obj);
        --ret;
        return ret;
    }

public:
    T begin{};
    T end{};

    inline void normalize(QMutex *locker = nullptr) {
        if (locker) {
            locker->lock();
        }
        if (end < begin) {
            std::swap(begin, end);
        }
        if (locker) {
            locker->unlock();
        }
    }

    inline qsizetype length() const { return qAbs(end - begin) + 1; }

    inline bool contains(const P &sel) const {
        static_assert(std::is_base_of_v<QHexRegionObject<T, P>, P>);
        Q_ASSERT(isNormalized());
        return this->begin <= sel.begin && this->end >= sel.end;
    }

    inline bool contains(const T &offset) const {
        Q_ASSERT(isNormalized());
        return this->begin <= offset && this->end >= offset;
    }

    inline bool isNormalized() const { return end >= begin; }

    inline P normalized() const {
        static_assert(std::is_base_of_v<QHexRegionObject<T, P>, P>);
        P sel = *static_cast<const P *>(this);
        if (end < begin) {
            std::swap(sel.begin, sel.end);
        }
        return sel;
    }

    inline bool isIntersected(const P &sel) const {
        static_assert(std::is_base_of_v<QHexRegionObject<T, P>, P>);
        Q_ASSERT(isNormalized());
        return !(sel.end < begin || sel.begin > end);
    }

    inline bool canMerge(const P &sel) const {
        Q_ASSERT(isNormalized());
        if (end < sel.begin) {
            return !(next(end) < sel.begin);
        }
        if (sel.end < begin) {
            return !(next(sel.end) < begin);
        }
        return true;
    }

    inline bool hasSamePayload(const P &) const { return true; }

    inline bool intersect(const P &sel, QMutex *locker = nullptr) {
        static_assert(std::is_base_of_v<QHexRegionObject<T, P>, P>);
        Q_ASSERT(isNormalized());
        if (!isIntersected(sel)) {
            return false;
        }
        auto s = sel.normalized();
        if (locker) {
            locker->lock();
        }

        this->begin = qMax(this->begin, s.begin);
        this->end = qMin(this->end, s.end);

        if (locker) {
            locker->unlock();
        }
        return true;
    }

    inline bool operator<(const Super &item) const {
        return begin < item.begin;
    }
};

template <typename T, typename P>
class QHexRegionObjectList : public QVector<P> {
    static_assert(std::is_base_of_v<QHexRegionObject<T, P>, P>);

public:
    // The list is ordered by start, with disjoint inclusive intervals.
    inline qsizetype firstIntersectingIndex(const T &begin) const {
        const auto it = std::lower_bound(
            this->cbegin(), this->cend(), begin,
            [](const P &item, const T &value) { return item.end < value; });
        return it - this->cbegin();
    }

    inline void mergeRemove(const P &sel) {
        Q_ASSERT(sel.isNormalized());
        const auto first = firstIntersectingIndex(sel.begin);
        auto last = first;
        while (last < this->size() && this->at(last).begin <= sel.end) {
            ++last;
        }
        if (first != last) {
            replaceRange(first, last, sel, nullptr);
        }
    }

    inline void mergeAdd(const P &sel, QMutex *locker = nullptr) {
        Q_ASSERT(sel.isNormalized());
        const QMutexLocker lock(locker);
        if (this->isEmpty() || this->constLast().end < sel.begin) {
            if (!this->isEmpty() && this->constLast().hasSamePayload(sel) &&
                this->constLast().canMerge(sel)) {
                this->last().end = sel.end;
            } else {
                this->append(sel);
            }
            return;
        }

        auto first = firstIntersectingIndex(sel.begin);
        if (first > 0) {
            const auto &previous = this->at(first - 1);
            if (previous.hasSamePayload(sel) && previous.canMerge(sel)) {
                --first;
            }
        }

        auto merged = sel;
        auto last = first;
        while (last < this->size()) {
            const auto &item = this->at(last);
            const bool joins =
                item.hasSamePayload(sel) && item.canMerge(merged);
            if (item.begin > merged.end && !joins) {
                break;
            }
            if (joins) {
                merged.begin = qMin(item.begin, merged.begin);
                merged.end = qMax(item.end, merged.end);
            }
            ++last;
        }
        replaceRange(first, last, merged, &merged);
    }

private:
    inline void replaceRange(qsizetype first, qsizetype last, const P &removed,
                             const P *added) {
        QVarLengthArray<P, 3> fragments;
        if (first < last && this->at(first).begin < removed.begin) {
            auto left = this->at(first);
            left.end = P::prev(removed.begin);
            fragments.append(left);
        }
        if (added) {
            fragments.append(*added);
        }
        if (last > first && removed.end < this->at(last - 1).end) {
            auto right = this->at(last - 1);
            right.begin = P::next(removed.end);
            fragments.append(right);
        }
        this->remove(first, last - first);
        auto pos = this->begin() + first;
        for (const auto &fragment : std::as_const(fragments)) {
            pos = this->insert(pos, fragment) + 1;
        }
    }
};

#endif // QHEXREGIONOBJECT_H
