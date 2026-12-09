// cpp/gui/integration/notifications.h
// Desktop Notifications: obaveštenje sa naslovom i izvođačem kad počne nova pesma, preko
// org.freedesktop.Notifications (standard koji podržavaju KDE, GNOME, dunst, mako…).
//
// Poziv je asinhron: spor ili zaglavljen servis za obaveštenja ne može da zamrzne plejer. Nova
// pesma zamenjuje prethodno obaveštenje (replaces_id), umesto da se gomilaju. U Python verziji ovo
// je ugrađeni plugin „notifications“ sa istim podešavanjima (only_when_hidden, timeout_seconds).
#pragma once

#include <functional>
#include <optional>
#include <tuple>
#include <utility>

#include <QDBusConnection>
#include <QObject>

#include "playback/player_api.h"
#include "settings/plugin_settings.h"

namespace aw {

inline constexpr int kDefaultNotificationTimeoutS = 5;

// (naslov, telo) obaveštenja. Za radio: pesma koju stanica javlja, a ispod ime stanice.
std::pair<QString, QString> notificationText(const NowPlaying& track, const QString& streamTitle = {});

class DesktopNotifier : public QObject {
    Q_OBJECT

public:
    DesktopNotifier(QString appName, QString desktopEntry, const QDBusConnection& bus, QObject* parent = nullptr);

    // Da li na magistrali postoji servis za obaveštenja (poruka u `why` kad ne postoji).
    bool available(QString* why = nullptr) const;
    void notify(const QString& summary, const QString& body, int timeoutMs = -1,
                const QString& icon = QStringLiteral("audio-x-generic"));
    uint lastId() const { return lastId_; }

signals:
    void failed(const QString& message);

private:
    struct Request {
        QString summary;
        QString body;
        int timeoutMs;
        QString icon;
    };
    void send(const Request& request);

    QString appName_;
    QString desktopEntry_;
    QDBusConnection bus_;
    uint lastId_ = 0;
    // Dok odgovor (id obaveštenja) ne stigne, sledeća obaveštenja čekaju — da bi zamenila prethodno.
    bool pending_ = false;
    QList<Request> queued_;
};

class NotificationsService : public QObject {
    Q_OBJECT

public:
    // `windowInFront`: da li je prozor plejera trenutno ispred (tada se obaveštenje ne šalje, ako
    // je uključeno only_when_hidden). `settings` mora živeti duže od servisa.
    NotificationsService(PlayerApi* player, const QDBusConnection& bus, PluginSettings* settings,
                         std::function<bool()> windowInFront, QObject* parent = nullptr);

    bool start(QString* error = nullptr);
    void stop();
    bool active() const { return active_; }
    int sent() const { return sent_; }
    DesktopNotifier* notifier() const { return notifier_; }

private:
    void maybeNotify();

    PlayerApi* player_;
    QDBusConnection bus_;
    PluginSettings* settings_;
    std::function<bool()> windowInFront_;
    DesktopNotifier* notifier_;
    bool active_ = false;
    int sent_ = 0;
    std::optional<std::tuple<QString, QString, QString>> last_;
    QList<QMetaObject::Connection> connections_;
};

}  // namespace aw
