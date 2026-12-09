// cpp/plugins/builtin/lyrics/lrc.h
// LRC format (sinhronizovani tekst): „[mm:ss.xx]tekst“, više oznaka u redu, [offset:±ms].
#pragma once

#include <QList>
#include <QString>
#include <QStringList>

namespace aw::builtin {

struct Lyrics {
    QStringList lines;
    QList<qint64> times;   // ms za svaki red; prazno = običan (nesinhronizovan) tekst
    QString source;        // npr. "lrclib.net" ili ime fajla
    bool instrumental = false;

    bool synced() const { return !times.isEmpty(); }
    // Indeks reda koji se peva u datom trenutku (-1 pre prvog).
    int lineAt(qint64 positionMs) const;
    QString toLrc() const;
    bool operator==(const Lyrics&) const = default;
};

// Sinhronizovan tekst ako ima vremenskih oznaka, inače običan tekst (prazni redovi ostaju).
Lyrics parseLrc(const QString& text, const QString& source = {});

// UTF-8 (sa ili bez BOM-a), inače Windows-1250 — stari .lrc fajlovi sa naših prostora.
QString decodeLyricsText(const QByteArray& data);

}  // namespace aw::builtin
