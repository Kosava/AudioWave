// cpp/core/playback/player_api.h
// PlayerApi: upravljanje reprodukcijom i stanje plejera za integracije sa desktopom (MPRIS,
// obaveštenja), a u fazi 4 i za pluginove — isto što i PlayerAPI/PlaylistsAPI u Python verziji.
// Isto što i dugmad plejera, bez pristupa engine-u.
#pragma once

#include <optional>
#include <utility>

#include <QObject>
#include <QString>

#include "playback/playlist_player.h"
#include "playlist/manager.h"

namespace aw {

// Pesma koja svira (ili je poslednja puštana), kako je vide integracije.
struct NowPlaying {
    QString uri;
    QString title;    // naslov za prikaz (iz tagova ili ime fajla)
    QString artist;
    QString album;
    std::optional<qint64> durationMs;

    // URL streama (a ne file:// putanja).
    bool isStream() const { return uri.contains(QStringLiteral("://")) && !uri.startsWith(QStringLiteral("file://")); }
    bool operator==(const NowPlaying&) const = default;
};

// "stopped" | "opening" | "playing" | "paused"
QString stateName(PlaybackState state);

class PlayerApi : public QObject {
    Q_OBJECT

public:
    PlayerApi(PlaylistPlayer* player, PlaylistManager* playlists = nullptr, QObject* parent = nullptr);

    PlaylistPlayer* player() const { return player_; }
    QString state() const { return stateName(controller_->state()); }
    std::optional<NowPlaying> current() const;
    QString streamTitle() const { return controller_->streamTitle(); }
    qint64 positionMs() const { return controller_->position(); }
    double volume() const { return controller_->volume(); }
    bool muted() const { return controller_->muted(); }
    // Trajanje pesme koja svira; nullopt za radio i nepoznato.
    std::optional<qint64> durationMs() const;
    bool seekable() const { return controller_->seekable(); }
    bool shuffle() const { return player_->queue().shuffle(); }
    QString repeat() const { return repeatModeName(player_->queue().repeat()); }   // "off" | "playlist" | "track"

    void setVolume(double volume);
    void setMuted(bool muted) { controller_->setMuted(muted); }
    // Play: nastavlja pauzu, a kad ništa ne svira kreće od trenutne ili prve pesme prikazane plejliste.
    void play();
    void pause() { controller_->pause(); }
    void togglePlayPause();
    void stop() { player_->stop(); }
    bool next() { return player_->next(); }
    bool previous() { return player_->previous(); }
    void seek(qint64 ms) { controller_->seek(ms); }
    void setShuffle(bool enabled) { player_->setShuffle(enabled); }
    // Baca std::invalid_argument za nepoznat režim.
    void setRepeat(const QString& mode);
    // Pušta pesmu iz prikazane plejliste; ako je već ima (isti URI), pušta postojeću umesto duplikata.
    void playUri(const QString& uri);

signals:
    void trackChanged();                           // počela je druga pesma (ili ništa ne svira)
    void trackUpdated();                           // stigli su tagovi pesme koja svira
    void stateChanged(const QString& state);
    void streamTitleChanged(const QString& title);
    void seeked(qint64 ms);
    void volumeChanged(double volume);
    void modesChanged(bool shuffle, const QString& repeat);   // samo kad se Shuffle ili Repeat stvarno promene

private:
    std::optional<PlayTarget> firstOfActive() const;

    PlaylistPlayer* player_;
    PlaybackController* controller_;
    PlaylistManager* playlists_;
    std::pair<bool, QString> modes_;
};

}  // namespace aw
