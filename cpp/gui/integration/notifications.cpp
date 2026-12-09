// cpp/gui/integration/notifications.cpp
#include "integration/notifications.h"

#include <utility>

#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QLoggingCategory>
#include <QUrl>
#include <QVariantMap>

namespace aw {

Q_LOGGING_CATEGORY(lcNotifications, "audiowave.plugins.notifications")

namespace {
const QString kService = QStringLiteral("org.freedesktop.Notifications");
const QString kPath = QStringLiteral("/org/freedesktop/Notifications");
}  // namespace

std::pair<QString, QString> notificationText(const NowPlaying& track, const QString& streamTitle) {
    const QString host = QUrl(track.uri).authority();
    if (track.isStream() && !streamTitle.isEmpty()) return {streamTitle, track.title.isEmpty() ? host : track.title};
    const QString summary = track.title.isEmpty() ? track.uri : track.title;
    QStringList parts;
    if (!track.artist.isEmpty()) parts.append(track.artist);
    if (!track.album.isEmpty()) parts.append(track.album);
    if (!parts.isEmpty()) return {summary, parts.join(QStringLiteral(" — "))};
    return {summary, track.isStream() ? host : QString()};
}

// ---- DesktopNotifier -----------------------------------------------------------------------------

DesktopNotifier::DesktopNotifier(QString appName, QString desktopEntry, const QDBusConnection& bus, QObject* parent)
    : QObject(parent), appName_(std::move(appName)), desktopEntry_(std::move(desktopEntry)), bus_(bus) {}

bool DesktopNotifier::available(QString* why) const {
    if (!bus_.isConnected()) {
        if (why != nullptr) *why = QStringLiteral("No D-Bus session bus, so desktop notifications are not available.");
        return false;
    }
    QDBusConnectionInterface* iface = bus_.interface();
    if (iface == nullptr || !iface->isServiceRegistered(kService).value()) {
        if (why != nullptr) {
            *why = QStringLiteral("No notification service is running on this desktop (org.freedesktop.Notifications). "
                                  "Install or start one, e.g. dunst or mako.");
        }
        return false;
    }
    return true;
}

void DesktopNotifier::notify(const QString& summary, const QString& body, int timeoutMs, const QString& icon) {
    const Request request{summary, body, timeoutMs, icon};
    if (pending_) {
        queued_.append(request);   // šalje se kad stigne id prethodnog
        return;
    }
    send(request);
}

void DesktopNotifier::send(const Request& request) {
    const QString& summary = request.summary;
    const QString& body = request.body;
    const int timeoutMs = request.timeoutMs;
    const QString& icon = request.icon;
    pending_ = true;
    const QVariantMap hints{{QStringLiteral("desktop-entry"), desktopEntry_},
                            {QStringLiteral("category"), QStringLiteral("x-audiowave.track")},
                            {QStringLiteral("suppress-sound"), true}};
    QDBusMessage call = QDBusMessage::createMethodCall(kService, kPath, kService, QStringLiteral("Notify"));
    call << appName_ << lastId_ << icon << summary << body << QStringList() << hints << timeoutMs;
    auto* watcher = new QDBusPendingCallWatcher(bus_.asyncCall(call), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher* w) {
        w->deleteLater();
        pending_ = false;
        const QDBusPendingReply<uint> reply = *w;
        if (reply.isError()) {
            emit failed(reply.error().message().isEmpty() ? reply.error().name() : reply.error().message());
        } else {
            lastId_ = reply.value();
        }
        if (!queued_.isEmpty()) send(queued_.takeFirst());
    });
}

// ---- NotificationsService ----------------------------------------------------------------------

NotificationsService::NotificationsService(PlayerApi* player, const QDBusConnection& bus, PluginSettings* settings,
                                           std::function<bool()> windowInFront, QObject* parent)
    : QObject(parent), player_(player), bus_(bus), settings_(settings), windowInFront_(std::move(windowInFront)),
      notifier_(new DesktopNotifier(QStringLiteral("AudioWave"), QStringLiteral("audiowave"), bus, this)) {
    connect(notifier_, &DesktopNotifier::failed, this, [](const QString& message) {
        qCWarning(lcNotifications, "notification failed: %s", qUtf8Printable(message));
    });
}

bool NotificationsService::start(QString* error) {
    if (active_) return true;
    QString why;
    if (!notifier_->available(&why)) {
        if (error != nullptr) *error = why;
        qCWarning(lcNotifications, "%s", qUtf8Printable(why));
        return false;
    }
    active_ = true;
    last_.reset();
    // Pesma se menja pre nego što engine javi da svira; obaveštenje ide kad zaista krene.
    auto check = [this] { maybeNotify(); };
    connections_ = {connect(player_, &PlayerApi::trackChanged, this, check),
                    connect(player_, &PlayerApi::trackUpdated, this, check),
                    connect(player_, &PlayerApi::stateChanged, this, check),
                    connect(player_, &PlayerApi::streamTitleChanged, this, check)};
    return true;
}

void NotificationsService::stop() {
    for (const auto& c : connections_) disconnect(c);
    connections_.clear();
    active_ = false;
}

void NotificationsService::maybeNotify() {
    const std::optional<NowPlaying> track = player_->current();
    if (!track || player_->state() != u"playing") return;
    const auto [summary, body] = notificationText(*track, player_->streamTitle());
    const auto key = std::make_tuple(track->uri, summary, body);
    if (last_ == key) return;
    if (settings_->boolValue(QStringLiteral("only_when_hidden"), true) && windowInFront_ && windowInFront_()) return;
    last_ = key;
    const int seconds = settings_->intValue(QStringLiteral("timeout_seconds"), kDefaultNotificationTimeoutS);
    notifier_->notify(summary, body, seconds > 0 ? seconds * 1000 : -1);
    ++sent_;
}

}  // namespace aw
