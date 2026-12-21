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

#include "search.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <iterator>
#include <limits>
#include <optional>
#include <tuple>
#include <type_traits>
#include <utility>

#include <QCryptographicHash>
#include <QDataStream>
#include <QIODevice>
#include <QMap>
#include <QRegularExpression>
#include <QStringConverter>
#include <QtEndian>

namespace {
using namespace WingHex;
constexpr int PatternLimit = 65536;
constexpr int TextLimit = 1024 * 1024;
constexpr int BlockSize = 65536;

struct Atom {
    int first = 1, last = 1;
    unsigned char value = 0, mask = 0;
    QList<Atom> children;
    int minimum = 1, maximum = 1;
};

class Parser {
public:
    explicit Parser(QStringView input) : m_input(input) {}

    SearchValidation validation;

    QList<Atom> parse(int depth = 0) {
        QList<Atom> result;
        int minimum = 0, maximum = 0;
        while (validation.message.isEmpty()) {
            spaces();
            if (m_pos == m_input.size() || (depth && peek() == ')')) {
                break;
            }
            const auto start = m_pos;
            Atom atom;
            if (take('(')) {
                if (depth >= 32) {
                    fail(Search::tr("Groups are nested too deeply"));
                    break;
                }
                atom.children = parse(depth + 1);
                atom.minimum = validation.minimum;
                atom.maximum = validation.maximum;
                if (!take(')')) {
                    fail(Search::tr("Expected a closing parenthesis"));
                    break;
                }
            } else {
                for (int i = 0; i < 2; ++i) {
                    atom.value <<= 4;
                    atom.mask <<= 4;
                    if (take('?')) {
                        continue;
                    }
                    const auto c = peek().toUpper().unicode();
                    if (c >= '0' && c <= '9') {
                        atom.value |= c - '0';
                    } else if (c >= 'A' && c <= 'F') {
                        atom.value |= c - 'A' + 10;
                    } else {
                        fail(Search::tr("Expected a hexadecimal digit or ?"));
                        return {};
                    }
                    atom.mask |= 15;
                    ++m_pos;
                }
            }
            spaces();
            if (take('{')) {
                atom.first = number();
                atom.last = atom.first;
                if (take(',')) {
                    atom.last = number();
                }
                if (!take('}') || atom.last < atom.first) {
                    fail(Search::tr("Invalid repetition range"));
                    break;
                }
            }
            if (atom.last &&
                atom.maximum > (PatternLimit - maximum) / atom.last) {
                m_pos = start;
                fail(Search::tr("A match cannot exceed 65536 bytes"));
                break;
            }
            minimum += atom.minimum * atom.first;
            maximum += atom.maximum * atom.last;
            if (atom.last && atom.maximum) {
                result.append(std::move(atom));
            }
        }
        if (!depth && !minimum) {
            fail(Search::tr("The pattern must consume at least one byte"));
        }
        if (depth && result.isEmpty()) {
            fail(Search::tr("Empty group"));
        }
        validation.minimum = minimum;
        validation.maximum = maximum;
        return result;
    }

private:
    QChar peek() const {
        return m_pos < m_input.size() ? m_input[m_pos] : QChar();
    }

    bool take(char c) {
        if (peek() == QLatin1Char(c)) {
            ++m_pos;
            return true;
        }
        return false;
    }

    void spaces() {
        while (peek().isSpace()) {
            ++m_pos;
        }
    }

    void fail(const QString &message) {
        if (validation.message.isEmpty()) {
            validation.message = message;
            validation.position = m_pos;
        }
    }

    int number() {
        const auto start = m_pos;
        int n = 0;
        while (peek() >= '0' && peek() <= '9') {
            n = n * 10 + peek().unicode() - '0';
            ++m_pos;
            if (n > PatternLimit) {
                fail(Search::tr("Repetition count exceeds 65536"));
                return 0;
            }
        }
        if (start == m_pos) {
            fail(Search::tr("Expected a repetition count"));
        }
        return n;
    }

