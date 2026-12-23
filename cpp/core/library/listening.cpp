#include "library/listening.h"

#include <algorithm>
#include <QDateTime>
#include <QFile>
#include <QJsonDocument>
#include <QSet>
#include <QSaveFile>
#include <QFileInfo>
#include <QDir>

namespace aw {
namespace {
constexpr int limit = 1000;
QJsonObject metadata(const Track& track) {
    return {{QStringLiteral("uri"), track.uri}, {QStringLiteral("title"), track.title},
            {QStringLiteral("artist"), track.artist}, {QStringLiteral("album"), track.album},
            {QStringLiteral("albumArtist"), track.albumArtist}};
}
}

Listening::Listening(QString path) : path_(std::move(path)) {
    QFile file(path_);
    if (!file.exists()) return;
    readable_ = false;
    if (!file.open(QIODevice::ReadOnly)) {
        error_ = file.errorString();
        return;
    }
    const auto root = QJsonDocument::fromJson(file.readAll()).object();
    if (root.value(QStringLiteral("schema")).toInt() != 1 || !root.value(QStringLiteral("marks")).isObject() ||
        !root.value(QStringLiteral("events")).isArray()) {
        error_ = QStringLiteral("Cannot read listening data. Original file preserved.");
        return;
    }
    marks_ = root.value(QStringLiteral("marks")).toObject();
    events_ = root.value(QStringLiteral("events")).toArray();
    rules_ = root.value(QStringLiteral("rules")).toArray();
    indexEvents();
    readable_ = true;
}

bool Listening::save(QJsonObject marks, QJsonArray events) {
    if (!readable_) return false;
    const QJsonObject root{{QStringLiteral("schema"), 1}, {QStringLiteral("marks"), marks},
                           {QStringLiteral("events"), events}, {QStringLiteral("rules"), rules_}};
    const auto bytes = QJsonDocument(root).toJson(QJsonDocument::Compact);
    QDir().mkpath(QFileInfo(path_).absolutePath());
    QSaveFile file(path_);
    if (!file.open(QIODevice::WriteOnly) ||
#ifndef _WIN32
        !file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner) ||
#endif
        file.write(bytes) != bytes.size() || !file.commit()) {
        error_ = file.errorString();
        return false;
    }
    marks_ = std::move(marks);
    if (events != events_) {
        events_ = std::move(events);
        indexEvents();
    }
    error_.clear();
    return true;
}

bool Listening::record(const Track& track) {
    if (track.uri.isEmpty()) return false;
    auto event = metadata(track);
    event.insert(QStringLiteral("time"), QDateTime::currentMSecsSinceEpoch());
    auto next = events_;
    next.prepend(event);
    while (next.size() > limit) next.removeLast();
    return save(marks_, next);
}

bool Listening::mark(const Track& track, bool favorite, int rating) {
    if (track.uri.isEmpty() || rating < 0 || rating > 5) return false;
    auto marks = marks_;
    if (!favorite && !rating) marks.remove(track.uri);
    else {
        auto item = metadata(track);
        item.insert(QStringLiteral("favorite"), favorite);
        item.insert(QStringLiteral("rating"), rating);
        marks.insert(track.uri, item);
    }
    return save(marks, events_);
}

bool Listening::clearHistory() { return save(marks_, {}); }

void Listening::indexEvents() {
    index_.clear();
    for (const auto event : events_) {
        const auto obj = event.toObject();
        auto& stat = index_[obj.value(QStringLiteral("uri")).toString()];
        if (!stat.plays++) stat.last = obj.value(QStringLiteral("time")).toInteger();
    }
}

ListeningStats Listening::stats(const QString& uri) const {
    auto result = index_.value(uri);
    const auto mark = marks_.value(uri).toObject();
    result.rating = std::clamp(mark.value(QStringLiteral("rating")).toInt(), 0, 5);
    result.favorite = mark.value(QStringLiteral("favorite")).toBool();
    return result;
}

