// cpp/core/util/natural_sort.h
// Prirodno sortiranje teksta: '2 Intro' dolazi pre '10 Outro', bez obzira na velika i mala slova.
#pragma once

#include <compare>

#include <QList>
#include <QString>

namespace aw {

// Ključ za sortiranje: delovi naizmenično idu tekst/broj (kao Python `natural_key`).
// Brojevi se čuvaju kao cifre bez vodećih nula, pa se porede po dužini, pa leksički —
// bez prekoračenja i za vrlo dugačke brojeve.
class NaturalKey {
public:
    NaturalKey() = default;
    explicit NaturalKey(const QString& text);

    bool empty() const { return parts_.isEmpty(); }
    qsizetype size() const { return parts_.size(); }

    std::strong_ordering operator<=>(const NaturalKey& other) const;
    bool operator==(const NaturalKey& other) const { return parts_ == other.parts_; }

private:
    QList<QString> parts_;   // parni indeksi: tekst (casefold), neparni: broj (cifre bez vodećih nula)
};

NaturalKey naturalKey(const QString& text);

// Poređenje stringova po prirodnom redosledu (za std::sort / QCollator zamenu).
bool naturalLess(const QString& a, const QString& b);

}  // namespace aw