    QStringView m_input;
    qsizetype m_pos = 0;
};

// Thompson byte and split instructions. Optional copies branch directly
// to the end of the repetition; no expansion of combinations is needed.
struct Instruction {
    int skip = 0;
    unsigned char value = 0, mask = 0;
};

class Machine {
public:
    QByteArray values, masks;

public:
    bool compile(const QList<Atom> &atoms, bool fixed) {
        for (const auto &a : atoms) {
            QList<int> splits;
            for (int i = 0; i < a.last; ++i) {
                if (i >= a.first) {
                    splits.append(m_code.size());
                    m_code.append(Instruction{});
                }
                if (a.children.isEmpty()) {
                    if (fixed) {
                        values.append(char(a.value));
                        masks.append(char(a.mask));
                    } else {
                        m_code.append(Instruction{0, a.value, a.mask});
                    }
                } else if (!compile(a.children, fixed)) {
                    return false;
                }
                if (m_code.size() > 4 * PatternLimit) {
                    return false;
                }
            }
            for (const auto &s : std::as_const(splits)) {
                m_code[s].skip = m_code.size();
            }
        }
        return true;
    }

    int shortest(QByteArrayView input, const QHexReadSession &session) {
        const auto &first = m_code.constFirst();
        if (!first.skip && (input.front() & first.mask) != first.value) {
            return 0;
        }
        if (m_seen.isEmpty()) {
            m_seen.resize(m_code.size() + 1);
        }
        m_active.clear();
        advance();
        add(0, m_active);
        int len = 0;
        for (const auto &byte : input) {
            ++len;
            m_next.clear();
            advance();
            for (const auto &state : std::as_const(m_active)) {
                const auto &op = m_code.at(state);
                if ((byte & op.mask) == op.value && add(state + 1, m_next)) {
                    return len;
                }
            }
            if (m_next.isEmpty() ||
                ((m_next.size() > 128 || (len & 255) == 0) &&
                 session.isCancelled())) {
                break;
            }
            m_active.swap(m_next);
        }
        return 0;
    }

private:
    void advance() {
        if (++m_stamp == 0) {
            m_seen.fill(0);
            ++m_stamp;
        }
    }

    bool add(int state, QList<int> &dest) {
        m_work.clear();
        m_work.append(state);
        while (!m_work.isEmpty()) {
            const auto p = m_work.takeLast();
            if (p == m_code.size()) {
                return true;
            }
            if (m_seen[p] == m_stamp) {
                continue;
            }
            m_seen[p] = m_stamp;
            const auto skip = m_code.at(p).skip;
            if (skip) {
                m_work.append(skip);
                m_work.append(p + 1);
            } else {
                dest.append(p);
            }
        }
        return false;
    }

    QList<Instruction> m_code;
    QList<int> m_active, m_next, m_work;
    QList<quint32> m_seen;
    quint32 m_stamp = 0;
};

struct EncodedText {
    QByteArray bytes;
    SearchValidation validation;
};

EncodedText sequence(const StringQuery &q) {
    SearchValidation v;
    const auto encoding =
        QStringConverter::encodingForName(q.encoding.toLatin1());
    if (!encoding) {
        v.message = Search::tr("Unknown encoding");
        return {{}, v};
    }
    QStringEncoder encoder(*encoding, QStringConverter::Flag::Stateless);
    QByteArray bytes;
    QString part;
    for (qsizetype i = 0; i < q.text.size(); ++i) {
        auto c = q.text[i];
        if (!q.escapes || c != '\\') {
            part += c;
            continue;
        }
        v.position = i;
        if (++i == q.text.size()) {
            v.message = Search::tr("Incomplete escape");
            return {{}, v};
        }
        c = q.text[i];
        switch (c.unicode()) {
        case 'n':
            part += '\n';
            break;
        case 'r':
            part += '\r';
            break;
        case 't':
            part += '\t';
            break;
        case '0':
            part += QChar::Null;
            break;
        case '\\':
            part += c;
            break;
        case 'x':
        case 'u': {
            const int digits = c == 'x' ? 2 : 4;
            ushort value = 0;
            for (int j = 0; j < digits; ++j) {
                const auto d =
                    ++i < q.text.size() ? q.text[i].toUpper().unicode() : 0;
                if (d >= '0' && d <= '9') {
                    value = value * 16 + d - '0';
                } else if (d >= 'A' && d <= 'F') {
                    value = value * 16 + d - 'A' + 10;
                } else {
                    v.message = Search::tr("Invalid hexadecimal escape");
                    return {{}, v};
                }
            }
            if (digits == 2) {
                bytes += encoder(part);
                part.clear();
                bytes += char(value);
            } else {
                part += QChar(value);
            }
            break;
        }
        default:
            v.message = Search::tr("Unknown escape sequence");
            return {{}, v};
        }
    }
    bytes += encoder(part);
    if (encoder.hasError()) {
        v.message = Search::tr("Text cannot be represented in this encoding");
    }
    if (bytes.isEmpty()) {
        v.message = Search::tr("Enter text to find");
    }
    return {std::move(bytes), v};
}

template <typename T>
std::optional<T> parseNumber(const QString &s) {
    bool ok = false;
    if constexpr (std::is_floating_point_v<T>) {
        const auto x = s.toDouble(&ok);
        if (ok && std::isfinite(x) &&
            std::abs(x) <= std::numeric_limits<T>::max()) {
            return T(x);
        }
    } else if constexpr (std::is_signed_v<T>) {
        const auto n = s.toLongLong(&ok, 0);
        if (ok && n >= std::numeric_limits<T>::min() &&
            n <= std::numeric_limits<T>::max()) {
            return T(n);
        }
    } else {
        const auto n = s.toULongLong(&ok, 0);
        if (ok && n <= std::numeric_limits<T>::max()) {
            return T(n);
        }
    }
    return std::nullopt;
}

struct NumericFilter {
    bool aligned = false;
    int width = 0;
    qint64 stride = 1;
    std::function<QString(const char *)> match;

