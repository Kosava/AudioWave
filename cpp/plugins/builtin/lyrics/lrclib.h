// cpp/plugins/builtin/lyrics/lrclib.h
// Klijent za LRCLIB (https://lrclib.net), besplatnu bazu tekstova pesama bez API ključa.
//
// - Za pesmu sa poznatim izvođačem, albumom i trajanjem prvo se pita /api/get (tačan pogodak),
//   a ako tog nema, /api/search; za radio (samo „Izvođač - Naslov“) odmah /api/search.
// - Od rezultata pretrage bira se onaj čiji se izvođač i naslov poklapaju i čije je trajanje
//   najbliže pesmi; sinhronizovan tekst ima prednost.
// - Novi upit prekida prethodni, a zakasneli odgovori se odbacuju.
#pragma once

#include <functional>
#include <optional>

#include <QJsonValue>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>

#include "lyrics/lrc.h"

class QNetworkAccessManager;
class QNetworkReply;

namespace aw::builtin {

inline const QString kLrclibServer = QStringLiteral("https://lrclib.net");
inline const QString kLrclibSource = QStringLiteral("lrclib.net");
inline constexpr int kLrclibTimeoutMs = 10000;
inline constexpr qint64 kLrclibMaxResponseBytes = 4 * 1024 * 1024;
inline constexpr double kDurationToleranceS = 4;

struct LyricsQuery {
    QString title;
    QString artist;
    QString album;
    std::optional<int> durationS;

    // Ključ za keš: ista pesma sa malo drugačijim zapisom daje isti ključ (kao u Python verziji).
    QString key() const;
    QString label() const;
    bool operator==(const LyricsQuery&) const = default;
};

QString normalizeTitle(const QString& text);
// „Izvođač - Naslov“ iz ICY naslova; reklame i džinglovi bez crtice se preskaču.
std::optional<LyricsQuery> queryFromStreamTitle(const QString& streamTitle);
// Ručna pretraga iz panela: „Izvođač - Naslov“ ili samo naslov.
std::optional<LyricsQuery> parseQueryText(const QString& text);
std::optional<Lyrics> recordLyrics(const QJsonValue& record);
// Najbolji rezultat pretrage za upit (nullopt ako nijedan ne odgovara).
std::optional<Lyrics> bestMatch(const QJsonValue& records, const LyricsQuery& query);

class LrclibClient : public QObject {
    Q_OBJECT

public:
    using Found = std::function<void(int number, const LyricsQuery&, const std::optional<Lyrics>&)>;   // nullopt = nema
    using Failed = std::function<void(int number, const LyricsQuery&, const QString& message)>;

    LrclibClient(QByteArray userAgent, const QString& server = {}, QObject* parent = nullptr);

    QString server() const { return server_; }
    void setServer(const QString& server);
    void close();
    void cancel();
    // Vraća broj upita (odgovor stiže preko onFound/onFailed sa tim brojem).
    int lookup(const LyricsQuery& query);
    int requests() const { return requests_; }

    Found onFound;
    Failed onFailed;

private:
    void search(int number, const LyricsQuery& query);
    void get(const QString& path, const QList<std::pair<QString, QString>>& params, int number,
             std::function<void(const std::optional<QJsonValue>&)> onJson, const LyricsQuery& query);
    void emitFound(int number, const LyricsQuery& query, const std::optional<Lyrics>& lyrics);

    QByteArray agent_;
    QString server_;
    QNetworkAccessManager* nam_ = nullptr;
    QPointer<QNetworkReply> reply_;
    int number_ = 0;
    bool closed_ = false;
    int requests_ = 0;
};

}  // namespace aw::builtin
