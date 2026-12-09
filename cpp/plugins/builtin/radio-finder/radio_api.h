// cpp/plugins/builtin/radio-finder/radio_api.h
// Klijent za Radio Browser API (https://api.radio-browser.info), potpuno asinhron.
//
// - Serveri se pronalaze preko DNS-a (all.api.radio-browser.info → IP adrese → imena), kako
//   preporučuje dokumentacija, i biraju nasumično; ako jedan ne odgovori, probaju se ostali. U
//   podešavanjima se može zadati sopstveni server.
// - Nova pretraga prekida prethodnu, a zakasneli odgovori se odbacuju.
// - Svako puštanje se prijavljuje (/json/url/<uuid>), što API traži jer tako rangira popularne stanice.
#pragma once

#include <functional>

#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>

#include "radio-finder/stations.h"

class QHostInfo;
class QNetworkAccessManager;
class QNetworkReply;

namespace aw::builtin {

inline const QString kRadioDiscoveryHost = QStringLiteral("all.api.radio-browser.info");
inline const QString kRadioFallbackServer = QStringLiteral("https://all.api.radio-browser.info");
inline constexpr int kRadioDiscoveryTimeoutMs = 4000;
inline constexpr int kRadioTransferTimeoutMs = 12000;
inline constexpr qint64 kRadioMaxResponseBytes = 16 * 1024 * 1024;
inline constexpr int kRadioPageSize = 100;

using QueryParams = QList<std::pair<QString, QString>>;

struct SearchQuery {
    QString name;
    QString tag;
    QString countrycode;
    QString codec;
    QString order = QStringLiteral("votes");   // "votes" | "clicks" | "name" | "bitrate"
    int offset = 0;
    int limit = kRadioPageSize;
    bool hideBroken = true;

    QueryParams params() const;
    bool operator==(const SearchQuery&) const = default;
};

struct Country {
    QString code;
    QString name;
    int stations = 0;
};

struct Tag {
    QString name;
    int stations = 0;
};

QList<Country> parseCountries(const QJsonValue& document);
QList<Tag> parseTags(const QJsonValue& document);
// Kao Pythonov urlencode (quote_plus).
QString encodeQuery(const QueryParams& params);

class RadioBrowserClient : public QObject {
    Q_OBJECT

public:
    RadioBrowserClient(QByteArray userAgent, const QString& server = {}, QObject* parent = nullptr);

    QString server() const { return servers_.value(0); }
    // Sopstveni server ("" = automatski izbor preko DNS-a).
    void setServer(const QString& server);
    // Plugin se gasi: prekida zahteve i ignoriše odgovore koji tek stižu (DNS, mreža).
    void close();

    int search(const SearchQuery& query);
    void loadCountries();
    void loadTags(int limit = 300);
    // Prijavljuje puštanje stanice (API to traži; utiče na listu najslušanijih).
    void countClick(const Station& station);
    int clicksSent() const { return clicksSent_; }

signals:
    void stationsReady(int number, const QList<aw::builtin::Station>& stations, const aw::builtin::SearchQuery& query);
    void countriesReady(const QList<aw::builtin::Country>& countries);
    void tagsReady(const QList<aw::builtin::Tag>& tags);
    void failed(int number, const QString& message);   // number 0 = liste zemalja i žanrova
    void serverChanged(const QString& server);

private:
    using OnJson = std::function<void(const QJsonValue&)>;
    using OnError = std::function<void(const QString&)>;
    using OnReply = std::function<void(QNetworkReply*)>;

    void withServers(std::function<void()> then);
    void onAddresses(const QHostInfo& info);
    void onName(const QHostInfo& info);
    void finishDiscovery();
    void rotate();
    void get(const QString& path, const QueryParams& params, OnJson onJson, OnError onError, int attempt = 0,
             OnReply onReply = {});
    void finished(QNetworkReply* reply, const QString& path, const QueryParams& params, const OnJson& onJson,
                  const OnError& onError, int attempt, const OnReply& onReply);

    QByteArray agent_;
    QNetworkAccessManager* nam_ = nullptr;   // pravi se pri prvom zahtevu (sporo: mreža, TLS)
    QStringList servers_;
    bool fixed_ = false;
    bool discovering_ = false;
    QList<std::function<void()>> waiting_;
    int pendingLookups_ = 0;
    QStringList found_;
    int searchNumber_ = 0;
    QPointer<QNetworkReply> searchReply_;
    bool closed_ = false;
    int clicksSent_ = 0;
};

}  // namespace aw::builtin

Q_DECLARE_METATYPE(aw::builtin::SearchQuery)