    template <typename T>
    bool setup(const NumericQuery &q) {
        const auto minimum = parseNumber<T>(q.minimum);
        const auto maximum =
            q.maximum.isEmpty() ? minimum : parseNumber<T>(q.maximum);
        if (!minimum || !maximum || *minimum > *maximum) {
            return false;
        }
        width = sizeof(T);
        stride = q.stride == SearchStride::Byte      ? 1
                 : q.stride == SearchStride::Aligned ? width
                                                     : q.step;
        match = [low = *minimum, high = *maximum,
                 big = q.bigEndian](const char *p) -> QString {
            using Bits = typename QIntegerForSize<sizeof(T)>::Unsigned;
            const Bits bits =
                big ? qFromBigEndian<Bits>(p) : qFromLittleEndian<Bits>(p);
            T value;
            std::memcpy(&value, &bits, sizeof(T));
            if (!(value >= low && value <= high)) {
                return {};
            }
            if constexpr (std::is_floating_point_v<T>) {
                return QString::number(value, 'g',
                                       std::numeric_limits<T>::max_digits10);
            } else {
                return QString::number(value);
            }
        };
        return stride > 0;
    }

    bool init(const NumericQuery &q) {
        aligned = q.stride == SearchStride::Aligned;
        if (q.stride < SearchStride::Byte || q.stride > SearchStride::Custom) {
            return false;
        }
        switch (q.type) {
        case SearchNumber::Int8:
            return setup<qint8>(q);
        case SearchNumber::UInt8:
            return setup<quint8>(q);
        case SearchNumber::Int16:
            return setup<qint16>(q);
        case SearchNumber::UInt16:
            return setup<quint16>(q);
        case SearchNumber::Int32:
            return setup<qint32>(q);
        case SearchNumber::UInt32:
            return setup<quint32>(q);
        case SearchNumber::Int64:
            return setup<qint64>(q);
        case SearchNumber::UInt64:
            return setup<quint64>(q);
        case SearchNumber::Float32:
            return setup<float>(q);
        case SearchNumber::Float64:
            return setup<double>(q);
        }
        return false;
    }
};

struct Plan {
    SearchValidation check;
    Machine machine;
    int required = -1;
    NumericFilter number;
    QRegularExpression regex;
    int encodings = 0, categories = 0, minimumLength = 0;
    bool terminated = false;
    RegexMode mode = RegexMode::Contains;
    qint64 begin = 0, end = 0;
    int limit = 0;
    QString cursor;
    QByteArray key;

    explicit Plan(const SearchPattern &pattern) {
        QDataStream stream(&key, QIODevice::WriteOnly);
        stream << int(pattern.index());
        std::visit(
            [&](const auto &q) {
                begin = q.begin;
                end = q.end;
                limit = q.limit;
                cursor = q.cursor;
                stream << qint64(begin) << qint64(end);
                prepare(q, stream);
            },
            pattern);
    }

    void prepare(const BinaryPatternQuery &q, QDataStream &stream) {
        stream << q.pattern;
        Parser parser(q.pattern);
        const auto atoms = parser.parse();
        // A mandatory literal missing from the whole block rules out every
        // start in it, even when it follows a long variable wildcard run.
        for (const auto &atom : atoms) {
            if (atom.first && atom.mask == 255) {
                required = atom.value;
            }
        }
        check = parser.validation;
        if (check.message.isEmpty() &&
            !machine.compile(atoms, check.minimum == check.maximum)) {
            check.message = Search::tr("Pattern is too complex");
        }
    }

