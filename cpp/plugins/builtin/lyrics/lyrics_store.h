// cpp/plugins/builtin/lyrics/lyrics_store.h
// Gde se tekst traži lokalno: fajl pored pesme (.lrc, pa .txt) i keš u data folderu plugina.
// Keš pamti i „nema teksta“ (7 dana), da se ista pesma ne traži na mreži pri svakom puštanju.
// Format keša je isti kao u Python verziji (sha1(ključ).json), pa se postojeći keš i dalje koristi.
#pragma once

#include <functional>
#include <optional>
#include <variant>

#include <QString>

#include "lyrics/lrc.h"

namespace aw::builtin {

inline constexpr double kLyricsMissTtlS = 7 * 24 * 3600;
inline constexpr int kLyricsMaxCacheFiles = 3000;
inline constexpr qint64 kMaxSidecarBytes = 1024 * 1024;

// Putanja lokalnog fajla (i za file:// URI); prazno za stream.
QString localSongPath(const QString& uri);
// Pesma.flac → Pesma.lrc (zamenjuje poslednji nastavak, kao Path.with_suffix).
QString sidecarPath(const QString& song, const QString& suffix = QStringLiteral(".lrc"));
std::optional<Lyrics> readSidecar(const QString& song);
// Upisuje .lrc pored pesme (atomski); ne prepisuje postojeći fajl. Baca std::runtime_error.
QString writeSidecar(const QString& song, const Lyrics& lyrics);

struct CacheMiss {};      // nema u kešu (ili je zapis zastareo)
struct KnownMissing {};   // poznato da teksta nema (svež zapis)
using CacheResult = std::variant<CacheMiss, KnownMissing, Lyrics>;

class LyricsCache {
public:
    explicit LyricsCache(QString directory);

    QString directory() const { return directory_; }
    QString fileFor(const QString& key) const;
    CacheResult get(const QString& key) const;
    void put(const QString& key, const std::optional<Lyrics>& lyrics);
    void forget(const QString& key);

    // Sat u sekundama (Unix vreme); testovi ga pomeraju.
    std::function<double()> now;

private:
    void prune();

    QString directory_;
};

}  // namespace aw::builtin
