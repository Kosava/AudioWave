#pragma once
#include <QDialog>
#include <QElapsedTimer>
#include <QMap>
#include <QNetworkAccessManager>
#include <QTimer>
#include "playback/playlist_player.h"

class QCheckBox;
class QLabel;
class QLineEdit;
namespace aw {
class PlayerBar;
struct ServiceUrls {
    QString last = QStringLiteral("https://ws.audioscrobbler.com/2.0/");
    QString listen = QStringLiteral("https://api.listenbrainz.org/1/submit-listens");
    QString search = QStringLiteral("https://musicbrainz.org/ws/2/recording/");
    QString art = QStringLiteral("https://coverartarchive.org/release/");
};

struct Listen {
    QString artist, title, album;
    qint64 timestamp = 0;
    qint64 duration = 0;
    bool radio = false;
    bool eligible(qint64 played) const;
};

class MusicServices : public QDialog {
    Q_OBJECT
public:
    MusicServices(PlaylistPlayer* player, PlayerBar* bar, QWidget* parent, ServiceUrls urls = {});
    void submit(const Listen& listen);
signals:
    void authorizationRequested(const QUrl& url);
private:
    void startTrack();
    void tick();
    void findCover();
    void authenticate(bool finish);
    QNetworkReply* lastRequest(QMap<QString, QString> params, const QString& key, const QString& secret);
    void watchSubmission(QNetworkReply* reply, bool last);
    PlaylistPlayer* player_;
    PlayerBar* bar_;
    ServiceUrls urls_;
    QNetworkAccessManager manager_;
    QLineEdit *apiKey_, *secret_, *listenToken_;
    QCheckBox *lastEnabled_, *listenEnabled_, *artEnabled_;
    QLabel *lastStatus_, *listenStatus_, *artStatus_;
    QString token_, session_, key_, sharedSecret_, listenKey_;
    Listen now_;
    QTimer timer_, artTimer_;
    QElapsedTimer elapsed_, lastSearch_;
    quint64 generation_ = 0;
    qint64 played_ = 0;
    bool sent_ = false;
    bool disconnected_ = false;
};
}