    void prepare(const StringQuery &q, QDataStream &stream) {
        stream << q.text << q.encoding << q.escapes;
        auto encoded = sequence(q);
        machine.values = std::move(encoded.bytes);
        check = encoded.validation;
    }

    void prepare(const NumericQuery &q, QDataStream &stream) {
        stream << int(q.type) << q.minimum << q.maximum << q.bigEndian
               << int(q.stride) << qint64(q.step);
        if (!number.init(q)) {
            check.message = Search::tr("Invalid number, range or step");
        }
    }

    template <class Q>
    void prepare(const Q &q, QDataStream &stream) {
        encodings = q.encodings;
        categories = q.categories;
        minimumLength = q.minimumLength;
        terminated = q.nullTerminated;
        stream << encodings << categories << minimumLength << terminated;
        if (!encodings || (encodings & ~AllSearchEncodings) || !categories ||
            (categories & ~AllSearchCharacters) || minimumLength < 1 ||
            minimumLength > TextLimit) {
            check.message = Search::tr(
                "Select encodings and characters and check the minimum length");
            return;
        }
        if constexpr (std::is_same_v<Q, RegexQuery>) {
            mode = q.mode;
            stream << q.pattern << int(mode);
            if (q.pattern.isEmpty() || mode < RegexMode::Contains ||
                mode > RegexMode::Extract) {
                check.message = Search::tr("Enter a regular expression");
                return;
            }
            regex.setPattern(
                mode == RegexMode::Full
                    ? QRegularExpression::anchoredPattern(q.pattern)
                    : q.pattern);
            if (!regex.isValid()) {
                const QRegularExpression original(q.pattern);
                check.position = original.patternErrorOffset();
                check.message =
                    check.position < 0
                        ? Search::tr("Invalid regular expression")
                        : Search::tr(
                              "Invalid regular expression at position %1")
                              .arg(check.position + 1);
                return;
            }
        }
    }
};

int category(char32_t cp) {
    if (QChar::isSpace(cp)) {
        return int(SearchCharacter::Space);
    }
    if (!QChar::isPrint(cp)) {
        return 0;
    }
    if (QChar::isUpper(cp)) {
        return int(SearchCharacter::Upper);
    }
    if (QChar::isLower(cp)) {
        return int(SearchCharacter::Lower);
    }
    if (QChar::isLetter(cp) || QChar::isMark(cp)) {
        return int(SearchCharacter::OtherLetter);
    }
    if (QChar::isNumber(cp)) {
        return int(SearchCharacter::Number);
    }
    if (QChar::isPunct(cp)) {
        return int(SearchCharacter::Punctuation);
    }
    return int(SearchCharacter::Symbol);
}

struct Scalar {
    char32_t cp;
    int size;
};

Scalar decode(QByteArrayView bytes, int encoding) {
    const auto p = bytes.data();
    const auto first = uchar(*p);
    if (encoding == int(SearchEncoding::Ascii)) {
        return {first < 128 ? char32_t(first) : char32_t(0x110000), 1};
    }
    if (encoding == int(SearchEncoding::Utf8)) {
        if (first < 128) {
            return {first, 1};
        }
        const int count = first < 0xc2 || first > 0xf4 ? 0
                          : first < 0xe0               ? 2
                          : first < 0xf0               ? 3
                                                       : 4;
        if (!count || bytes.size() < count) {
            return {0x110000, 1};
        }
        char32_t cp = first & (127 >> count);
        for (int i = 1; i < count; ++i) {
            if ((p[i] & 0xc0) != 0x80) {
                return {0x110000, 1};
            }
            cp = (cp << 6) | (p[i] & 63);
        }
        if ((count == 3 && cp < 0x800) || (count == 4 && cp < 0x10000) ||
            cp > 0x10ffff || QChar::isSurrogate(cp)) {
            return {0x110000, 1};
        }
        return {cp, count};
    }
    if (bytes.size() < 2) {
        return {0x110000, 1};
    }
    const auto word = [encoding](const char *s) {
        return encoding == int(SearchEncoding::Utf16LE)
                   ? qFromLittleEndian<quint16>(s)
                   : qFromBigEndian<quint16>(s);
    };
    const auto u = word(p);
    if (QChar::isHighSurrogate(u) && bytes.size() >= 4 &&
        QChar::isLowSurrogate(word(p + 2))) {
        return {QChar::surrogateToUcs4(u, word(p + 2)), 4};
    }
    return {QChar::isSurrogate(u) ? char32_t(0x110000) : char32_t(u), 2};
}

// Each encoding is scanned independently. Retain only the first page plus
// one lookahead, ordered by file position, span and decoded content.
struct Key {
    qint64 offset = 0, length = 0;
    QByteArray digest;

