#include "music_services.h"
#include "player/player_bar.h"
#include <QCheckBox>
#include <QCryptographicHash>
#include <QDateTime>

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QNetworkReply>
#include <QPushButton>
#include <QUrlQuery>
#include <QUuid>
#include <QVBoxLayout>

namespace aw {
namespace {
QNetworkRequest request(const QUrl& url, bool follow = false) {
    QNetworkRequest r(url);
    r.setTransferTimeout(15000);
    r.setRawHeader("User-Agent", "AudioWave/" AW_VERSION " (https://github.com/Kosava/AudioWave)");
    r.setAttribute(QNetworkRequest::RedirectPolicyAttribute, follow ? QNetworkRequest::NoLessSafeRedirectPolicy
                                                                    : QNetworkRequest::ManualRedirectPolicy);
    return r;
}
void limitSize(QNetworkReply* reply, qint64 max) {
    QObject::connect(reply, &QNetworkReply::downloadProgress, reply, [reply, max](qint64 received, qint64 total) {
        if (received > max || total > max) reply->abort();
    });
}
QString quote(QString value) {
    value.replace(QStringLiteral("\\"), QStringLiteral("\\\\"));
    value.replace(QStringLiteral("\""), QStringLiteral("\\\""));
    return u'"' + value + u'"';
}
}

bool Listen::eligible(qint64 played) const {
    if (artist.isEmpty() || title.isEmpty()) return false;
    if (radio) return played >= 240000;
    return duration > 30000 && played >= std::min<qint64>(240000, (duration + 1) / 2);
}

MusicServices::MusicServices(PlaylistPlayer* player, PlayerBar* bar, QWidget* parent, ServiceUrls urls)
    : QDialog(parent), player_(player), bar_(bar), urls_(std::move(urls)) {
    setWindowTitle(tr("Music services"));
    setMinimumWidth(470);
    auto* layout = new QVBoxLayout(this);
    auto* text = new QLabel(tr("Optional services for this session. Scrobbling sends artist, song, album and listening time. Credentials stay in memory until you disconnect or quit."));
    text->setWordWrap(true);
    layout->addWidget(text);
    auto* last = new QGroupBox(tr("Last.fm"));
    layout->addWidget(last);
    auto* form = new QFormLayout(last);
    apiKey_ = new QLineEdit;
    secret_ = new QLineEdit;
    apiKey_->setObjectName(QStringLiteral("lastApiKey"));
    secret_->setObjectName(QStringLiteral("lastSecret"));
    secret_->setEchoMode(QLineEdit::Password);
    form->addRow(tr("API key"), apiKey_);
    form->addRow(tr("Shared secret"), secret_);
    auto* authorize = new QPushButton(tr("1. Authorize in browser"));
    auto* complete = new QPushButton(tr("2. Finish sign-in"));
    authorize->setObjectName(QStringLiteral("lastAuthorize"));
    complete->setObjectName(QStringLiteral("lastComplete"));
    form->addRow(authorize, complete);
    lastEnabled_ = new QCheckBox(tr("Scrobble to Last.fm"));
    lastEnabled_->setObjectName(QStringLiteral("lastEnabled"));
    lastEnabled_->setEnabled(false);
    lastStatus_ = new QLabel(tr("Use your own Last.fm API application."));
    form->addRow(lastEnabled_, lastStatus_);
    connect(authorize, &QPushButton::clicked, this, [this] { authenticate(false); });
    connect(complete, &QPushButton::clicked, this, [this] { authenticate(true); });
    auto* lb = new QGroupBox(tr("ListenBrainz"));
    layout->addWidget(lb);
    auto* lbForm = new QFormLayout(lb);
    listenToken_ = new QLineEdit;
    listenToken_->setObjectName(QStringLiteral("listenToken"));
    listenToken_->setEchoMode(QLineEdit::Password);
    lbForm->addRow(tr("User token"), listenToken_);
    listenEnabled_ = new QCheckBox(tr("Submit listens"));
    listenEnabled_->setObjectName(QStringLiteral("listenEnabled"));
    listenStatus_ = new QLabel(tr("Off"));
    lbForm->addRow(listenEnabled_, listenStatus_);
    connect(listenEnabled_, &QCheckBox::toggled, this, [this](bool on) {
        listenKey_ = on ? listenToken_->text().trimmed() : QString();
        if (on && (listenKey_.isEmpty() || listenKey_.contains(u'\n') || listenKey_.contains(u'\r'))) {
            listenEnabled_->setChecked(false);
            listenStatus_->setText(tr("Enter your token first."));
            return;
        }
        listenToken_->setEnabled(!on);
        listenStatus_->setText(on ? tr("Ready") : tr("Off"));
    });
    artEnabled_ = new QCheckBox(tr("Look up missing covers with MusicBrainz and Cover Art Archive"));
    artEnabled_->setObjectName(QStringLiteral("onlineArtwork"));
    layout->addWidget(artEnabled_);
    artStatus_ = new QLabel(tr("Sends artist and title when enabled. Audio files are unchanged."));
    layout->addWidget(artStatus_);
    artTimer_.setSingleShot(true);
    connect(&artTimer_, &QTimer::timeout, this, &MusicServices::findCover);
    connect(artEnabled_, &QCheckBox::toggled, this, [this](bool on) {
        ++generation_;
        if (on) artTimer_.start(400);
        else { artTimer_.stop(); artStatus_->setText(tr("Off")); }
    });
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    auto* reset = buttons->addButton(tr("Disconnect services"), QDialogButtonBox::ResetRole);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(reset, &QPushButton::clicked, this, [this] {
        for (auto* reply : manager_.findChildren<QNetworkReply*>()) reply->abort();
        lastEnabled_->setChecked(false);
        lastEnabled_->setEnabled(false);
        listenEnabled_->setChecked(false);
        artEnabled_->setChecked(false);
        apiKey_->clear();
        secret_->clear();
        listenToken_->clear();
        token_.clear();
        session_.clear();
        key_.clear();
        sharedSecret_.clear();
        lastStatus_->setText(tr("Disconnected"));
    });
    auto* c = player_->controller();
    connect(c, &PlaybackController::trackChanged, this, [this] { disconnected_ = false; startTrack(); });
    connect(c, &PlaybackController::streamTitleChanged, this, [this] { startTrack(); });
    connect(c, &PlaybackController::stateChanged, this, [this](PlaybackState state) {
        elapsed_.restart();
        if (state == PlaybackState::Playing) timer_.start(500);
        else timer_.stop();
        if (state == PlaybackState::Stopped) { ++generation_; now_ = {}; }
    });
    connect(c, &PlaybackController::reconnecting, this, [this](int attempt, const QString&) {
        disconnected_ = attempt != 0;
        elapsed_.restart();
    });
    connect(&timer_, &QTimer::timeout, this, &MusicServices::tick);
}

void MusicServices::startTrack() {
    ++generation_;
    now_ = {};
    played_ = 0;
    sent_ = false;
    elapsed_.start();
    const auto* c = player_->controller();
    const auto& info = c->track();
    if (!info) return;
    now_.timestamp = QDateTime::currentSecsSinceEpoch();
    now_.duration = info->durationMs;
    now_.radio = info->uri.contains(QStringLiteral("://"));
    if (now_.radio) {
        const auto title = c->streamTitle();
        const auto dash = title.indexOf(QStringLiteral(" - "));
        if (dash <= 0) return;
        now_.artist = title.left(dash).trimmed();
        now_.title = title.mid(dash + 3).trimmed();
    } else {
        now_.artist = info->tags.artist;
        now_.title = info->tags.title;
        now_.album = info->tags.album;
        const auto current = player_->current();
        if (current && current->second.track->uri == info->uri) {
            const auto& t = *current->second.track;
            if (now_.artist.isEmpty()) now_.artist = t.artist;
            if (now_.title.isEmpty()) now_.title = t.title;
            if (now_.album.isEmpty()) now_.album = t.album;
        }
    }
    if (artEnabled_->isChecked()) artTimer_.start(600);
}

void MusicServices::tick() {
    const auto delta = elapsed_.restart();
    if (disconnected_ || sent_ || delta > 3000) return;
    if (now_.duration <= 0 && !now_.radio) now_.duration = player_->controller()->duration();
    played_ += delta;
    if (now_.eligible(played_)) {
        sent_ = true;
        submit(now_);
    }
}

QNetworkReply* MusicServices::lastRequest(QMap<QString, QString> params, const QString& key, const QString& secret) {
    params.insert(QStringLiteral("api_key"), key);
    QByteArray signature, body;
    for (auto it = params.cbegin(); it != params.cend(); ++it) {
        signature += it.key().toUtf8() + it.value().toUtf8();
        body += QUrl::toPercentEncoding(it.key()) + '=' + QUrl::toPercentEncoding(it.value()) + '&';
    }
    body += "format=json&api_sig=" + QCryptographicHash::hash(signature + secret.toUtf8(), QCryptographicHash::Md5).toHex();
    QNetworkReply* reply;
    if (params.value(QStringLiteral("method")).startsWith(QStringLiteral("auth."))) {
        QUrl url(urls_.last);
        url.setQuery(QString::fromLatin1(body), QUrl::StrictMode);
        reply = manager_.get(request(url));
    } else {
        auto r = request(QUrl(urls_.last));
        r.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
        reply = manager_.post(r, body);
    }
    limitSize(reply, 512 * 1024);
    return reply;
}

void MusicServices::authenticate(bool finish) {
    const auto key = apiKey_->text().trimmed();
    const auto secret = secret_->text().trimmed();
    if (key.isEmpty() || secret.isEmpty() || (finish && token_.isEmpty())) {
        lastStatus_->setText(tr("Enter keys and authorize first."));
        return;
    }
    QMap<QString, QString> params;
    params.insert(QStringLiteral("method"), finish ? QStringLiteral("auth.getSession") : QStringLiteral("auth.getToken"));
    if (finish) params.insert(QStringLiteral("token"), token_);
    auto* reply = lastRequest(params, key, secret);
    lastStatus_->setText(tr("Connecting…"));
    connect(reply, &QNetworkReply::finished, this, [this, reply, key, secret, finish] {
        reply->deleteLater();
        const auto result = QJsonDocument::fromJson(reply->readAll()).object();
        if (reply->error() != QNetworkReply::NoError || result.contains(QStringLiteral("error"))) {
            lastStatus_->setText(tr("Sign-in failed. Check keys and access."));
            return;
        }
        if (!finish) {
            token_ = result.value(u"token").toString();
            if (token_.isEmpty()) { lastStatus_->setText(tr("No token received")); return; }
            QUrl url(QStringLiteral("https://www.last.fm/api/auth/"));
            QUrlQuery query;
            query.addQueryItem(QStringLiteral("api_key"), key);
            query.addQueryItem(QStringLiteral("token"), token_);
            url.setQuery(query);
            emit authorizationRequested(url);
            lastStatus_->setText(tr("Approve, then finish sign-in."));
        } else {
            session_ = result.value(u"session").toObject().value(u"key").toString();
            key_ = key;
            sharedSecret_ = secret;
            lastEnabled_->setEnabled(!session_.isEmpty());
            lastEnabled_->setChecked(!session_.isEmpty());
            lastStatus_->setText(session_.isEmpty() ? tr("No session received") : tr("Connected"));
        }
    });
}

void MusicServices::submit(const Listen& listen) {
    if (lastEnabled_->isChecked() && !session_.isEmpty()) {
        QMap<QString, QString> params{{QStringLiteral("method"), QStringLiteral("track.scrobble")},
            {QStringLiteral("sk"), session_}, {QStringLiteral("artist"), listen.artist},
            {QStringLiteral("track"), listen.title}, {QStringLiteral("timestamp"), QString::number(listen.timestamp)},
            {QStringLiteral("chosenByUser"), QString::number(!listen.radio)}};
        if (!listen.album.isEmpty()) params.insert(QStringLiteral("album"), listen.album);
        watchSubmission(lastRequest(params, key_, sharedSecret_), true);
    }
    if (listenEnabled_->isChecked() && !listenKey_.isEmpty()) {
        QJsonObject tags{{QStringLiteral("artist_name"), listen.artist}, {QStringLiteral("track_name"), listen.title}};
        if (!listen.album.isEmpty()) tags.insert(QStringLiteral("release_name"), listen.album);
        const QJsonObject item{{QStringLiteral("listened_at"), listen.timestamp}, {QStringLiteral("track_metadata"), tags}};
        const QJsonObject body{{QStringLiteral("listen_type"), QStringLiteral("single")},
                               {QStringLiteral("payload"), QJsonArray{item}}};
        auto r = request(QUrl(urls_.listen));
        r.setRawHeader("Authorization", "Token " + listenKey_.toUtf8());
        r.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
        auto* reply = manager_.post(r, QJsonDocument(body).toJson(QJsonDocument::Compact));
        limitSize(reply, 512 * 1024);
        watchSubmission(reply, false);
    }
}

void MusicServices::watchSubmission(QNetworkReply* reply, bool last) {
    connect(reply, &QNetworkReply::finished, this, [this, reply, last] {
        reply->deleteLater();
        const auto obj = QJsonDocument::fromJson(reply->readAll()).object();
        const bool ok = reply->error() == QNetworkReply::NoError &&
            (last ? obj.value(u"scrobbles").toObject().value(u"@attr").toObject().value(u"accepted").toVariant().toInt() > 0
                  : obj.value(u"status").toString() == u"ok");
        (last ? lastStatus_ : listenStatus_)->setText(ok ? tr("Last listen submitted") : tr("Submission failed or ignored"));
    });
}

void MusicServices::findCover() {
    if (!artEnabled_->isChecked() || now_.artist.isEmpty() || now_.title.isEmpty() || !bar_->coverLabel->isHidden()) return;
    if (lastSearch_.isValid() && lastSearch_.elapsed() < 1200) {
        artTimer_.start(1200 - static_cast<int>(lastSearch_.elapsed()));
        return;
    }
    lastSearch_.start();
    const auto current = generation_;
    QUrl url(urls_.search);
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("query"), QStringLiteral("artist:") + quote(now_.artist) +
                       QStringLiteral(" AND recording:") + quote(now_.title));
    query.addQueryItem(QStringLiteral("fmt"), QStringLiteral("json"));
    query.addQueryItem(QStringLiteral("limit"), QStringLiteral("3"));
    url.setQuery(query);
    artStatus_->setText(tr("Looking up artwork…"));
    auto* search = manager_.get(request(url));
    limitSize(search, 4 * 1024 * 1024);
    connect(search, &QNetworkReply::finished, this, [this, current, search] {
        search->deleteLater();
        if (generation_ != current) return;
        const auto entries = QJsonDocument::fromJson(search->readAll()).object().value(u"recordings").toArray();
        QString id;
        for (const auto entry : entries) {
            const auto releases = entry.toObject().value(u"releases").toArray();
            for (const auto value : releases) {
                const auto release = value.toObject();
                if (!now_.album.isEmpty() && release.value(u"title").toString().compare(now_.album, Qt::CaseInsensitive)) continue;
                const QUuid uuid(release.value(u"id").toString());
                if (!uuid.isNull()) { id = uuid.toString(QUuid::WithoutBraces); break; }
            }
            if (!id.isEmpty()) break;
        }
        if (id.isEmpty()) {
            artStatus_->setText(search->error() == QNetworkReply::NoError ? tr("No matching release") : tr("MusicBrainz unavailable"));
            return;
        }
        auto* image = manager_.get(request(QUrl(urls_.art + id + QStringLiteral("/front-250")), true));
        limitSize(image, 3 * 1024 * 1024);
        connect(image, &QNetworkReply::finished, this, [this, current, image] {
            image->deleteLater();
            if (generation_ != current || !bar_->coverLabel->isHidden()) return;
            const auto bytes = image->readAll();
            QImage cover;
            if (image->error() == QNetworkReply::NoError && bytes.size() <= 3 * 1024 * 1024)
                cover = QImage::fromData(bytes);
            if (!cover.isNull()) bar_->showOnlineCover(cover);
            artStatus_->setText(cover.isNull() ? tr("No artwork available") : tr("Showing artwork from Cover Art Archive"));
        });
    });
}
}