bool Listening::removeEvent(int index) {
    if (index < 0 || index >= events_.size()) return false;
    auto next = events_;
    next.removeAt(index);
    return save(marks_, next);
}

QList<SmartRule> Listening::rules() const {
    QList<SmartRule> out;
    for (const auto value : rules_) {
        const auto obj = value.toObject();
        out.append({obj.value(QStringLiteral("name")).toString(), obj.value(QStringLiteral("text")).toString(),
                    obj.value(QStringLiteral("rating")).toInt(), obj.value(QStringLiteral("plays")).toInt(),
                    obj.value(QStringLiteral("favorites")).toBool(), obj.value(QStringLiteral("source")).toInt()});
    }
    return out;
}

bool Listening::setRule(int index, const SmartRule& rule) {
    if (index < 0 || index > rules_.size() || rule.name.trimmed().isEmpty()) return false;
    const QJsonObject obj{{QStringLiteral("name"), rule.name.trimmed()}, {QStringLiteral("text"), rule.text.trimmed()},
                          {QStringLiteral("rating"), rule.rating}, {QStringLiteral("plays"), rule.plays},
                          {QStringLiteral("favorites"), rule.favorites}, {QStringLiteral("source"), rule.source}};
    const auto old = rules_;
    if (index == rules_.size()) rules_.append(obj);
    else rules_.replace(index, obj);
    if (save(marks_, events_)) return true;
    rules_ = old;
    return false;
}

bool Listening::removeRule(int index) {
    if (index < 0 || index >= rules_.size()) return false;
    const auto old = rules_;
    rules_.removeAt(index);
    if (save(marks_, events_)) return true;
    rules_ = old;
    return false;
}

QList<ListeningItem> Listening::items(Page page, const SmartRule& rule) const {
    QList<ListeningItem> out;
    QSet<QString> seen;
    auto append = [&](const QJsonObject& obj, int eventIndex) {
        const auto uri = obj.value(QStringLiteral("uri")).toString();
        if (uri.isEmpty() || (page != History && page != Home && seen.contains(uri))) return;
        const auto stat = stats(uri);
        const int rating = stat.rating;
        const bool favorite = stat.favorite;
        if ((page == Favorites && !favorite) || (page == TopRated && rating < 4)) return;
        auto t = Track::fromUri(uri);
        if (page == Radio && !t->isStream()) return;
        t->title = obj.value(QStringLiteral("title")).toString();
        t->artist = obj.value(QStringLiteral("artist")).toString();
        t->album = obj.value(QStringLiteral("album")).toString();
        t->albumArtist = obj.value(QStringLiteral("albumArtist")).toString();
        if (page == Custom) {
            if (rating < rule.rating || stat.plays < rule.plays || (rule.favorites && !favorite)) return;
            if ((rule.source == 1 && t->isStream()) || (rule.source == 2 && !t->isStream())) return;
            if (!rule.text.isEmpty() && !(t->displayTitle() + u' ' + t->artist + u' ' + t->album).contains(rule.text, Qt::CaseInsensitive)) return;
        }
        QString key = uri;
        if (page == Home && !t->isStream() && !t->album.isEmpty())
            key = (t->albumArtist.isEmpty() ? t->artist : t->albumArtist) + QChar::Null + t->album;
        if (page != History && seen.contains(key)) return;
        if (page != History) seen.insert(key);
        out.append({t, obj.value(QStringLiteral("time")).toInteger(), stat.plays, rating, favorite, eventIndex});
    };
    for (int i = 0; i < events_.size(); ++i) {
        append(events_.at(i).toObject(), i);
        if (page == Home && out.size() == 24) break;
    }
    if (page == Favorites || page == TopRated || page == Custom)
        for (const auto mark : marks_) append(mark.toObject(), -1);
    if (page == TopRated || page == MostPlayed) {
        std::stable_sort(out.begin(), out.end(), [page](const auto& a, const auto& b) {
            return page == TopRated ? a.rating > b.rating : a.plays > b.plays;
        });
    }
    if (page == MostPlayed && out.size() > 50) out.resize(50);
    return out;
}
}  // namespace aw