    bool operator<(const Key &rhs) const {
        return std::tie(offset, length, digest) <
               std::tie(rhs.offset, rhs.length, rhs.digest);
    }
};

QByteArray digest(QByteArrayView input) {
    return QCryptographicHash::hash(input, QCryptographicHash::Sha256);
}

class Scanner {
public:
    Scanner(Plan &plan, const QHexReadSession &session, QIODevice &device)
        : m_plan(plan), m_session(session), m_device(device) {}

    SearchPage page;

    bool resume(const QUuid &identity) {
        QDataStream stream(&m_plan.key, QIODevice::Append);
        stream << identity << m_session.revision() << m_session.length();
        m_signature = digest(m_plan.key);
        if (m_plan.cursor.isEmpty()) {
            return true;
        }
        if (m_plan.cursor.size() > 256) {
            return false;
        }
        auto token = QByteArray::fromHex(m_plan.cursor.toLatin1());
        if (token.toHex() != m_plan.cursor.toLatin1() || token.size() < 48) {
            return false;
        }
        const auto checksum = token.last(32);
        token.chop(32);
        if (digest(QByteArray(m_signature + token)) != checksum) {
            return false;
        }
        QDataStream data(token);
        data >> m_resume.offset >> m_resume.length;
        m_resume.digest = token.mid(16);
        return data.status() == QDataStream::Ok &&
               m_resume.offset >= m_plan.begin && m_resume.offset < m_plan.end;
    }

    void finish() {
        if (m_results.size() > m_plan.limit) {
            const auto key = m_results.lastKey();
            QByteArray token;
            QDataStream data(&token, QIODevice::WriteOnly);
            data << key.offset << key.length;
            token += key.digest;
            token += digest(QByteArray(m_signature + token));
            page.nextCursor = QString::fromLatin1(token.toHex());
            m_results.remove(key);
        }
        page.matches = m_results.values();
        page.error = SearchError::Success;
    }

    bool scan(SearchRange range) {
        const auto first = std::max(range.begin, m_resume.offset);
        if (first >= range.end || fullBefore(first)) {
            return true;
        }
        if (m_plan.encodings) {
            for (int bit = 1; bit <= 8; bit *= 2) {
                if (!(m_plan.encodings & bit)) {
                    continue;
                }
                for (int shift = 0; shift < (bit >= 4 ? 2 : 1); ++shift) {
                    if (!strings(range, bit, shift)) {
                        return false;
                    }
                }
            }
            return true;
        }
        const auto &machine = m_plan.machine;
        if (!machine.values.isEmpty()) {
            const auto found = m_session.findAll(
                first, range.end, machine.values, machine.masks,
                !machine.masks.isEmpty(), m_plan.limit + 1);
            if (found.error != QHexReadError::None) {
                return false;
            }
            for (const auto &offset : found.offsets) {
                record(offset, machine.values.size());
            }
            return true;
        }
        const auto &number = m_plan.number;
        const int width = number.width ? number.width : m_plan.check.maximum;
        const int minimum = number.width ? number.width : m_plan.check.minimum;
        qint64 pos = first;
        if (number.width) {
            const auto origin = number.aligned ? 0 : range.begin;
            const auto rem = (pos - origin) % number.stride;
            if (rem) {
                const auto delta = number.stride - rem;
                if (range.end - pos <= delta) {
                    return true;
                }
                pos += delta;
            }
        }
        while (range.end - pos >= minimum && !fullBefore(pos)) {
            const auto block = pos;
            const auto count = std::min<qint64>(BlockSize, range.end - block);
            const auto bytes = read(
                block, std::min<qint64>(range.end - block, count + width - 1));
            if (bytes.isEmpty()) {
                return false;
            }
            if (m_plan.required >= 0 &&
                !bytes.contains(char(m_plan.required))) {
                pos += count;
                continue;
            }
            while (pos - block < count && range.end - pos >= minimum) {
                if (m_session.isCancelled()) {
                    return false;
                }
                const auto input = QByteArrayView(bytes).sliced(pos - block);
                if (number.width) {
                    auto value = number.match(input.data());
                    if (!value.isEmpty()) {
                        record(pos, width, 0, value);
                    }
                } else {
                    const auto length = m_plan.machine.shortest(
                        input.first(std::min<qsizetype>(width, input.size())),
                        m_session);
                    if (length) {
                        record(pos, length);
                    }
                }
                if (m_results.size() > m_plan.limit ||
                    number.stride >= range.end - pos) {
                    return true;
                }
                pos += number.stride;
            }
        }
        return true;
    }

private:
    QByteArray read(qint64 pos, qint64 size) {
        if (m_session.isCancelled() || !m_device.seek(pos)) {
            return {};
        }
        const auto bytes = m_device.read(size);
        return bytes.size() == size ? bytes : QByteArray{};
    }

