// cpp/plugins/builtin/lyrics/lrclib.cpp
#include "lyrics/lrclib.h"

#include <cmath>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QUrl>

namespace aw::builtin {

namespace {

QString cleanServer(const QString& server) {
    QString value = server.trimmed();
    if (value.isEmpty()) value = kLrclibServer;
    while (value.endsWith(u'/')) value.chop(1);
    return value;
}

// Kao Pythonov urlencode (quote_plus): razmak = '+', sve ostalo osim „bezbednih“ znakova u %XX.
QString encodeQuery(const QList<std::pair<QString, QString>>& params) {
    QStringList parts;
    for (const auto& [key, value] : params) {
        auto encode = [](const QString& text) {
            return QString::fromLatin1(QUrl::toPercentEncoding(text, " ").replace(' ', '+'));
        };
        parts.append(encode(key) + u'=' + encode(value));
    }
    return parts.join(u'&');
}

}  // namespace

QString LyricsQuery::key() const {
    const QString duration = durationS && *durationS != 0 ? QString::number(*durationS) : QString();
    return normalizeTitle(artist) + u'|' + normalizeTitle(title) + u'|' + duration;
}

QString LyricsQuery::label() const {
    return artist.isEmpty() ? title : artist + QStringLiteral(" – ") + title;
}

QString normalizeTitle(const QString& raw) {
    static const QRegularExpression extras(
        QStringLiteral("\\s*[\\(\\[][^)\\]]*(remaster|version|edit|mix|live|mono|stereo)[^)\\]]*[\\)\\]]"),
        QRegularExpression::UseUnicodePropertiesOption);
    static const QRegularExpression nonWord(QStringLiteral("[^\\w]+"), QRegularExpression::UseUnicodePropertiesOption);
    const QString decomposed = raw.toCaseFolded().normalized(QString::NormalizationForm_KD);
    QString text;
    text.reserve(decomposed.size());
    for (const QChar ch : decomposed) {
        if (!ch.isMark()) text.append(ch);   // bez akcenata: „Café“ = „cafe“
    }
    text.remove(extras);
    text.replace(nonWord, QStringLiteral(" "));
    return text.trimmed();
}

std::optional<LyricsQuery> queryFromStreamTitle(const QString& streamTitle) {
    QString text = streamTitle.trimmed();
    while (!text.isEmpty() && (text.front() == u'\'' || text.front() == u'"')) text.remove(0, 1);
    while (!text.isEmpty() && (text.back() == u'\'' || text.back() == u'"')) text.chop(1);
    for (const QString& separator : {QStringLiteral(" - "), QStringLiteral(" – "), QStringLiteral(" — ")}) {
        const qsizetype at = text.indexOf(separator);
        if (at < 0) continue;
        const QString artist = text.left(at).trimmed();
        const QString title = text.mid(at + separator.size()).trimmed();
        if (!artist.isEmpty() && !title.isEmpty()) return LyricsQuery{title, artist, {}, {}};
    }
    return std::nullopt;
}

std::optional<LyricsQuery> parseQueryText(const QString& raw) {
    const QString text = raw.trimmed();
    if (text.isEmpty()) return std::nullopt;
    if (std::optional<LyricsQuery> query = queryFromStreamTitle(text)) return query;
    return LyricsQuery{text, {}, {}, {}};
}

std::optional<Lyrics> recordLyrics(const QJsonValue& value) {
    if (!value.isObject()) return std::nullopt;
    const QJsonObject record = value.toObject();
    if (record.value(u"instrumental") == QJsonValue(true)) {
        return Lyrics{{QStringLiteral("♪ Instrumental ♪")}, {}, kLrclibSource, true};
    }
    for (const char16_t* field : {u"syncedLyrics", u"plainLyrics"}) {
        const QJsonValue text = record.value(QStringView(field));
        if (text.isString() && !text.toString().trimmed().isEmpty()) {
            Lyrics lyrics = parseLrc(text.toString(), kLrclibSource);
            if (!lyrics.lines.isEmpty()) return lyrics;
        }
    }
    return std::nullopt;
}

std::optional<Lyrics> bestMatch(const QJsonValue& records, const LyricsQuery& query) {
    const QString wantTitle = normalizeTitle(query.title);
    const QString wantArtist = normalizeTitle(query.artist);
    std::optional<std::pair<double, Lyrics>> best;
    for (const QJsonValue& value : records.toArray()) {
        const std::optional<Lyrics> lyrics = recordLyrics(value);
        if (!lyrics) continue;
        const QJsonObject record = value.toObject();
        const QString title = normalizeTitle(record.value(u"trackName").toVariant().toString());
        const QString artist = normalizeTitle(record.value(u"artistName").toVariant().toString());
        if (!wantTitle.isEmpty() && title != wantTitle && !title.contains(wantTitle)) continue;
        if (!wantArtist.isEmpty() && artist != wantArtist && !artist.contains(wantArtist) && !wantArtist.contains(artist)) {
            continue;
        }
        double score = 0;
        const QJsonValue duration = record.value(u"duration");
        if (query.durationS && *query.durationS != 0 && duration.isDouble()) {
            const double difference = std::abs(duration.toDouble() - *query.durationS);
            if (difference > kDurationToleranceS) continue;
            score -= difference;
        }
        if (title == wantTitle) score += 2;
        if (lyrics->synced()) score += 3;
        if (!best || score > best->first) best = std::make_pair(score, *lyrics);   // prvi od jednakih, kao max()
    }
    if (!best) return std::nullopt;
    return best->second;
}

// ---- klijent ---------------------------------------------------------------------------------

LrclibClient::LrclibClient(QByteArray userAgent, const QString& server, QObject* parent)
    : QObject(parent), agent_(std::move(userAgent)), server_(cleanServer(server)) {}

void LrclibClient::setServer(const QString& server) {
    server_ = cleanServer(server);
}

void LrclibClient::close() {
    closed_ = true;
    cancel();
}

void LrclibClient::cancel() {
    ++number_;
    if (reply_) {
        QNetworkReply* reply = reply_;
        reply_ = nullptr;
        reply->abort();
    }
}

int LrclibClient::lookup(const LyricsQuery& query) {
    cancel();
    const int number = number_;
    const bool exact = !query.artist.isEmpty() && !query.album.isEmpty() && query.durationS && *query.durationS != 0;
    if (exact) {
        get(QStringLiteral("/api/get"),
            {{QStringLiteral("track_name"), query.title},
             {QStringLiteral("artist_name"), query.artist},
             {QStringLiteral("album_name"), query.album},
             {QStringLiteral("duration"), QString::number(*query.durationS)}},
            number,
            [this, number, query](const std::optional<QJsonValue>& document) {
                const std::optional<Lyrics> lyrics = document ? recordLyrics(*document) : std::nullopt;
                if (lyrics) {
                    emitFound(number, query, lyrics);
                } else {
                    search(number, query);
                }
            },
            query);
    } else {
        search(number, query);
    }
    return number;
}

void LrclibClient::search(int number, const LyricsQuery& query) {
    QList<std::pair<QString, QString>> params{{QStringLiteral("track_name"), query.title}};
    if (!query.artist.isEmpty()) params.append({QStringLiteral("artist_name"), query.artist});
    get(QStringLiteral("/api/search"), params, number,
        [this, number, query](const std::optional<QJsonValue>& document) {
            emitFound(number, query, document ? bestMatch(*document, query) : std::nullopt);
        },
        query);
}

void LrclibClient::emitFound(int number, const LyricsQuery& query, const std::optional<Lyrics>& lyrics) {
    if (onFound) onFound(number, query, lyrics);
}

void LrclibClient::get(const QString& path, const QList<std::pair<QString, QString>>& params, int number,
                       std::function<void(const std::optional<QJsonValue>&)> onJson, const LyricsQuery& query) {
    if (closed_ || number != number_) return;
    QNetworkRequest request(QUrl(server_ + path + u'?' + encodeQuery(params), QUrl::StrictMode));
    request.setRawHeader("User-Agent", agent_);
    request.setRawHeader("Accept", "application/json");
    request.setTransferTimeout(kLrclibTimeoutMs);
    if (nam_ == nullptr) nam_ = new QNetworkAccessManager(this);
    QNetworkReply* reply = nam_->get(request);
    reply_ = reply;
    ++requests_;
    connect(reply, &QNetworkReply::downloadProgress, reply, [reply](qint64 received, qint64) {
        if (received > kLrclibMaxResponseBytes) reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, number, onJson = std::move(onJson), query] {
        reply->deleteLater();
        if (reply_ == reply) reply_ = nullptr;
        if (closed_ || number != number_) return;
        const QVariant status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
        if (status.toInt() == 404) {
            onJson(std::nullopt);   // /api/get: te pesme nema
            return;
        }
        if (status.isValid() && status.toInt() >= 400) {
            if (onFailed) onFailed(number, query, QStringLiteral("the server answered with error %1").arg(status.toInt()));
            return;
        }
        if (reply->error() != QNetworkReply::NoError) {
            if (onFailed) onFailed(number, query, reply->errorString());
            return;
        }
        QJsonParseError error{};
        const QJsonDocument document = QJsonDocument::fromJson(reply->readAll(), &error);
        if (error.error != QJsonParseError::NoError) {
            if (onFailed) onFailed(number, query, QStringLiteral("server sent an invalid answer"));
            return;
        }
        onJson(document.isArray() ? QJsonValue(document.array()) : QJsonValue(document.object()));
    });
}

}  // namespace aw::builtin
