// cpp/gui/plugins/plugin_context.cpp
#include "plugins/plugin_context.h"

#include <cmath>
#include <stdexcept>

#include <QAction>
#include <QApplication>
#include <QDir>
#include <QDockWidget>
#include <QMenu>
#include <QStatusBar>
#include <QTimer>

#include "main_window.h"
#include "player/track_text.h"
#include "playlist/playlist_mime.h"
#include "themes/colors.h"
#include "themes/theme.h"

namespace aw {

namespace {

Qt::DockWidgetArea dockArea(const QString& area) {
    if (area == u"left") return Qt::LeftDockWidgetArea;
    if (area == u"bottom") return Qt::BottomDockWidgetArea;
    return Qt::RightDockWidgetArea;
}

}  // namespace

plugin::Track pluginTrack(const NowPlaying& track) {
    return {track.uri, track.title, track.artist, track.album, track.durationMs};
}

plugin::ThemeInfo themeInfo(const Theme& theme) {
    plugin::ThemeInfo info{theme.id, theme.name, theme.dark, {}, theme.builtin};
    for (auto it = theme.colors.cbegin(); it != theme.colors.cend(); ++it) info.colors.insert(it.key(), it.value().hex());
    return info;
}

PluginContextImpl::PluginContextImpl(PluginManifest manifest, const PluginHost& host, ErrorSink onError)
    : manifest_(std::move(manifest)), host_(host), onError_(std::move(onError)) {
    logName_ = "audiowave.plugin." + manifest_.id.toUtf8();
    log_ = std::make_unique<QLoggingCategory>(logName_.constData());
    qobject_ = new QObject();
    qobject_->setObjectName(QStringLiteral("plugin:") + manifest_.id);
    settings_ = std::make_unique<PluginSettings>(
        host_.settingsRoot.isEmpty() ? QString() : host_.settingsRoot + u'/' + manifest_.id + QStringLiteral(".json"));
}

PluginContextImpl::~PluginContextImpl() {
    close();
}

QWidget* PluginContextImpl::window() const {
    return host_.window;
}

PlayerApi* PluginContextImpl::api() const {
    return host_.window->playerApi();
}

QString PluginContextImpl::dataDir() {
    if (host_.dataRoot.isEmpty()) throw std::runtime_error("no data folder configured");
    const QString directory = host_.dataRoot + u'/' + manifest_.id;
    if (!QDir().mkpath(directory)) {
        throw plugin::PluginError(QStringLiteral("cannot create %1").arg(directory));
    }
    return directory;
}

void PluginContextImpl::reportError(const QString& message) {
    if (onError_) {
        onError_(manifest_.id, message);
    } else {
        qCWarning(log(), "error: %s", qUtf8Printable(message));
    }
}

void PluginContextImpl::onCleanup(std::function<void()> cleanup) {
    cleanups_.push_back(std::move(cleanup));
}

void PluginContextImpl::call(const std::function<void()>& callback) {
    if (closed_ || !callback) return;
    ++busy_;
    try {
        callback();
    } catch (const std::exception& error) {
        reportError(QString::fromUtf8(error.what()));
    } catch (...) {
        reportError(QStringLiteral("unknown error"));
    }
    --busy_;
}

void PluginContextImpl::dispose(QObject* object) const {
    if (object == nullptr) return;
    if (busy_ > 0) {
        object->deleteLater();   // briše se posle povratnog poziva koji je možda baš iz tog objekta
    } else {
        delete object;
    }
}

void PluginContextImpl::close() {
    if (closed_) return;
    closed_ = true;
    for (auto it = cleanups_.rbegin(); it != cleanups_.rend(); ++it) {
        try {
            (*it)();
        } catch (const std::exception& error) {
            qCWarning(log(), "cleanup failed: %s", error.what());
        }
    }
    cleanups_.clear();
    if (qobject_ != nullptr) {
        for (QTimer* timer : qobject_->findChildren<QTimer*>()) timer->stop();
        dispose(qobject_);
    }
    try {
        settings_->save();
    } catch (const std::exception& error) {
        qCWarning(log(), "cannot save settings: %s", error.what());
    }
}

// ---- događaji --------------------------------------------------------------------------------

namespace {

plugin::Unsubscribe remember(std::vector<std::function<void()>>& cleanups, const QMetaObject::Connection& connection) {
    auto shared = std::make_shared<QMetaObject::Connection>(connection);
    auto unsubscribe = [shared] { QObject::disconnect(*shared); };
    cleanups.push_back(unsubscribe);
    return unsubscribe;
}

}  // namespace

plugin::Unsubscribe PluginContextImpl::onTrackChanged(std::function<void(const std::optional<plugin::Track>&)> callback) {
    return remember(cleanups_, QObject::connect(api(), &PlayerApi::trackChanged, qobject_, [this, callback] {
                        call([&] { callback(current()); });
                    }));
}

plugin::Unsubscribe PluginContextImpl::onTrackUpdated(std::function<void(const plugin::Track&)> callback) {
    return remember(cleanups_, QObject::connect(api(), &PlayerApi::trackUpdated, qobject_, [this, callback] {
                        const std::optional<plugin::Track> track = current();
                        if (track) call([&] { callback(*track); });
                    }));
}

plugin::Unsubscribe PluginContextImpl::onStateChanged(std::function<void(const QString&)> callback) {
    return remember(cleanups_, QObject::connect(api(), &PlayerApi::stateChanged, qobject_,
                                                [this, callback](const QString& state) { call([&] { callback(state); }); }));
}

plugin::Unsubscribe PluginContextImpl::onStreamTitleChanged(std::function<void(const QString&)> callback) {
    return remember(cleanups_, QObject::connect(api(), &PlayerApi::streamTitleChanged, qobject_,
                                                [this, callback](const QString& title) { call([&] { callback(title); }); }));
}

plugin::Unsubscribe PluginContextImpl::onSeeked(std::function<void(qint64)> callback) {
    return remember(cleanups_, QObject::connect(api(), &PlayerApi::seeked, qobject_,
                                                [this, callback](qint64 ms) { call([&] { callback(ms); }); }));
}

plugin::Unsubscribe PluginContextImpl::onVolumeChanged(std::function<void(double)> callback) {
    return remember(cleanups_, QObject::connect(api(), &PlayerApi::volumeChanged, qobject_,
                                                [this, callback](double volume) { call([&] { callback(volume); }); }));
}

plugin::Unsubscribe PluginContextImpl::onModesChanged(std::function<void(bool, const QString&)> callback) {
    return remember(cleanups_, QObject::connect(api(), &PlayerApi::modesChanged, qobject_,
                                                [this, callback](bool shuffle, const QString& repeat) {
                                                    call([&] { callback(shuffle, repeat); });
                                                }));
}

plugin::Unsubscribe PluginContextImpl::onThemeChanged(std::function<void(const plugin::ThemeInfo&)> callback) {
    if (host_.themes == nullptr) return [] {};
    return remember(cleanups_, QObject::connect(host_.themes, &ThemeManager::themeChanged, qobject_,
                                                [this, callback](const ThemePtr& theme) {
                                                    if (theme) call([&] { callback(themeInfo(*theme)); });
                                                }));
}

// ---- izgled ----------------------------------------------------------------------------------

std::optional<plugin::ThemeInfo> PluginContextImpl::theme() const {
    if (host_.themes == nullptr || !host_.themes->current()) return std::nullopt;
    return themeInfo(*host_.themes->current());
}

QColor PluginContextImpl::color(const QString& token) const {
    return host_.themes != nullptr ? host_.themes->color(token) : QColor();
}

QIcon PluginContextImpl::icon(const QString& name) const {
    return host_.window->icon(name);
}

// ---- interfejs -------------------------------------------------------------------------------

QSet<QString> PluginContextImpl::takenShortcuts() const {
    QSet<QString> taken;
    for (const QAction* action : host_.window->findChildren<QAction*>()) {
        for (const QKeySequence& sequence : action->shortcuts()) taken.insert(sequence.toString());
    }
    return taken;
}

QAction* PluginContextImpl::addAction(const QString& text, std::function<void()> callback,
                                      const plugin::ActionOptions& options) {
    QPointer<QMenu> target = options.menu != nullptr ? options.menu : host_.window->pluginsMenu;
    MainWindow* window = host_.window;
    auto* action = new QAction(text, window);
    action->setCheckable(options.checkable);
    if (!options.icon.isEmpty()) {
        const QString name = options.icon;
        action->setIcon(icon(name));
        onThemeChanged([this, action, name](const plugin::ThemeInfo&) { action->setIcon(icon(name)); });
    }
    if (!options.shortcut.isEmpty()) {
        const QKeySequence sequence(options.shortcut);
        if (takenShortcuts().contains(sequence.toString())) {
            qCWarning(log(), "shortcut %s is already used; '%s' gets no shortcut", qUtf8Printable(sequence.toString()),
                      qUtf8Printable(text));
        } else {
            action->setShortcut(sequence);
            action->setShortcutContext(Qt::WindowShortcut);
            window->addAction(action);
        }
    }
    QObject::connect(action, &QAction::triggered, qobject_, [this, callback = std::move(callback)] { call(callback); });
    if (target) target->addAction(action);
    QPointer<QAction> guarded = action;
    cleanups_.push_back([this, target, guarded, window] {
        if (!guarded) return;
        if (target) target->removeAction(guarded);
        window->removeAction(guarded);
        guarded->setShortcuts({});   // odmah oslobađa prečicu
        dispose(guarded);
    });
    return action;
}

QMenu* PluginContextImpl::addMenu(const QString& title, const QString& iconName) {
    QPointer<QMenu> parent = host_.window->pluginsMenu;
    auto* menu = new QMenu(title, host_.window);
    if (!iconName.isEmpty()) {
        menu->setIcon(icon(iconName));
        onThemeChanged([this, menu, iconName](const plugin::ThemeInfo&) { menu->setIcon(icon(iconName)); });
    }
    if (parent) parent->addMenu(menu);
    QPointer<QMenu> guarded = menu;
    cleanups_.push_back([this, parent, guarded] {
        if (!guarded) return;
        if (parent) parent->removeAction(guarded->menuAction());
        dispose(guarded);
    });
    return menu;
}

QDockWidget* PluginContextImpl::addPanel(const QString& title, QWidget* widget, const plugin::PanelOptions& options) {
    MainWindow* window = host_.window;
    auto* dock = new QDockWidget(title, window);
    dock->setObjectName(QStringLiteral("plugin-%1-%2").arg(manifest_.id).arg(panels_++));
    dock->setWidget(widget);
    window->addDockWidget(dockArea(options.area), dock);
    dock->setVisible(options.visible);
    QAction* toggle = dock->toggleViewAction();
    if (!options.icon.isEmpty()) {
        const QString name = options.icon;
        toggle->setIcon(icon(name));
        onThemeChanged([this, toggle, name](const plugin::ThemeInfo&) { toggle->setIcon(icon(name)); });
    }
    if (!options.shortcut.isEmpty()) {
        const QKeySequence sequence(options.shortcut);
        if (takenShortcuts().contains(sequence.toString())) {
            qCWarning(log(), "shortcut %s is already used; panel '%s' gets no shortcut",
                      qUtf8Printable(sequence.toString()), qUtf8Printable(title));
        } else {
            toggle->setShortcut(sequence);
            toggle->setShortcutContext(Qt::WindowShortcut);
        }
    }
    QPointer<QMenu> menu = window->pluginsMenu;
    if (menu) menu->addAction(toggle);
    QPointer<QDockWidget> guarded = dock;
    cleanups_.push_back([this, menu, guarded, window] {
        if (!guarded) return;
        QAction* action = guarded->toggleViewAction();
        if (menu) menu->removeAction(action);
        action->setShortcuts({});
        window->removeDockWidget(guarded);
        dispose(guarded);
    });
    return dock;
}

void PluginContextImpl::showStatus(const QString& text, int timeoutMs) {
    host_.window->statusBar()->showMessage(text, timeoutMs);
}

void PluginContextImpl::singleShot(int delayMs, std::function<void()> callback) {
    if (closed_ || qobject_ == nullptr) return;
    auto* timer = new QTimer(qobject_);   // gasi se zajedno sa pluginom (close() zaustavlja tajmere)
    timer->setSingleShot(true);
    QObject::connect(timer, &QTimer::timeout, qobject_, [this, timer, callback = std::move(callback)] {
        timer->deleteLater();
        call(callback);
    });
    timer->start(std::max(delayMs, 0));
}

QMimeData* PluginContextImpl::trackDragData(const QList<plugin::Track>& tracks) const {
    QList<DraggedTrack> dragged;
    for (const plugin::Track& t : tracks) dragged.append({t.uri, t.title, t.artist});
    return encodeTracks(dragged);
}

// ---- plejer ----------------------------------------------------------------------------------

QString PluginContextImpl::state() const {
    return api()->state();
}

std::optional<plugin::Track> PluginContextImpl::current() const {
    const std::optional<NowPlaying> track = api()->current();
    if (!track) return std::nullopt;
    return pluginTrack(*track);
}

std::optional<plugin::Format> PluginContextImpl::format() const {
    const PlaybackController* controller = api()->player()->controller();
    const std::optional<EngineTrackInfo>& info = controller->track();
    if (!info || controller->state() == PlaybackState::Stopped) return std::nullopt;
    const StreamFormat& f = info->format;
    const int kbps = f.bitrate > 0 ? static_cast<int>(std::nearbyint(static_cast<double>(f.bitrate) / 1000.0)) : 0;
    return plugin::Format{f.codec, f.sampleRate, f.channels, kbps, info->tags.station, describeFormat(f)};
}

QString PluginContextImpl::streamTitle() const {
    return api()->streamTitle();
}
qint64 PluginContextImpl::positionMs() const {
    return api()->positionMs();
}
std::optional<qint64> PluginContextImpl::durationMs() const {
    return api()->durationMs();
}
bool PluginContextImpl::seekable() const {
    return api()->seekable();
}
double PluginContextImpl::volume() const {
    return api()->volume();
}
void PluginContextImpl::setVolume(double volume) {
    api()->setVolume(volume);
}
bool PluginContextImpl::muted() const {
    return api()->muted();
}
void PluginContextImpl::setMuted(bool muted) {
    api()->setMuted(muted);
}
void PluginContextImpl::play() {
    api()->play();
}
void PluginContextImpl::pause() {
    api()->pause();
}
void PluginContextImpl::togglePlayPause() {
    api()->togglePlayPause();
}
void PluginContextImpl::stop() {
    api()->stop();
}
bool PluginContextImpl::next() {
    return api()->next();
}
bool PluginContextImpl::previous() {
    return api()->previous();
}
void PluginContextImpl::seek(qint64 ms) {
    api()->seek(ms);
}
bool PluginContextImpl::shuffle() const {
    return api()->shuffle();
}
void PluginContextImpl::setShuffle(bool enabled) {
    api()->setShuffle(enabled);
}
QString PluginContextImpl::repeat() const {
    return api()->repeat();
}
void PluginContextImpl::setRepeat(const QString& mode) {
    api()->setRepeat(mode);
}
bool PluginContextImpl::stopAfterCurrent() const {
    return api()->player()->stopAfterCurrent();
}
void PluginContextImpl::setStopAfterCurrent(bool enabled) {
    api()->player()->setStopAfterCurrent(enabled);
}

// ---- plejliste -------------------------------------------------------------------------------

QStringList PluginContextImpl::names() const {
    QStringList names;
    for (const PlaylistPtr& playlist : host_.window->manager()->playlists()) names.append(playlist->name());
    return names;
}

QString PluginContextImpl::activeName() const {
    const PlaylistPtr active = host_.window->manager()->active();
    return active ? active->name() : QString();
}

PlaylistPtr PluginContextImpl::target(const QString& name) {
    PlaylistManager* manager = host_.window->manager();
    if (name.isEmpty()) {
        if (PlaylistPtr active = manager->active()) return active;
        return manager->newPlaylist();
    }
    for (const PlaylistPtr& playlist : manager->playlists()) {
        if (playlist->name() == name) return playlist;
    }
    return manager->newPlaylist(name, std::nullopt, false);
}

void PluginContextImpl::play(const plugin::Track& track, const QString& playlist) {
    const PlaylistPtr list = target(playlist);
    const QString uri = Track::fromUri(track.uri)->uri;
    for (const PlaylistEntry& entry : list->entries()) {
        if (entry.track->uri == uri) {
            api()->player()->playEntry(list, entry.entryId);
            return;
        }
    }
    add({track}, list->name(), true);
}

int PluginContextImpl::add(const QList<plugin::Track>& tracks, const QString& playlist, bool play) {
    if (tracks.isEmpty()) return 0;
    const PlaylistPtr list = target(playlist);
    TrackList fresh;
    for (const plugin::Track& t : tracks) {
        TrackPtr track = Track::fromUri(t.uri);
        if (!t.title.isEmpty()) track->title = t.title;
        if (!t.artist.isEmpty()) track->artist = t.artist;
        if (!t.album.isEmpty()) track->album = t.album;
        if (t.durationMs) track->durationMs = t.durationMs;
        fresh.append(track);
    }
    const EntryList entries = list->addTracks(fresh);
    if (play && !entries.isEmpty()) api()->player()->playEntry(list, entries.first().entryId);
    return static_cast<int>(entries.size());
}

void PluginContextImpl::setStreamIcon(const QString& streamUri, const QString& iconUrl) {
    if (streamUri.isEmpty()) return;
    if (StationIcons* icons = host_.window->stationIcons()) icons->setIconUrl(Track::fromUri(streamUri)->uri, iconUrl);
}

// ---- prozor ----------------------------------------------------------------------------------

void PluginContextImpl::moveCursor(int delta) {
    host_.window->moveCursor(delta);
}
void PluginContextImpl::playSelected() {
    host_.window->playSelected();
}
void PluginContextImpl::showPlaying() {
    host_.window->showPlaying();
}
void PluginContextImpl::switchPlaylist(int delta) {
    host_.window->switchPlaylist(delta);
}
void PluginContextImpl::showWindow() {
    host_.window->showWindow();
}
bool PluginContextImpl::windowActive() const {
    return QApplication::activeWindow() != nullptr;
}

// ---- teme ------------------------------------------------------------------------------------

ThemeManager& PluginContextImpl::requireThemes() const {
    if (host_.themes == nullptr) throw plugin::PluginError(QStringLiteral("Themes are not available"));
    return *host_.themes;
}

QStringList PluginContextImpl::requiredTokens() const {
    return aw::requiredTokens();
}
QStringList PluginContextImpl::optionalTokens() const {
    return aw::derivedTokens();
}
QString PluginContextImpl::describe(const QString& token) const {
    return tokenDescription(token);
}

QList<plugin::ThemeInfo> PluginContextImpl::list() const {
    QList<plugin::ThemeInfo> result;
    if (host_.themes == nullptr) return result;
    for (const ThemePtr& theme : host_.themes->themes()) result.append(themeInfo(*theme));
    return result;
}

QString PluginContextImpl::selectedId() const {
    if (host_.themes == nullptr || !host_.themes->committed()) return {};
    return host_.themes->committed()->id;
}

QString PluginContextImpl::folder() const {
    return host_.themes != nullptr ? host_.themes->userDir() : QString();
}

QJsonObject PluginContextImpl::document(const QString& themeId) const {
    const ThemePtr theme = requireThemes().theme(themeId);
    if (!theme) throw plugin::PluginError(QStringLiteral("Unknown theme '%1'").arg(themeId));
    return themeDocument(*theme);
}

Theme PluginContextImpl::parseTheme(const QJsonObject& document) const {
    try {
        return requireThemes().parse(document);
    } catch (const ThemeError& error) {
        throw plugin::PluginError(error.message());
    }
}

std::pair<plugin::ThemeInfo, QList<plugin::ContrastProblem>> PluginContextImpl::check(const QJsonObject& document) const {
    const Theme theme = parseTheme(document);
    QList<plugin::ContrastProblem> problems;
    for (const ContrastRule& rule : contrastRules()) {
        const Rgba background = theme.color(rule.background);
        const double ratio = contrast(flatten(theme.color(rule.foreground), background), background);
        if (ratio < rule.minimum) {
            problems.append({rule.foreground, rule.background, std::nearbyint(ratio * 100.0) / 100.0, rule.minimum,
                             rule.purpose});
        }
    }
    return {themeInfo(theme), problems};
}

void PluginContextImpl::preview(const QJsonObject& document) {
    auto theme = std::make_shared<const Theme>(parseTheme(document));
    ThemeManager& manager = requireThemes();
    if (!previewStarted_) {
        previewStarted_ = true;
        onCleanup([this] { endPreview(); });   // pregled se završava sa pluginom
    }
    manager.preview(theme);
}

void PluginContextImpl::endPreview() {
    if (host_.themes != nullptr) host_.themes->endPreview();
}

bool PluginContextImpl::previewing() const {
    return host_.themes != nullptr && host_.themes->previewing();
}

plugin::ThemeInfo PluginContextImpl::save(const QJsonObject& document, bool apply) {
    ThemeManager& manager = requireThemes();
    ThemePtr theme;
    try {
        theme = manager.saveUserTheme(document);
    } catch (const ThemeError& error) {
        throw plugin::PluginError(error.message());
    } catch (const std::exception& error) {
        throw plugin::PluginError(QStringLiteral("Cannot save the theme: %1").arg(QString::fromUtf8(error.what())));
    }
    if (apply) manager.apply(theme->id);
    return themeInfo(*theme);
}

void PluginContextImpl::apply(const QString& themeId) {
    requireThemes().apply(themeId);
}

void PluginContextImpl::deleteTheme(const QString& themeId) {
    try {
        requireThemes().deleteUserTheme(themeId);
    } catch (const ThemeError& error) {
        throw plugin::PluginError(error.message());
    }
}

// ---- podešavanja -----------------------------------------------------------------------------

QJsonValue PluginContextImpl::value(const QString& key, const QJsonValue& fallback) const {
    return settings_->value(key, fallback);
}
void PluginContextImpl::setValue(const QString& key, const QJsonValue& value) {
    settings_->setValue(key, value);
}
void PluginContextImpl::remove(const QString& key) {
    settings_->remove(key);
}
bool PluginContextImpl::contains(const QString& key) const {
    return settings_->data().contains(key);
}
QStringList PluginContextImpl::keys() const {
    return settings_->data().keys();
}
void PluginContextImpl::save() {
    settings_->save();
}

}  // namespace aw
