// cpp/gui/plugins/plugin_context.h
// PluginContextImpl: sve što plugin sme da koristi, i evidencija svega što je registrovao.
//
// Svaka stavka menija, panel, pretplata na događaj i QObject napravljen sa roditeljem
// `ctx.qobject()` beleži se u kontekstu. Kad se plugin isključi, `close()` sve to uklanja obrnutim
// redom, pa uključivanje i isključivanje radi bez restarta i ne ostavlja mrtve stavke u meniju.
// Greške iz povratnih poziva plugina hvataju se ovde: upisuju se u log i u Plugin Manager.
#pragma once

#include <functional>
#include <memory>
#include <vector>

#include <QByteArray>
#include <QLoggingCategory>
#include <QPointer>
#include <QSet>

#include <audiowave/plugin_api.h>

#include "playback/player_api.h"
#include "plugins/manifest.h"
#include "settings/plugin_settings.h"
#include "themes/theme_manager.h"

namespace aw {

class MainWindow;

// Šta aplikacija daje pluginovima. `window` je obavezan; ostalo može izostati (testovi).
struct PluginHost {
    MainWindow* window = nullptr;
    ThemeManager* themes = nullptr;
    QString dataRoot;       // ~/.local/share/audiowave-next/plugin-data
    QString settingsRoot;   // ~/.config/audiowave-next/plugins (prazno = podešavanja samo u memoriji)
};

using ErrorSink = std::function<void(const QString& key, const QString& message)>;

plugin::Track pluginTrack(const NowPlaying& track);
plugin::ThemeInfo themeInfo(const Theme& theme);

class PluginContextImpl final : public plugin::Context,
                                private plugin::Player,
                                private plugin::Playlists,
                                private plugin::Ui,
                                private plugin::Themes,
                                private plugin::Settings {
public:
    PluginContextImpl(PluginManifest manifest, const PluginHost& host, ErrorSink onError);
    ~PluginContextImpl();
    PluginContextImpl(const PluginContextImpl&) = delete;
    PluginContextImpl& operator=(const PluginContextImpl&) = delete;

    const PluginManifest& manifest() const { return manifest_; }
    const PluginHost& host() const { return host_; }
    // Podešavanja kao JSON objekat aplikacije (za ugrađene pluginove kojima treba aw::PluginSettings).
    PluginSettings& rawSettings() { return *settings_; }
    // Uklanja sve registracije plugina (poziva PluginManager posle `deactivate`).
    void close();
    // Da li se trenutno izvršava povratni poziv ovog plugina (tada se objekti brišu odloženo).
    bool busy() const { return busy_ > 0; }

    // ---- plugin::Context ---------------------------------------------------------------------
    QString id() const override { return manifest_.id; }
    QString name() const override { return manifest_.name; }
    QString version() const override { return manifest_.version; }
    const QLoggingCategory& log() const override { return *log_; }
    QObject* qobject() const override { return qobject_; }
    QWidget* window() const override;
    QString dataDir() override;
    plugin::Settings& settings() override { return *this; }
    plugin::Player& player() override { return *this; }
    plugin::Playlists& playlists() override { return *this; }
    plugin::Ui& ui() override { return *this; }
    plugin::Themes& themes() override { return *this; }
    bool closed() const override { return closed_; }
    void reportError(const QString& message) override;
    void onCleanup(std::function<void()> cleanup) override;

    plugin::Unsubscribe onTrackChanged(std::function<void(const std::optional<plugin::Track>&)> callback) override;
    plugin::Unsubscribe onTrackUpdated(std::function<void(const plugin::Track&)> callback) override;
    plugin::Unsubscribe onStateChanged(std::function<void(const QString&)> callback) override;
    plugin::Unsubscribe onStreamTitleChanged(std::function<void(const QString&)> callback) override;
    plugin::Unsubscribe onSeeked(std::function<void(qint64)> callback) override;
    plugin::Unsubscribe onVolumeChanged(std::function<void(double)> callback) override;
    plugin::Unsubscribe onModesChanged(std::function<void(bool, const QString&)> callback) override;
    plugin::Unsubscribe onThemeChanged(std::function<void(const plugin::ThemeInfo&)> callback) override;

    std::optional<plugin::ThemeInfo> theme() const override;
    QColor color(const QString& token) const override;
    QIcon icon(const QString& name) const override;

    QAction* addAction(const QString& text, std::function<void()> callback,
                       const plugin::ActionOptions& options = {}) override;
    QMenu* addMenu(const QString& title, const QString& icon = {}) override;
    QDockWidget* addPanel(const QString& title, QWidget* widget, const plugin::PanelOptions& options = {}) override;
    void showStatus(const QString& text, int timeoutMs = 5000) override;
    void singleShot(int delayMs, std::function<void()> callback) override;
    QMimeData* trackDragData(const QList<plugin::Track>& tracks) const override;

    // Izvršava povratni poziv plugina: greška se prijavljuje, a posle isključivanja se poziv preskače.
    void call(const std::function<void()>& callback);

private:
    // ---- plugin::Player ----------------------------------------------------------------------
    QString state() const override;
    std::optional<plugin::Track> current() const override;
    std::optional<plugin::Format> format() const override;
    QString streamTitle() const override;
    qint64 positionMs() const override;
    std::optional<qint64> durationMs() const override;
    bool seekable() const override;
    double volume() const override;
    void setVolume(double volume) override;
    bool muted() const override;
    void setMuted(bool muted) override;
    void play() override;
    void pause() override;
    void togglePlayPause() override;
    void stop() override;
    bool next() override;
    bool previous() override;
    void seek(qint64 ms) override;
    bool shuffle() const override;
    void setShuffle(bool enabled) override;
    QString repeat() const override;
    void setRepeat(const QString& mode) override;
    bool stopAfterCurrent() const override;
    void setStopAfterCurrent(bool enabled) override;

    // ---- plugin::Playlists -------------------------------------------------------------------
    QStringList names() const override;
    QString activeName() const override;
    void play(const plugin::Track& track, const QString& playlist = {}) override;
    int add(const QList<plugin::Track>& tracks, const QString& playlist = {}, bool play = false) override;
    void setStreamIcon(const QString& streamUri, const QString& iconUrl) override;
    PlaylistPtr target(const QString& name);

    // ---- plugin::Ui --------------------------------------------------------------------------
    void moveCursor(int delta) override;
    void playSelected() override;
    void showPlaying() override;
    void switchPlaylist(int delta) override;
    void showWindow() override;
    bool windowActive() const override;

    // ---- plugin::Themes ----------------------------------------------------------------------
    bool available() const override { return host_.themes != nullptr; }
    QStringList requiredTokens() const override;
    QStringList optionalTokens() const override;
    QString describe(const QString& token) const override;
    QList<plugin::ThemeInfo> list() const override;
    QString selectedId() const override;
    QString folder() const override;
    QJsonObject document(const QString& themeId) const override;
    std::pair<plugin::ThemeInfo, QList<plugin::ContrastProblem>> check(const QJsonObject& document) const override;
    void preview(const QJsonObject& document) override;
    void endPreview() override;
    bool previewing() const override;
    plugin::ThemeInfo save(const QJsonObject& document, bool apply = true) override;
    void apply(const QString& themeId) override;
    void deleteTheme(const QString& themeId) override;
    ThemeManager& requireThemes() const;
    Theme parseTheme(const QJsonObject& document) const;

    // ---- plugin::Settings --------------------------------------------------------------------
    QJsonValue value(const QString& key, const QJsonValue& fallback = {}) const override;
    void setValue(const QString& key, const QJsonValue& value) override;
    void remove(const QString& key) override;
    bool contains(const QString& key) const override;
    QStringList keys() const override;
    void save() override;

    // ---- pomoćno -----------------------------------------------------------------------------
    PlayerApi* api() const;
    QSet<QString> takenShortcuts() const;
    void dispose(QObject* object) const;

    PluginManifest manifest_;
    PluginHost host_;
    ErrorSink onError_;
    QByteArray logName_;
    std::unique_ptr<QLoggingCategory> log_;
    QPointer<QObject> qobject_;
    std::unique_ptr<PluginSettings> settings_;
    std::vector<std::function<void()>> cleanups_;
    bool closed_ = false;
    bool previewStarted_ = false;
    int busy_ = 0;
    int panels_ = 0;
};

}  // namespace aw
