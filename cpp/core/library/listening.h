#pragma once

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include "model/track.h"

namespace aw {

struct ListeningStats {
    int plays = 0;
    qint64 last = 0;
    int rating = 0;
    bool favorite = false;
};

struct SmartRule {
    QString name;
    QString text;
    int rating = 0;
    int plays = 0;
    bool favorites = false;
    int source = 0;  // 0 sve, 1 fajlovi, 2 radio
};

struct ListeningItem {
    TrackPtr track;
    qint64 time;
    int plays;
    int rating;
    bool favorite;
    int eventIndex = -1;
};

class Listening {
public:
    enum Page { Home, History, Favorites, TopRated, MostPlayed, Radio, Custom };
    explicit Listening(QString path);
    bool record(const Track& track);
    bool mark(const Track& track, bool favorite, int rating);
    bool clearHistory();
    bool removeEvent(int index);
    ListeningStats stats(const QString& uri) const;
    QList<SmartRule> rules() const;
    bool setRule(int index, const SmartRule& rule);
    bool removeRule(int index);
    QList<ListeningItem> items(Page page, const SmartRule& rule = {}) const;
    QString error() const { return error_; }

private:
    bool save(QJsonObject marks, QJsonArray events);
    void indexEvents();
    QHash<QString, ListeningStats> index_;
    QJsonArray rules_;
    QString path_;
    QString error_;
    bool readable_ = true;
    QJsonObject marks_;
    QJsonArray events_;
};

}  // namespace aw
