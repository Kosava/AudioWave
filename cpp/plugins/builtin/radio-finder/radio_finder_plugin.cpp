// cpp/plugins/builtin/radio-finder/radio_finder_plugin.cpp
#include "radio-finder/radio_finder_plugin.h"

#include <QCheckBox>
#include <QDir>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>

namespace aw::builtin {

namespace {

plugin::Track stationTrack(const Station& station) {
    return {station.url, station.name, {}, {}, {}};
}

// Logotip stanice za prikaz u plejlisti (radio tab).
void registerIcon(plugin::Context& ctx, const Station& station) {
    if (!station.url.isEmpty() && !station.favicon.isEmpty()) ctx.playlists().setStreamIcon(station.url, station.favicon);
}

}  // namespace

void RadioFinderPlugin::activate(plugin::Context& ctx) {
    ctx_ = &ctx;
    const QByteArray agent = QStringLiteral("AudioWaveNext/%1 (radio-finder plugin)").arg(ctx.version()).toUtf8();
    client_ = new RadioBrowserClient(agent, ctx.settings().stringValue(QStringLiteral("server")), ctx.qobject());
    favicons_ = new FaviconLoader(agent, ctx.qobject());
    favorites_ = std::make_unique<Favorites>(ctx.dataDir() + QStringLiteral("/favorites.json"));
    panel_ = new RadioFinderPanel(
        client_, favorites_.get(), favicons_, [&ctx](const QString& name) { return ctx.icon(name); },
        [&ctx] { return ctx.settings().boolValue(QStringLiteral("hide_broken"), true); },
        [&ctx](const QList<Station>& stations) {
            QList<plugin::Track> tracks;
            for (const Station& s : stations) {
                registerIcon(ctx, s);
                tracks.append(stationTrack(s));
            }
            return ctx.trackDragData(tracks);
        });
    QObject::connect(panel_, &RadioFinderPanel::playRequested, ctx.qobject(), ctx.guard([this](const Station& s) { play(s); }));
    QObject::connect(panel_, &RadioFinderPanel::addRequested, ctx.qobject(),
                     ctx.guard([this](const Station& s) { addToCurrent(s); }));
    QObject::connect(panel_, &RadioFinderPanel::infoRequested, ctx.qobject(), ctx.guard([this](const Station& s) {
        const std::unique_ptr<StationInfoDialog> dialog = stationInfo(s);
        exec(dialog.get());
    }));
    plugin::PanelOptions options;
    options.area = QStringLiteral("right");
    options.visible = ctx.settings().boolValue(QStringLiteral("panel_visible"), false);
    options.shortcut = QStringLiteral("Ctrl+Shift+R");
    options.icon = QStringLiteral("radio");
    dock_ = ctx.addPanel(QStringLiteral("Radio Finder"), panel_, options);
    dock_->setObjectName(QStringLiteral("radioFinderPanel"));
    QObject::connect(dock_, &QDockWidget::visibilityChanged, ctx.qobject(), ctx.guard([this](bool visible) { onVisibility(visible); }));
    ctx.onTrackChanged([this](const std::optional<plugin::Track>& track) { panel_->setPlaying(track ? track->uri : QString()); });
    ctx.onThemeChanged([this](const plugin::ThemeInfo&) { panel_->refreshIcons(); });
    if (options.visible) ctx.singleShot(0, [this] { panel_->ensureLoaded(); });   // mreža posle prikaza prozora
    // Omiljene stanice koje su već u plejlistama dobijaju svoje logotipe.
    for (const Station& station : favorites_->stations()) registerIcon(ctx, station);
}

void RadioFinderPlugin::deactivate() {
    if (client_ != nullptr) client_->close();
    if (favicons_ != nullptr) favicons_->close();
}

// ---- radnje ----------------------------------------------------------------------------------

QString RadioFinderPlugin::targetPlaylist() const {
    const QString name = ctx_->settings().stringValue(QStringLiteral("playlist"), kDefaultRadioPlaylist).trimmed();
    return name.isEmpty() ? kDefaultRadioPlaylist : name;
}

void RadioFinderPlugin::play(const Station& station) {
    registerIcon(*ctx_, station);
    ctx_->playlists().play(stationTrack(station), targetPlaylist());
    client_->countClick(station);
    ctx_->showStatus(QStringLiteral("Playing %1").arg(station.name));
}

void RadioFinderPlugin::addToCurrent(const Station& station) {
    registerIcon(*ctx_, station);
    ctx_->playlists().add({stationTrack(station)});
    ctx_->showStatus(QStringLiteral("Added %1 to “%2”").arg(station.name, ctx_->playlists().activeName()));
}

std::unique_ptr<StationInfoDialog> RadioFinderPlugin::stationInfo(const Station& station) {
    const std::optional<plugin::Track> current = ctx_->player().current();
    const bool playing = current && current->uri == station.url;
    return std::make_unique<StationInfoDialog>(station, playing ? ctx_->player().format() : std::nullopt,
                                               playing ? ctx_->player().streamTitle() : QString(), ctx_->window());
}

void RadioFinderPlugin::onVisibility(bool visible) {
    ctx_->settings().setValue(QStringLiteral("panel_visible"), visible);
    if (visible) {
        panel_->ensureLoaded();
        panel_->focusSearch();
    }
}

// ---- podešavanja -----------------------------------------------------------------------------

QWidget* RadioFinderPlugin::createSettingsWidget(QWidget* parent) {
    plugin::Settings& settings = ctx_->settings();
    auto* widget = new QWidget(parent);
    auto* form = new QFormLayout(widget);
    auto* playlist = new QLineEdit(targetPlaylist(), widget);
    playlist->setObjectName(QStringLiteral("playlist"));
    playlist->setPlaceholderText(kDefaultRadioPlaylist);
    QObject::connect(playlist, &QLineEdit::textChanged, widget,
                     [&settings](const QString& text) { settings.setValue(QStringLiteral("playlist"), text.trimmed()); });
    auto* hideBroken = new QCheckBox(QStringLiteral("Hide stations that failed the last check"), widget);
    hideBroken->setObjectName(QStringLiteral("hideBroken"));
    hideBroken->setChecked(settings.boolValue(QStringLiteral("hide_broken"), true));
    QObject::connect(hideBroken, &QCheckBox::toggled, widget,
                     [&settings](bool on) { settings.setValue(QStringLiteral("hide_broken"), on); });
    auto* server = new QLineEdit(settings.stringValue(QStringLiteral("server")), widget);
    server->setObjectName(QStringLiteral("server"));
    server->setPlaceholderText(QStringLiteral("Automatic (radio-browser.info)"));
    server->setToolTip(QStringLiteral("Address of your own Radio Browser server, e.g. https://radio.example.com"));
    QObject::connect(server, &QLineEdit::editingFinished, widget, [this, server, &settings] {
        QString value = server->text().trimmed();
        if (!value.isEmpty() && !value.startsWith(QStringLiteral("http://")) && !value.startsWith(QStringLiteral("https://"))) {
            value = QStringLiteral("https://") + value;
        }
        settings.setValue(QStringLiteral("server"), value);
        client_->setServer(value);
    });
    auto* note = new QLabel(QStringLiteral("Favorites are stored in %1").arg(QDir::toNativeSeparators(favorites_->path())), widget);
    note->setWordWrap(true);
    form->addRow(QStringLiteral("Play stations in playlist:"), playlist);
    form->addRow(hideBroken);
    form->addRow(QStringLiteral("Server:"), server);
    form->addRow(note);
    return widget;
}

}  // namespace aw::builtin
