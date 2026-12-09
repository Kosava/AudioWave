// cpp/gui/integration/mpris.cpp
#include "integration/mpris.h"

#include <unistd.h>

#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QLoggingCategory>
#include <QUrl>

namespace aw {

Q_LOGGING_CATEGORY(lcMpris, "audiowave.plugins.mpris")

namespace {

QString statusFor(const QString& state) {
    if (state == u"playing" || state == u"opening") return QStringLiteral("Playing");
    if (state == u"paused") return QStringLiteral("Paused");
    return QStringLiteral("Stopped");
}

QString loopToMpris(const QString& repeat) {
    if (repeat == u"track") return QStringLiteral("Track");
    if (repeat == u"playlist") return QStringLiteral("Playlist");
    return QStringLiteral("None");
}

QString loopFromMpris(const QString& loop) {
    if (loop == u"None") return QStringLiteral("off");
    if (loop == u"Track") return QStringLiteral("track");
    if (loop == u"Playlist") return QStringLiteral("playlist");
    return {};
}

QString netloc(const QString& uri) { return QUrl(uri).authority(); }

}  // namespace

QString fileUrl(const QString& path) {
    return QStringLiteral("file://") + QString::fromLatin1(QUrl::toPercentEncoding(path, "/"));
}

QString folderCoverUrl(const QString& uri) {
    if (uri.contains(QStringLiteral("://")) && !uri.startsWith(QStringLiteral("file://"))) return {};
    const QString path = uri.startsWith(QStringLiteral("file://")) ? QUrl(uri).path() : uri;
    QHash<QString, QString> names;
    for (const QFileInfo& info : QDir(QFileInfo(path).path()).entryInfoList(QDir::Files | QDir::Hidden)) {
        names.insert(info.fileName().toLower(), info.absoluteFilePath());
    }
    for (const char* stem : {"cover", "folder", "front", "album", "albumart"}) {
        for (const char* extension : {".jpg", ".jpeg", ".png", ".webp"}) {
            const QString found = names.value(QString::fromLatin1(stem) + QString::fromLatin1(extension));
            if (!found.isEmpty()) return fileUrl(found);
        }
    }
    return {};
}

// ---- org.mpris.MediaPlayer2 -------------------------------------------------------------------

MprisRootAdaptor::MprisRootAdaptor(QObject* holder, MprisService* service)
    : QDBusAbstractAdaptor(holder), service_(service) {}

QStringList MprisRootAdaptor::supportedUriSchemes() const {
    return {QStringLiteral("file"), QStringLiteral("http"), QStringLiteral("https")};
}

QStringList MprisRootAdaptor::supportedMimeTypes() const {
    return {QStringLiteral("audio/mpeg"),      QStringLiteral("audio/flac"),     QStringLiteral("audio/x-flac"),
            QStringLiteral("audio/ogg"),       QStringLiteral("audio/opus"),     QStringLiteral("audio/x-vorbis+ogg"),
            QStringLiteral("audio/mp4"),       QStringLiteral("audio/aac"),      QStringLiteral("audio/x-m4a"),
            QStringLiteral("audio/wav"),       QStringLiteral("audio/x-wav"),    QStringLiteral("audio/x-ape"),
            QStringLiteral("audio/x-wavpack"), QStringLiteral("audio/x-ms-wma"), QStringLiteral("audio/x-mpegurl"),
            QStringLiteral("audio/x-scpls")};
}

void MprisRootAdaptor::Raise() { service_->raiseWindow(); }

void MprisRootAdaptor::Quit() { service_->quitApp(); }   // pravi izlaz, i uz „Close to Tray“

// ---- org.mpris.MediaPlayer2.Player --------------------------------------------------------------

MprisPlayerAdaptor::MprisPlayerAdaptor(QObject* holder, MprisService* service)
    : QDBusAbstractAdaptor(holder), service_(service) {}

QString MprisPlayerAdaptor::playbackStatus() const { return statusFor(service_->player()->state()); }
QString MprisPlayerAdaptor::loopStatus() const { return loopToMpris(service_->player()->repeat()); }

void MprisPlayerAdaptor::setLoopStatus(const QString& value) {
    const QString mode = loopFromMpris(value);
    if (!mode.isEmpty()) service_->player()->setRepeat(mode);
}

bool MprisPlayerAdaptor::shuffle() const { return service_->player()->shuffle(); }
void MprisPlayerAdaptor::setShuffle(bool value) { service_->player()->setShuffle(value); }
QVariantMap MprisPlayerAdaptor::metadata() const { return service_->metadata(); }
double MprisPlayerAdaptor::volume() const { return service_->player()->volume(); }
void MprisPlayerAdaptor::setVolume(double value) { service_->player()->setVolume(value); }
qlonglong MprisPlayerAdaptor::position() const { return service_->player()->positionMs() * 1000; }
bool MprisPlayerAdaptor::hasTrack() const { return service_->player()->current().has_value(); }
bool MprisPlayerAdaptor::canSeek() const { return service_->player()->seekable(); }

void MprisPlayerAdaptor::Next() { service_->player()->next(); }
void MprisPlayerAdaptor::Previous() { service_->player()->previous(); }
void MprisPlayerAdaptor::Pause() { service_->player()->pause(); }
void MprisPlayerAdaptor::PlayPause() { service_->player()->togglePlayPause(); }
void MprisPlayerAdaptor::Stop() { service_->player()->stop(); }
void MprisPlayerAdaptor::Play() { service_->player()->play(); }
void MprisPlayerAdaptor::Seek(qlonglong offset) { service_->seekBy(offset); }
void MprisPlayerAdaptor::SetPosition(const QDBusObjectPath& trackId, qlonglong position) {
    service_->setPosition(trackId.path(), position);
}
void MprisPlayerAdaptor::OpenUri(const QString& uri) { service_->openUri(uri); }

// ---- servis ------------------------------------------------------------------------------------

MprisService::MprisService(PlayerApi* player, const QDBusConnection& bus, std::function<void()> raise,
                           std::function<void()> quit, QObject* parent)
    : QObject(parent), player_(player), bus_(bus), raise_(std::move(raise)), quit_(std::move(quit)) {}

MprisService::~MprisService() { stop(); }

bool MprisService::start(QString* error) {
    if (active()) return true;
    auto fail = [this, error](const QString& text) {
        lastError_ = text;
        if (error != nullptr) *error = text;
        qCWarning(lcMpris, "%s", qUtf8Printable(text));
        stop();
        return false;
    };
    if (!bus_.isConnected()) return fail(QStringLiteral("No D-Bus session bus, so the desktop cannot control the player."));
    holder_ = new QObject(this);
    new MprisRootAdaptor(holder_, this);
    adaptor_ = new MprisPlayerAdaptor(holder_, this);
    if (!bus_.registerObject(kMprisPath, holder_)) {
        return fail(QStringLiteral("cannot publish %1 on D-Bus: %2").arg(kMprisPath, bus_.lastError().message()));
    }
    QString name = kMprisService;
    if (!bus_.registerService(name)) {
        name = QStringLiteral("%1.instance%2").arg(kMprisService).arg(::getpid());   // druga instanca (--new-instance)
        if (!bus_.registerService(name)) {
            return fail(QStringLiteral("cannot register %1 on D-Bus: %2").arg(kMprisService, bus_.lastError().message()));
        }
    }
    service_ = name;
    lastError_.clear();
    trackNumber_ = 0;
    trackKey_.reset();
    auto publishLater = [this] { publish(); };
    connections_ = {
        connect(player_, &PlayerApi::stateChanged, this, publishLater),
        connect(player_, &PlayerApi::trackChanged, this, publishLater),
        connect(player_, &PlayerApi::trackUpdated, this, publishLater),
        connect(player_, &PlayerApi::streamTitleChanged, this, publishLater),
        connect(player_, &PlayerApi::volumeChanged, this, publishLater),
        connect(player_, &PlayerApi::modesChanged, this, publishLater),
        connect(player_, &PlayerApi::seeked, this, [this](qint64 ms) {
            if (adaptor_ != nullptr) emit adaptor_->Seeked(ms * 1000);
        }),
    };
    last_ = snapshot();
    qCInfo(lcMpris, "MPRIS: %s", qUtf8Printable(service_));
    return true;
}

void MprisService::stop() {
    for (const auto& c : connections_) disconnect(c);
    connections_.clear();
    if (!service_.isEmpty()) bus_.unregisterService(service_);
    service_.clear();
    if (holder_ != nullptr) {
        bus_.unregisterObject(kMprisPath);
        delete holder_;
        holder_ = nullptr;
        adaptor_ = nullptr;
    }
}

QString MprisService::trackId(const std::optional<NowPlaying>& track) {
    if (!track) return kMprisNoTrack;
    if (trackKey_ != track->uri) {
        trackKey_ = track->uri;
        ++trackNumber_;
    }
    return QStringLiteral("/org/audiowave/track/%1").arg(trackNumber_);
}

QVariantMap MprisService::metadata() {
    const std::optional<NowPlaying> track = player_->current();
    QVariantMap data{{QStringLiteral("mpris:trackid"), QVariant::fromValue(QDBusObjectPath(trackId(track)))}};
    if (!track) return data;
    const QString streamTitle = player_->streamTitle();
    if (track->isStream()) {
        const QString station = track->title.isEmpty() ? netloc(track->uri) : track->title;
        data.insert(QStringLiteral("xesam:title"), streamTitle.isEmpty() ? station : streamTitle);
        data.insert(QStringLiteral("xesam:album"), station);   // ime stanice
    } else {
        data.insert(QStringLiteral("xesam:title"), track->title);
        if (!track->artist.isEmpty()) data.insert(QStringLiteral("xesam:artist"), QStringList{track->artist});   // "as"
        if (!track->album.isEmpty()) data.insert(QStringLiteral("xesam:album"), track->album);
        const QString cover = folderCoverUrl(track->uri);
        if (!cover.isEmpty()) data.insert(QStringLiteral("mpris:artUrl"), cover);
    }
    const std::optional<qint64> duration = player_->durationMs() ? player_->durationMs() : track->durationMs;
    if (duration.value_or(0) > 0) data.insert(QStringLiteral("mpris:length"), static_cast<qlonglong>(*duration * 1000));
    data.insert(QStringLiteral("xesam:url"), track->uri.contains(QStringLiteral("://")) ? track->uri : fileUrl(track->uri));
    return data;
}

QVariantMap MprisService::snapshot() {
    const std::optional<NowPlaying> track = player_->current();
    const bool hasTrack = track.has_value();
    QStringList meta;
    if (track) {
        meta = {track->uri, track->title, track->artist, track->album,
                QString::number(track->durationMs.value_or(-1))};
    }
    meta << player_->streamTitle() << QString::number(player_->durationMs().value_or(-1));
    return {{QStringLiteral("PlaybackStatus"), statusFor(player_->state())},
            {QStringLiteral("LoopStatus"), loopToMpris(player_->repeat())},
            {QStringLiteral("Shuffle"), player_->shuffle()},
            {QStringLiteral("Volume"), player_->volume()},
            {QStringLiteral("CanSeek"), player_->seekable()},
            {QStringLiteral("CanPause"), hasTrack},
            {QStringLiteral("CanGoNext"), hasTrack},
            {QStringLiteral("CanGoPrevious"), hasTrack},
            {QStringLiteral("Metadata"), meta}};
}

void MprisService::publish() {
    if (!active()) return;
    const QVariantMap now = snapshot();
    QVariantMap changed;
    for (auto it = now.cbegin(); it != now.cend(); ++it) {
        if (last_.value(it.key()) != it.value()) changed.insert(it.key(), it.value());
    }
    last_ = now;
    if (changed.isEmpty()) return;
    if (changed.contains(QStringLiteral("Metadata"))) changed.insert(QStringLiteral("Metadata"), metadata());
    QDBusMessage signal = QDBusMessage::createSignal(kMprisPath, QStringLiteral("org.freedesktop.DBus.Properties"),
                                                     QStringLiteral("PropertiesChanged"));
    signal << kMprisPlayerIface << changed << QStringList();
    bus_.send(signal);
}

void MprisService::seekBy(qlonglong offsetUs) {
    if (!player_->seekable()) return;
    const qint64 target = player_->positionMs() + offsetUs / 1000;
    const qint64 duration = player_->durationMs().value_or(0);
    if (duration > 0 && target >= duration) {
        player_->next();   // MPRIS: premotavanje preko kraja = sledeća pesma
        return;
    }
    player_->seek(std::max<qint64>(target, 0));
}

void MprisService::setPosition(const QString& id, qlonglong positionUs) {
    const qint64 duration = player_->durationMs().value_or(0);
    if (id != trackId(player_->current()) || !player_->seekable()) return;   // zastareo zahtev za prethodnu pesmu
    const qint64 ms = positionUs / 1000;
    if (ms >= 0 && ms <= duration) player_->seek(ms);
}

void MprisService::openUri(const QString& uri) {
    player_->playUri(uri.startsWith(QStringLiteral("file://")) ? QUrl(uri).path() : uri);
}

}  // namespace aw