    bool fullBefore(qint64 pos) const {
        return m_results.size() > m_plan.limit &&
               m_results.lastKey().offset < pos;
    }

    void record(qint64 pos, qint64 width, int encoding = 0,
                QStringView text = {}) {
        if (pos < m_resume.offset || fullBefore(pos)) {
            return;
        }
        Key key{pos, width, {}};
        if (encoding) {
            key.digest = digest(QByteArrayView(
                reinterpret_cast<const char *>(text.data()), text.size() * 2));
        }
        if (key < m_resume) {
            return;
        }
        auto &match = m_results[key];
        match.offset = pos;
        match.length = width;
        match.encodings |= encoding;
        match.value = text.left(256).toString();
        if (text.size() > 256) {
            if (match.value.back().isHighSurrogate()) {
                match.value.chop(1);
            }
            match.value += QChar(0x2026);
        }
        if (m_results.size() > m_plan.limit + 1) {
            m_results.erase(std::prev(m_results.end()));
        }
    }

    void filter(qint64 start, int encoding, const QString &text,
                const QList<int> &positions) {
        if (m_plan.regex.pattern().isEmpty() ||
            m_plan.mode != RegexMode::Extract) {
            if (m_plan.regex.pattern().isEmpty() ||
                m_plan.regex.match(text).hasMatch()) {
                record(start, positions.last(), encoding, text);
            }
            return;
        }
        auto matches = m_plan.regex.globalMatch(text);
        while (matches.hasNext() && !m_session.isCancelled()) {
            const auto match = matches.next();
            const auto a = positions.at(match.capturedStart());
            const auto b = positions.at(match.capturedEnd());
            if (fullBefore(start + a)) {
                break;
            }
            if (b > a) {
                record(start + a, b - a, encoding, match.capturedView());
            }
        }
    }

    bool strings(SearchRange range, int encoding, int shift) {
        // Reconstruct a possible in-progress string when a page ends inside it.
        qint64 pos = std::max(range.begin, m_resume.offset - TextLimit - 4);
        if (encoding >= 4 && ((pos - range.begin) & 1) != shift) {
            ++pos;
        }
        qint64 start = pos;
        bool oversized = false;
        QString text;
        QList<int> positions;
        int count = 0;
        while (pos < range.end) {
            const auto base = pos;
            const auto bytes =
                read(base, std::min<qint64>(range.end - base, BlockSize + 3));
            if (bytes.isEmpty()) {
                return false;
            }
            while (pos - base < BlockSize && pos < range.end) {
                if (fullBefore(start)) {
                    return true;
                }
                const auto scalar =
                    decode(QByteArrayView(bytes).sliced(pos - base), encoding);
                if (scalar.cp <= 0x10ffff &&
                    (category(scalar.cp) & m_plan.categories)) {
                    if (pos - start + scalar.size > TextLimit) {
                        oversized = true;
                    }
                    if (!oversized) {
                        ++count;
                        positions.append(int(pos - start));
                        if (scalar.cp > 0xffff) {
                            positions.append(int(pos - start));
                        }
                        text += QChar::fromUcs4(scalar.cp);
                    }
                } else {
                    if (oversized) {
                        if (pos >= m_resume.offset) {
                            ++page.skipped;
                        }
                    } else if (count >= m_plan.minimumLength &&
                               (!m_plan.terminated || scalar.cp == 0)) {
                        positions.append(int(pos - start));
                        filter(start, encoding, text, positions);
                    }
                    count = 0;
                    oversized = false;
                    text.resize(0);
                    positions.resize(0);
                    start = pos + scalar.size;
                }
                pos += scalar.size;
            }
        }
        if (oversized) {
            ++page.skipped;
        } else if (!m_plan.terminated && count >= m_plan.minimumLength) {
            positions.append(int(pos - start));
            filter(start, encoding, text, positions);
        }
        return true;
    }

