// cpp/plugins/builtin/radio-finder/radio_api.cpp
#include "radio-finder/radio_api.h"

#include <algorithm>
#include <random>
#include <utility>

#include <QHostAddress>
#include <QHostInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QMap>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QUrl>

namespace aw::builtin {

namespace {

// izbor u prozoru → (order, reverse)
std::pair<QString, bool> orderFor(const QString& key) {
    if (key == u"clicks") return {QStringLiteral("clickcount"), true};
    if (key == u"name") return {QStringLiteral("name"), false};
    if (key == u"bitrate") return {QStringLiteral("bitrate"), true};
    return {QStringLiteral("votes"), true};
}

QString cleanServer(const QString& server) {
    QString value = server.trimmed();
    while (value.endsWith(u'/')) value.chop(1);
    return value;
}

}  // namespace

QString encodeQuery(const QueryParams& params) {
    QStringList parts;
    for (const auto& [key, value] : params) {
        auto encode = [](const QString& text) {
            return QString::fromLatin1(QUrl::toPercentEncoding(text, " ").replace(' ', '+'));
        };
        parts.append(encode(key) + u'=' + encode(value));
    }
    return parts.join(u'&');
}

QueryParams SearchQuery::params() const {
    const auto [orderName, reverse] = orderFor(order);
    QueryParams result{{QStringLiteral("order"), orderName},
                       {QStringLiteral("reverse"), reverse ? QStringLiteral("true") : QStringLiteral("false")},
                       {QStringLiteral("limit"), QString::number(limit)},
                       {QStringLiteral("offset"), QString::number(offset)},
                       {QStringLiteral("hidebroken"), hideBroken ? QStringLiteral("true") : QStringLiteral("false")}};
    const std::pair<QString, QString> filters[] = {{QStringLiteral("name"), name},
                                                   {QStringLiteral("tag"), tag},
                                                   {QStringLiteral("countrycode"), countrycode},
                                                   {QStringLiteral("codec"), codec}};
    for (const auto& [key, value] : filters) {
        if (!value.trimmed().isEmpty()) result.append({key, value.trimmed()});
    }
    return result;
}

QList<Country> parseCountries(const QJsonValue& document) {
    QMap<QString, Country> countries;
    for (const QJsonValue& value : document.toArray()) {
        if (!value.isObject()) continue;
        const QJsonObject raw = value.toObject();
        QJsonValue code = raw.value(u"iso_3166_1");
        if (!code.isString() || code.toString().isEmpty()) code = raw.value(u"countrycode");
        const QJsonValue name = raw.value(u"name");
        const QJsonValue count = raw.value(u"stationcount");
        if (!code.isString() || code.toString().trimmed().size() != 2 || !name.isString() ||
            name.toString().trimmed().isEmpty() || !count.isDouble() || count.toInt() <= 0) {
            continue;
        }
        const QString key = code.toString().trimmed().toUpper();
        const int previous = countries.contains(key) ? countries.value(key).stations : 0;
        countries.insert(key, {key, name.toString().trimmed(), count.toInt() + previous});
    }
    QList<Country> list = countries.values();
    std::stable_sort(list.begin(), list.end(), [](const Country& a, const Country& b) {
        return a.name.toCaseFolded() < b.name.toCaseFolded();
    });
    return list;
}

QList<Tag> parseTags(const QJsonValue& document) {
    QList<Tag> tags;
    for (const QJsonValue& value : document.toArray()) {
        const QJsonObject raw = value.toObject();
        if (!value.isObject() || !raw.value(u"name").isString() || !raw.value(u"stationcount").isDouble()) continue;
        const QString name = raw.value(u"name").toString().trimmed().toLower();
        const int count = raw.value(u"stationcount").toInt();
        if (!name.isEmpty() && name.size() <= 40 && count > 0) tags.append({name, count});
    }
    return tags;
}

// ---- klijent ---------------------------------------------------------------------------------

RadioBrowserClient::RadioBrowserClient(QByteArray userAgent, const QString& server, QObject* parent)
    : QObject(parent), agent_(std::move(userAgent)) {
    const QString clean = cleanServer(server);
    if (!clean.isEmpty()) servers_ = {clean};
    fixed_ = !servers_.isEmpty();
}

void RadioBrowserClient::setServer(const QString& server) {
    const QString clean = cleanServer(server);
    fixed_ = !clean.isEmpty();
    servers_ = clean.isEmpty() ? QStringList() : QStringList{clean};
    if (!clean.isEmpty()) emit serverChanged(clean);
}

void RadioBrowserClient::close() {
    closed_ = true;
    waiting_.clear();
    if (searchReply_) {
        QNetworkReply* reply = searchReply_;
        searchReply_ = nullptr;
        reply->abort();
    }
}

int RadioBrowserClient::search(const SearchQuery& query) {
    const int number = ++searchNumber_;
    if (searchReply_) {
        QNetworkReply* reply = searchReply_;
        searchReply_ = nullptr;
        reply->abort();
    }
    get(QStringLiteral("/json/stations/search"), query.params(),
        [this, number, query](const QJsonValue& document) {
            if (number == searchNumber_) emit stationsReady(number, parseStations(document), query);
        },
        [this, number](const QString& message) {
            if (number == searchNumber_) emit failed(number, message);
        },
        0,
        [this, number](QNetworkReply* reply) {
            if (number == searchNumber_) searchReply_ = reply;
        });
    return number;
}

void RadioBrowserClient::loadCountries() {
    get(QStringLiteral("/json/countries"), {{QStringLiteral("hidebroken"), QStringLiteral("true")}},
        [this](const QJsonValue& document) { emit countriesReady(parseCountries(document)); },
        [this](const QString& message) { emit failed(0, message); });
}

void RadioBrowserClient::loadTags(int limit) {
    get(QStringLiteral("/json/tags"),
        {{QStringLiteral("order"), QStringLiteral("stationcount")},
         {QStringLiteral("reverse"), QStringLiteral("true")},
         {QStringLiteral("limit"), QString::number(limit)},
         {QStringLiteral("hidebroken"), QStringLiteral("true")}},
        [this](const QJsonValue& document) { emit tagsReady(parseTags(document)); },
        [this](const QString& message) { emit failed(0, message); });
}

void RadioBrowserClient::countClick(const Station& station) {
    if (station.uuid.isEmpty() || station.uuid == station.url) return;
    get(QStringLiteral("/json/url/") + station.uuid, {}, [this](const QJsonValue&) { ++clicksSent_; }, [](const QString&) {});
}

// ---- serveri ---------------------------------------------------------------------------------

void RadioBrowserClient::withServers(std::function<void()> then) {
    if (!servers_.isEmpty()) {
        then();
        return;
    }
    waiting_.append(std::move(then));
    if (discovering_) return;
    discovering_ = true;
    found_.clear();
    QHostInfo::lookupHost(kRadioDiscoveryHost, this, [this](const QHostInfo& info) { onAddresses(info); });
    QTimer::singleShot(kRadioDiscoveryTimeoutMs, this, [this] { finishDiscovery(); });
}

void RadioBrowserClient::onAddresses(const QHostInfo& info) {
    if (closed_) return;
    QStringList addresses;
    if (info.error() == QHostInfo::NoError) {
        for (const QHostAddress& address : info.addresses()) addresses.append(address.toString());
    }
    if (addresses.isEmpty()) {
        finishDiscovery();
        return;
    }
    pendingLookups_ = static_cast<int>(addresses.size());
    for (const QString& address : addresses) {
        QHostInfo::lookupHost(address, this, [this](const QHostInfo& name) { onName(name); });
    }
}

void RadioBrowserClient::onName(const QHostInfo& info) {
    if (closed_) return;
    QString name = info.hostName().toLower();
    while (name.endsWith(u'.')) name.chop(1);
    if (name.endsWith(QStringLiteral(".api.radio-browser.info")) && !found_.contains(name)) found_.append(name);
    if (--pendingLookups_ <= 0) finishDiscovery();
}

void RadioBrowserClient::finishDiscovery() {
    if (!discovering_ || closed_) return;
    discovering_ = false;
    std::shuffle(found_.begin(), found_.end(), std::mt19937(std::random_device{}()));
    servers_.clear();
    for (const QString& name : found_) servers_.append(QStringLiteral("https://") + name);
    servers_.append(kRadioFallbackServer);
    emit serverChanged(server());
    const QList<std::function<void()>> waiting = std::exchange(waiting_, {});
    for (const auto& then : waiting) then();
}

void RadioBrowserClient::rotate() {
    if (servers_.size() > 1) {   // server nije odgovorio: sledeći put prvo probaj drugi
        servers_.append(servers_.takeFirst());
        emit serverChanged(server());
    }
}

// ---- zahtevi ---------------------------------------------------------------------------------

void RadioBrowserClient::get(const QString& path, const QueryParams& params, OnJson onJson, OnError onError, int attempt,
                             OnReply onReply) {
    withServers([this, path, params, onJson, onError, attempt, onReply] {
        if (closed_) return;
        const QString query = params.isEmpty() ? QString() : u'?' + encodeQuery(params);
        QNetworkRequest request(QUrl(server() + path + query, QUrl::StrictMode));
        request.setRawHeader("User-Agent", agent_);
        request.setRawHeader("Accept", "application/json");
        request.setTransferTimeout(kRadioTransferTimeoutMs);
        if (nam_ == nullptr) nam_ = new QNetworkAccessManager(this);
        QNetworkReply* reply = nam_->get(request);
        connect(reply, &QNetworkReply::downloadProgress, reply, [reply](qint64 received, qint64) {
            if (received > kRadioMaxResponseBytes) reply->abort();
        });
        connect(reply, &QNetworkReply::finished, this, [this, reply, path, params, onJson, onError, attempt, onReply] {
            finished(reply, path, params, onJson, onError, attempt, onReply);
        });
        if (onReply) onReply(reply);
    });
}

void RadioBrowserClient::finished(QNetworkReply* reply, const QString& path, const QueryParams& params,
                                  const OnJson& onJson, const OnError& onError, int attempt, const OnReply& onReply) {
    reply->deleteLater();
    if (searchReply_ == reply) searchReply_ = nullptr;
    if (closed_ || reply->error() == QNetworkReply::OperationCanceledError) return;   // nova pretraga je prekinula ovu
    const QVariant status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
    QString failure;
    if (reply->error() != QNetworkReply::NoError) {
        failure = reply->errorString();
    } else if (status.isValid() && status.toInt() >= 400) {
        failure = QStringLiteral("server returned HTTP %1").arg(status.toInt());
    }
    if (failure.isEmpty()) {
        QJsonParseError error{};
        const QJsonDocument document = QJsonDocument::fromJson(reply->readAll(), &error);
        if (error.error == QJsonParseError::NoError) {
            onJson(document.isArray() ? QJsonValue(document.array()) : QJsonValue(document.object()));
            return;
        }
        failure = QStringLiteral("server sent an invalid answer");
    }
    if (!fixed_ && attempt + 1 < servers_.size()) {
        rotate();
        get(path, params, onJson, onError, attempt + 1, onReply);
        return;
    }
    onError(failure);
}

}  // namespace aw::builtin
