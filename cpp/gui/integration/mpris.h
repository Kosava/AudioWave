// cpp/gui/integration/mpris.h
// MPRIS2 (org.mpris.MediaPlayer2): desktop upravlja plejerom preko D-Bus-a.
//
// Time rade multimedijalni tasteri i kad prozor nije aktivan, a KDE/GNOME widgeti, zaključan
// ekran, `playerctl` i Bluetooth slušalice vide pesmu i dugmad.
// Specifikacija: https://specifications.freedesktop.org/mpris-spec/latest/
//
// Svojstva se izlažu preko dva QDBusAbstractAdaptor-a na istom objektu, a promene se javljaju
// signalom org.freedesktop.DBus.Properties.PropertiesChanged (samo za svojstva koja su se promenila).
// U Python verziji ovo je ugrađeni plugin „mpris“; uključuje se i isključuje istim ključem.
#pragma once

#include <functional>
#include <optional>

#include <QDBusAbstractAdaptor>
#include <QDBusConnection>
#include <QDBusObjectPath>
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QVariantMap>

#include "playback/player_api.h"

namespace aw {

inline const QString kMprisService = QStringLiteral("org.mpris.MediaPlayer2.audiowave");
inline const QString kMprisPath = QStringLiteral("/org/mpris/MediaPlayer2");
inline const QString kMprisPlayerIface = QStringLiteral("org.mpris.MediaPlayer2.Player");
inline const QString kMprisNoTrack = QStringLiteral("/org/mpris/MediaPlayer2/TrackList/NoTrack");

// file:// adresa slike albuma iz foldera pesme (cover.jpg, folder.png…), ili "".
QString folderCoverUrl(const QString& uri);
// file:// URL lokalne putanje, kodiran kao Python urllib.parse.quote.
QString fileUrl(const QString& path);

class MprisService;

class MprisRootAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.mpris.MediaPlayer2")
    Q_PROPERTY(bool CanQuit READ canQuit)
    Q_PROPERTY(bool CanRaise READ canRaise)
    Q_PROPERTY(bool HasTrackList READ hasTrackList)
    Q_PROPERTY(QString Identity READ identity)
    Q_PROPERTY(QString DesktopEntry READ desktopEntry)
    Q_PROPERTY(QStringList SupportedUriSchemes READ supportedUriSchemes)
    Q_PROPERTY(QStringList SupportedMimeTypes READ supportedMimeTypes)

public:
    MprisRootAdaptor(QObject* holder, MprisService* service);
    bool canQuit() const { return true; }
    bool canRaise() const { return true; }
    bool hasTrackList() const { return false; }
    QString identity() const { return QStringLiteral("AudioWave"); }
    QString desktopEntry() const { return QStringLiteral("audiowave"); }
    QStringList supportedUriSchemes() const;
    QStringList supportedMimeTypes() const;

public slots:
    void Raise();
    void Quit();

private:
    MprisService* service_;
};

class MprisPlayerAdaptor : public QDBusAbstractAdaptor {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.mpris.MediaPlayer2.Player")
    Q_PROPERTY(QString PlaybackStatus READ playbackStatus)
    Q_PROPERTY(QString LoopStatus READ loopStatus WRITE setLoopStatus)
    Q_PROPERTY(double Rate READ rate WRITE setRate)
    Q_PROPERTY(bool Shuffle READ shuffle WRITE setShuffle)
    Q_PROPERTY(QVariantMap Metadata READ metadata)
    Q_PROPERTY(double Volume READ volume WRITE setVolume)
    Q_PROPERTY(qlonglong Position READ position)
    Q_PROPERTY(double MinimumRate READ rate)
    Q_PROPERTY(double MaximumRate READ rate)
    Q_PROPERTY(bool CanGoNext READ hasTrack)
    Q_PROPERTY(bool CanGoPrevious READ hasTrack)
    Q_PROPERTY(bool CanPlay READ canPlay)
    Q_PROPERTY(bool CanPause READ hasTrack)
    Q_PROPERTY(bool CanSeek READ canSeek)
    Q_PROPERTY(bool CanControl READ canPlay)

public:
    MprisPlayerAdaptor(QObject* holder, MprisService* service);
    QString playbackStatus() const;
    QString loopStatus() const;
    void setLoopStatus(const QString& value);
    double rate() const { return 1.0; }
    void setRate(double) {}   // brzina se ne menja (MinimumRate = MaximumRate = 1)
    bool shuffle() const;
    void setShuffle(bool value);
    QVariantMap metadata() const;
    double volume() const;
    void setVolume(double value);
    qlonglong position() const;
    bool hasTrack() const;
    bool canPlay() const { return true; }
    bool canSeek() const;

public slots:
    void Next();
    void Previous();
    void Pause();
    void PlayPause();
    void Stop();
    void Play();
    void Seek(qlonglong offset);
    void SetPosition(const QDBusObjectPath& trackId, qlonglong position);
    void OpenUri(const QString& uri);

signals:
    void Seeked(qlonglong Position);

private:
    MprisService* service_;
};

class MprisService : public QObject {
    Q_OBJECT

public:
    MprisService(PlayerApi* player, const QDBusConnection& bus, std::function<void()> raise, std::function<void()> quit,
                 QObject* parent = nullptr);
    ~MprisService() override;

    // Objavljuje objekat i ime na magistrali; false (uz poruku) ako ne može.
    bool start(QString* error = nullptr);
    void stop();
    bool active() const { return !service_.isEmpty(); }
    QString service() const { return service_; }
    QString lastError() const { return lastError_; }

    PlayerApi* player() const { return player_; }
    QVariantMap metadata();
    QString trackId(const std::optional<NowPlaying>& track);
    // Šalje PropertiesChanged samo za svojstva koja su se zaista promenila.
    void publish();
    void seekBy(qlonglong offsetUs);
    void setPosition(const QString& trackId, qlonglong positionUs);
    void openUri(const QString& uri);
    void raiseWindow() { if (raise_) raise_(); }
    void quitApp() { if (quit_) quit_(); }

private:
    QVariantMap snapshot();

    PlayerApi* player_;
    QDBusConnection bus_;
    std::function<void()> raise_;
    std::function<void()> quit_;
    QString service_;
    QString lastError_;
    QObject* holder_ = nullptr;
    MprisPlayerAdaptor* adaptor_ = nullptr;
    int trackNumber_ = 0;
    std::optional<QString> trackKey_;
    QVariantMap last_;
    QList<QMetaObject::Connection> connections_;
};

}  // namespace aw
