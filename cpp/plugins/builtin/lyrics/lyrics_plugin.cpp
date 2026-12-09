// cpp/plugins/builtin/lyrics/lyrics_plugin.cpp
#include "lyrics/lyrics_plugin.h"

#include <cmath>

#include <QCheckBox>
#include <QDir>
#include <QDockWidget>
#include <QFileInfo>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTimer>

namespace aw::builtin {

void LyricsPlugin::activate(plugin::Context& ctx) {
    ctx_ = &ctx;
    cache_ = std::make_unique<LyricsCache>(ctx.dataDir() + QStringLiteral("/cache"));
    const QByteArray agent = QStringLiteral("AudioWaveNext/%1 (lyrics plugin)").arg(ctx.version()).toUtf8();
    client_ = new LrclibClient(agent, ctx.settings().stringValue(QStringLiteral("server")), ctx.qobject());
    client_->onFound = ctx.guard([this](int number, const LyricsQuery& query, const std::optional<Lyrics>& lyrics) {
        onFound(number, query, lyrics);
    });
    client_->onFailed = ctx.guard([this](int number, const LyricsQuery&, const QString& message) { onFailed(number, message); });

    panel_ = new LyricsPanel(accent());
    QObject::connect(panel_, &LyricsPanel::seekRequested, ctx.qobject(), ctx.guard([this](qint64 ms) { seek(ms); }));
    QObject::connect(panel_, &LyricsPanel::searchRequested, ctx.qobject(),
                     ctx.guard([this](const QString& text) { manualSearch(text); }));
    QObject::connect(panel_, &LyricsPanel::saveRequested, ctx.qobject(), ctx.guard([this] { saveSidecar(); }));
    plugin::PanelOptions options;
    options.area = QStringLiteral("right");
    options.visible = ctx.settings().boolValue(QStringLiteral("panel_visible"), false);
    options.shortcut = QStringLiteral("Ctrl+Shift+L");
    options.icon = QStringLiteral("lyrics");
    dock_ = ctx.addPanel(QStringLiteral("Lyrics"), panel_, options);
    dock_->setObjectName(QStringLiteral("lyricsPanel"));
    QObject::connect(dock_, &QDockWidget::visibilityChanged, ctx.qobject(), ctx.guard([this](bool visible) { onVisibility(visible); }));
    timer_ = new QTimer(ctx.qobject());
    timer_->setInterval(kLyricsFollowIntervalMs);
    QObject::connect(timer_, &QTimer::timeout, ctx.qobject(), ctx.guard([this] { follow(); }));

    ctx.onTrackChanged([this](const std::optional<plugin::Track>&) { refresh(); });
    ctx.onTrackUpdated([this](const plugin::Track&) { refresh(); });
    ctx.onStreamTitleChanged([this](const QString&) { refresh(); });
    ctx.onStateChanged([this](const QString&) { updateTimer(); });
    ctx.onSeeked([this](qint64) { follow(); });
    ctx.onThemeChanged([this](const plugin::ThemeInfo&) { panel_->setAccent(accent()); });
    if (options.visible) ctx.singleShot(0, [this] { refresh(); });
}

void LyricsPlugin::deactivate() {
    if (client_ != nullptr) client_->close();
    if (timer_ != nullptr) timer_->stop();
}

// ---- učitavanje ------------------------------------------------------------------------------

bool LyricsPlugin::online() const {
    return ctx_->settings().boolValue(QStringLiteral("online"), true);
}

QColor LyricsPlugin::accent() const {
    const QColor color = ctx_->color(QStringLiteral("accent"));
    return color.isValid() ? color : ctx_->window()->palette().color(QPalette::Highlight);
}

void LyricsPlugin::refresh(bool force) {
    if (!dock_ || !dock_->isVisible()) {
        updateTimer();
        return;
    }
    const std::optional<plugin::Track> track = ctx_->player().current();
    const QString streamTitle = track && track->isStream() ? ctx_->player().streamTitle() : QString();
    std::optional<QStringList> identity;
    if (track) identity = QStringList{track->uri, streamTitle, track->title, track->artist};
    if (!force && identity == identity_) return;
    identity_ = identity;
    client_->cancel();
    pending_.reset();
    song_.clear();
    if (!track) {
        panel_->showMessage(QString(), QStringLiteral("Nothing is playing."));
        updateTimer();
        return;
    }
    if (track->isStream()) {
        loadStream(*track, streamTitle, force);
    } else {
        loadFile(*track, force);
    }
    updateTimer();
}

void LyricsPlugin::loadFile(const plugin::Track& track, bool force) {
    const QString path = localSongPath(track.uri);
    song_ = path;
    QString title = track.title;
    if (title.isEmpty()) title = path.isEmpty() ? track.uri : QFileInfo(path).completeBaseName();
    heading_ = track.artist.isEmpty() ? title : track.artist + QStringLiteral(" – ") + title;
    if (!path.isEmpty()) {
        if (const std::optional<Lyrics> lyrics = readSidecar(path)) {
            panel_->showLyrics(heading_, *lyrics, false, false);
            return;
        }
    }
    if (track.title.isEmpty() || track.artist.isEmpty()) {
        panel_->showMessage(heading_, QStringLiteral("This song has no artist or title tags, so its lyrics can't be looked "
                                                     "up. Type them below to search."));
        panel_->setQueryText(track.artist.isEmpty() ? title : track.artist + QStringLiteral(" - ") + title);
        return;
    }
    std::optional<int> duration;
    if (track.durationMs && *track.durationMs > 0) {
        duration = static_cast<int>(std::nearbyint(static_cast<double>(*track.durationMs) / 1000.0));
    }
    lookup(LyricsQuery{track.title, track.artist, track.album, duration}, force);
}

void LyricsPlugin::loadStream(const plugin::Track& track, const QString& streamTitle, bool force) {
    const QString station = track.title.isEmpty() ? track.uri : track.title;
    const std::optional<LyricsQuery> query = streamTitle.isEmpty() ? std::nullopt : queryFromStreamTitle(streamTitle);
    if (!query) {
        heading_ = station;
        const QString message = streamTitle.isEmpty()
                                    ? QStringLiteral("The station doesn't say which song is playing.")
                                    : QStringLiteral("“%1” doesn't look like Artist - Title.").arg(streamTitle);
        panel_->showMessage(station, message);
        panel_->setQueryText(streamTitle);
        return;
    }
    heading_ = query->label();
    lookup(*query, force);
}

void LyricsPlugin::lookup(const LyricsQuery& query, bool force) {
    panel_->setQueryText(query.artist.isEmpty() ? query.title : query.artist + QStringLiteral(" - ") + query.title);
    if (force) {
        cache_->forget(query.key());
    } else {
        const CacheResult cached = cache_->get(query.key());
        if (const Lyrics* lyrics = std::get_if<Lyrics>(&cached)) {
            show(*lyrics);
            return;
        }
        if (std::holds_alternative<KnownMissing>(cached)) {
            showMissing(query);
            return;
        }
    }
    if (!online()) {
        panel_->showMessage(heading_, QStringLiteral("No lyrics file next to the song. Searching online is turned off in "
                                                     "the plugin settings."));
        return;
    }
    panel_->showMessage(heading_, QStringLiteral("Searching for “%1”…").arg(query.label()));
    ++lookups_;
    pending_ = client_->lookup(query);
}

void LyricsPlugin::manualSearch(const QString& text) {
    if (text.isEmpty()) {
        refresh(true);
        return;
    }
    const std::optional<LyricsQuery> query = parseQueryText(text);
    if (!query) return;
    if (!online()) {
        ctx_->showStatus(QStringLiteral("Searching online is turned off in the Lyrics plugin settings"));
        return;
    }
    heading_ = query->label();
    panel_->showMessage(heading_, QStringLiteral("Searching for “%1”…").arg(query->label()));
    ++lookups_;
    pending_ = client_->lookup(*query);
}

// ---- odgovori --------------------------------------------------------------------------------

void LyricsPlugin::onFound(int number, const LyricsQuery& query, const std::optional<Lyrics>& lyrics) {
    if (pending_ != number) return;
    pending_.reset();
    cache_->put(query.key(), lyrics);
    if (lyrics) {
        show(*lyrics);
    } else {
        showMissing(query);
    }
}

void LyricsPlugin::onFailed(int number, const QString& message) {
    if (pending_ != number) return;
    pending_.reset();
    panel_->showMessage(heading_, QStringLiteral("Lyrics search at %1 failed: %2.").arg(client_->server(), message), true);
}

void LyricsPlugin::show(const Lyrics& lyrics) {
    const bool canSave = !song_.isEmpty() && !lyrics.instrumental && !QFileInfo::exists(sidecarPath(song_)) &&
                         QFileInfo(song_).dir().exists();
    panel_->showLyrics(heading_, lyrics, canSave);
    follow();
    updateTimer();
}

void LyricsPlugin::showMissing(const LyricsQuery& query) {
    panel_->showMessage(heading_,
                        QStringLiteral("No lyrics found for “%1”. Fix the search below if the name is spelled differently.")
                            .arg(query.label()),
                        true);
}

// ---- praćenje i radnje -----------------------------------------------------------------------

void LyricsPlugin::updateTimer() {
    if (timer_ == nullptr) return;
    const std::optional<Lyrics>& lyrics = panel_ ? panel_->lyrics() : std::nullopt;
    const bool run = dock_ && dock_->isVisible() && lyrics && lyrics->synced() && ctx_->player().state() == u"playing";
    if (run && !timer_->isActive()) {
        timer_->start();
    } else if (!run && timer_->isActive()) {
        timer_->stop();
    }
}

void LyricsPlugin::follow() {
    if (panel_) panel_->setPosition(ctx_->player().positionMs());
}

void LyricsPlugin::seek(qint64 ms) {
    if (ctx_->player().seekable()) {
        ctx_->player().seek(ms);
        panel_->setPosition(ms);
    }
}

QString LyricsPlugin::saveSidecar() {
    if (!panel_ || !panel_->lyrics() || song_.isEmpty()) return {};
    QString target;
    try {
        target = writeSidecar(song_, *panel_->lyrics());
    } catch (const std::exception& error) {
        ctx_->showStatus(QStringLiteral("Couldn't save lyrics: %1").arg(QString::fromUtf8(error.what())));
        return {};
    }
    panel_->saveButton->setEnabled(false);
    ctx_->showStatus(QStringLiteral("Saved %1").arg(QFileInfo(target).fileName()));
    return target;
}

void LyricsPlugin::onVisibility(bool visible) {
    ctx_->settings().setValue(QStringLiteral("panel_visible"), visible);
    if (visible) refresh();
    updateTimer();
}

// ---- podešavanja -----------------------------------------------------------------------------

QWidget* LyricsPlugin::createSettingsWidget(QWidget* parent) {
    plugin::Settings& settings = ctx_->settings();
    auto* widget = new QWidget(parent);
    auto* form = new QFormLayout(widget);
    auto* onlineBox = new QCheckBox(QStringLiteral("Search lyrics online (lrclib.net)"), widget);
    onlineBox->setObjectName(QStringLiteral("online"));
    onlineBox->setChecked(online());
    onlineBox->setToolTip(QStringLiteral("When off, only .lrc and .txt files next to your songs are used"));
    QObject::connect(onlineBox, &QCheckBox::toggled, widget, [&settings](bool on) { settings.setValue(QStringLiteral("online"), on); });
    auto* server = new QLineEdit(settings.stringValue(QStringLiteral("server")), widget);
    server->setObjectName(QStringLiteral("server"));
    server->setPlaceholderText(kLrclibServer);
    server->setToolTip(QStringLiteral("Address of another LRCLIB server"));
    QObject::connect(server, &QLineEdit::editingFinished, widget, [this, server, &settings] {
        QString value = server->text().trimmed();
        if (!value.isEmpty() && !value.startsWith(QStringLiteral("http://")) && !value.startsWith(QStringLiteral("https://"))) {
            value = QStringLiteral("https://") + value;
        }
        settings.setValue(QStringLiteral("server"), value);
        client_->setServer(value);
    });
    auto* note = new QLabel(QStringLiteral("Lyrics files named like the song (Song.lrc or Song.txt) are always used first. "
                                           "Found lyrics are remembered in %1.")
                                .arg(QDir::toNativeSeparators(cache_->directory())),
                            widget);
    note->setWordWrap(true);
    form->addRow(onlineBox);
    form->addRow(QStringLiteral("Server:"), server);
    form->addRow(note);
    return widget;
}

}  // namespace aw::builtin
