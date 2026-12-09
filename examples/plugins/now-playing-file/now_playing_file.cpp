// examples/plugins/now-playing-file/now_playing_file.cpp
// Primer plugina: upisuje pesmu koja svira u tekstualni fajl (npr. za OBS).
//
// Izgradnja i instalacija (vidi CMakeLists.txt u ovom folderu):
//   cmake -B build -G Ninja && cmake --build build
//   mkdir -p ~/.local/share/audiowave-next/plugins/now-playing-file
//   install -m644 plugin.json build/now-playing-file.so ~/.local/share/audiowave-next/plugins/now-playing-file/
// pa ga uključi u Plugins → Plugin Manager.
#include <QFile>
#include <QObject>

#include <audiowave/plugin_api.h>

namespace {

using namespace aw::plugin;

class NowPlayingFile : public Plugin {
public:
    void activate(Context& ctx) override {
        ctx_ = &ctx;
        path_ = ctx.dataDir() + QStringLiteral("/now-playing.txt");
        ctx.onTrackChanged([this](const std::optional<Track>& track) { write(track); });
        ctx.onTrackUpdated([this](const Track& track) { write(track); });
        ctx.onStateChanged([this](const QString& state) {
            write(state != QStringLiteral("stopped") ? ctx_->player().current() : std::nullopt);
        });
        ctx.addAction(QStringLiteral("Show Now Playing File"), [this] {
            ctx_->showStatus(QStringLiteral("Now playing is written to %1").arg(path_), 10000);
        });
        write(ctx.player().current());
    }

    void deactivate() override { save(QString()); }

private:
    void write(const std::optional<Track>& track) {
        if (!track || ctx_->player().state() == QStringLiteral("stopped")) {
            save(QString());
        } else {
            save(track->artist.isEmpty() ? track->title : track->artist + QStringLiteral(" — ") + track->title);
        }
    }

    void save(const QString& text) {
        QFile file(path_);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            throw PluginError(QStringLiteral("cannot write %1: %2").arg(path_, file.errorString()));
        }
        file.write(text.toUtf8());
    }

    Context* ctx_ = nullptr;
    QString path_;
};

}  // namespace

// Ulazna tačka biblioteke: AudioWave je nalazi preko Qt-ovog sistema pluginova.
class NowPlayingFileFactory : public QObject, public aw::plugin::PluginFactory {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID AudioWavePluginFactory_iid)
    Q_INTERFACES(aw::plugin::PluginFactory)

public:
    aw::plugin::Plugin* create() override { return new NowPlayingFile; }
};

#include "now_playing_file.moc"
