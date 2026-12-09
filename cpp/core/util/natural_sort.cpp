// cpp/core/util/natural_sort.cpp
#include "natural_sort.h"

#include <algorithm>

namespace aw {

namespace {

// Python `str.isdigit` za regex `\d`: sve Unicode decimalne cifre.
bool isDigit(QChar c) { return c.isDigit(); }

QString digitsValue(const QString& digits) {
    // Normalizuje i ne-ASCII cifre (npr. arapsko-indijske) u ASCII, pa skida vodeće nule.
    QString ascii;
    ascii.reserve(digits.size());
    for (QChar c : digits) ascii.append(QChar(u'0' + c.digitValue()));
    qsizetype i = 0;
    while (i < ascii.size() - 1 && ascii[i] == u'0') ++i;
    return ascii.mid(i);
}

std::strong_ordering compareNumbers(const QString& a, const QString& b) {
    if (a.size() != b.size()) return a.size() <=> b.size();
    const int c = QString::compare(a, b, Qt::CaseSensitive);
    return c < 0 ? std::strong_ordering::less : c > 0 ? std::strong_ordering::greater : std::strong_ordering::equal;
}

std::strong_ordering compareText(const QString& a, const QString& b) {
    // Python poredi stringove po kodnim tačkama; QString::compare poredi UTF-16 jedinice,
    // što je isto za sve osim surogatnih parova — ovde je to zanemarljivo.
    const int c = QString::compare(a, b, Qt::CaseSensitive);
    return c < 0 ? std::strong_ordering::less : c > 0 ? std::strong_ordering::greater : std::strong_ordering::equal;
}

}  // namespace

NaturalKey::NaturalKey(const QString& text) {
    // re.split(r"(\d+)", text.casefold()): uvek počinje i završava tekstom (može biti prazan).
    const QString folded = text.toCaseFolded();
    QString current;
    qsizetype i = 0;
    while (i < folded.size()) {
        if (isDigit(folded[i])) {
            parts_.append(current);
            current.clear();
            qsizetype j = i;
            while (j < folded.size() && isDigit(folded[j])) ++j;
            parts_.append(digitsValue(folded.mid(i, j - i)));
            i = j;
        } else {
            current.append(folded[i]);
            ++i;
        }
    }
    parts_.append(current);
}

std::strong_ordering NaturalKey::operator<=>(const NaturalKey& other) const {
    const qsizetype n = std::min(parts_.size(), other.parts_.size());
    for (qsizetype i = 0; i < n; ++i) {
        const auto order = (i % 2) ? compareNumbers(parts_[i], other.parts_[i])
                                   : compareText(parts_[i], other.parts_[i]);
        if (order != std::strong_ordering::equal) return order;
    }
    return parts_.size() <=> other.parts_.size();
}

NaturalKey naturalKey(const QString& text) { return NaturalKey(text); }

bool naturalLess(const QString& a, const QString& b) { return NaturalKey(a) < NaturalKey(b); }

}  // namespace aw