    Plan &m_plan;
    const QHexReadSession &m_session;
    QIODevice &m_device;
    QMap<Key, SearchMatch> m_results;
    Key m_resume;
    QByteArray m_signature;
};
} // namespace

SearchValidation Search::validate(const SearchPattern &pattern) {
    return Plan(pattern).check;
}

WingHex::SearchPage Search::run(const QHexReadSession &session,
                                const SearchPattern &pattern,
                                const QUuid &identity,
                                const QList<SearchRange> &ranges) {
    SearchPage failure;
    if (session.isCancelled()) {
        failure.error = SearchError::Cancelled;
        return failure;
    }
    if (!session.sourceUnchanged()) {
        failure.error = SearchError::SourceChanged;
        return failure;
    }
    Plan plan(pattern);
    if (plan.end == -1) {
        plan.end = session.length();
    }
    if (!plan.check.message.isEmpty() || plan.limit < 1 ||
        plan.limit > QHEXVIEW_FIND_LIMIT || plan.begin < 0 ||
        plan.end < plan.begin || plan.end > session.length()) {
        failure.error = SearchError::InvalidQuery;
        failure.message = plan.check.message.isEmpty()
                              ? tr("Invalid search range or page size")
                              : plan.check.message;
        failure.errorOffset = plan.check.position;
        return failure;
    }
    auto device = session.createDevice();
    if (!device.device) {
        failure.error = SearchError::ReadFailed;
        return failure;
    }
    Scanner scanner(plan, session, *device.device);
    if (!scanner.resume(identity)) {
        failure.error = SearchError::InvalidCursor;
        return failure;
    }
    auto regions = ranges;
    if (regions.isEmpty()) {
        regions.append(SearchRange{plan.begin, plan.end});
    }
    std::sort(regions.begin(), regions.end(),
              [](const SearchRange &a, const SearchRange &b) {
                  return a.begin < b.begin;
              });
    for (const auto &range : std::as_const(regions)) {
        if (range.begin < 0 || range.end < range.begin ||
            range.end > session.length()) {
            failure.error = SearchError::InvalidQuery;
            return failure;
        }
        if (!scanner.scan(range) || session.isCancelled()) {
            failure.error = session.isCancelled() ? SearchError::Cancelled
                                                  : SearchError::ReadFailed;
            return failure;
        }
    }
    if (!session.sourceUnchanged()) {
        failure.error = SearchError::SourceChanged;
        return failure;
    }
    scanner.finish();
    return scanner.page;
}

QStringList Search::encodingNames(int mask) {
    QStringList names;
    if (mask & int(SearchEncoding::Ascii)) {
        names << QStringLiteral("ASCII");
    }
    if (mask & int(SearchEncoding::Utf8)) {
        names << QStringLiteral("UTF-8");
    }
    if (mask & int(SearchEncoding::Utf16LE)) {
        names << QStringLiteral("UTF-16LE");
    }
    if (mask & int(SearchEncoding::Utf16BE)) {
        names << QStringLiteral("UTF-16BE");
    }
    return names;
}

QString Search::modeName(const SearchPattern &pattern) {
    static const QStringList names = {
        QStringLiteral("strings"), QStringLiteral("string"),
        QStringLiteral("regex"), QStringLiteral("pattern"),
        QStringLiteral("numeric")};
    return names.at(pattern.index());
}

QString Search::expression(const SearchPattern &pattern) {
    return std::visit(
        [](const auto &q) -> QString {
            using T = std::decay_t<decltype(q)>;
            if constexpr (std::is_same_v<T, StringsQuery>) {
                return {};
            } else if constexpr (std::is_same_v<T, StringQuery>) {
                return q.text;
            } else if constexpr (std::is_same_v<T, NumericQuery>) {
                return q.maximum.isEmpty()
                           ? q.minimum
                           : q.minimum + QStringLiteral("..") + q.maximum;
            } else {
                return q.pattern;
            }
        },
        pattern);
}
