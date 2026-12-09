// cpp/core/app/single_instance.h
// Jedna instanca po korisniku: drugo pokretanje (npr. dvoklik na pesmu u file manager-u)
// prosleđuje fajlove prozoru koji već radi i odmah se zatvara.
//
// Dve instance bi inače pisale istu sesiju i istu biblioteku. Komunikacija ide preko lokalnog
// soketa u $XDG_RUNTIME_DIR (dostupan samo tom korisniku): jedna JSON poruka po vezi
// ({"sources": […], "command": "…"} + '\n'), a prva instanca potvrđuje prijem sa „ok“.
// Protokol je isti kao u Python verziji.
#pragma once

#include <QLocalServer>
#include <QObject>
#include <QString>
#include <QStringList>

namespace aw {

inline constexpr int kConnectTimeoutMs = 800;
inline constexpr qint64 kMaxMessageBytes = 1'000'000;

const QStringList& remoteCommands();   // play-pause, play, pause, stop, next, previous, show

QString defaultSocketPath(const QString& appId);

class SingleInstance : public QObject {
    Q_OBJECT

public:
    explicit SingleInstance(QString socketPath, QObject* parent = nullptr);
    ~SingleInstance() override;

    QString socketPath() const { return socketPath_; }
    // True ako instanca već radi i primila je poruku (ovo pokretanje treba da se završi).
    bool sendToRunning(const QStringList& sources, const QString& command = {});
    bool listen();
    void close();

signals:
    void sourcesReceived(const QStringList& sources);   // putanje/URL-ovi iz drugog pokretanja (može biti prazno)
    void commandReceived(const QString& command);       // jedna od remoteCommands()

private:
    void onConnection();

    QString socketPath_;
    QLocalServer* server_ = nullptr;
};

}  // namespace aw
