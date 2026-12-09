// cpp/plugins/builtin/lyrics/lyrics_plugin.h
// Lyrics: tekst pesme koja svira, u panelu (Plugins → Lyrics, Ctrl+Shift+L).
//
// Redosled izvora za fajl: .lrc/.txt pored pesme → keš → LRCLIB (ako je pretraga na mreži
// uključena). Za internet radio upit se pravi iz naslova koji stanica šalje („Izvođač - Naslov“).
// Tekst se traži samo dok je panel otvoren; zatvoren panel ne koristi mrežu ni tajmer.
#pragma once

#include <memory>
#include <optional>

#include <QDockWidget>
#include <QPointer>
#include <QStringList>

#include <audiowave/plugin_api.h>

#include "lyrics/lrclib.h"
#include "lyrics/lyrics_panel.h"
#include "lyrics/lyrics_store.h"

class QTimer;

namespace aw::builtin {

inline constexpr int kLyricsFollowIntervalMs = 200;

class LyricsPlugin : public plugin::Plugin {
public:
    void activate(plugin::Context& ctx) override;
    void deactivate() override;
    QWidget* createSettingsWidget(QWidget* parent) override;
    bool hasSettings() const override { return true; }

    // Tekst za pesmu koja svira (ako je panel otvoren i pesma se promenila).
    void refresh(bool force = false);
    // Upisuje prikazan tekst kao .lrc pored pesme; vraća putanju (prazno ako nije uspelo).
    QString saveSidecar();
    // Zaboravlja koja je pesma prikazana (sledeći refresh ponovo učitava).
    void forgetShown() { identity_.reset(); }

    LyricsPanel* panel() const { return panel_; }
    QDockWidget* dock() const { return dock_; }
    QTimer* timer() const { return timer_; }
    LyricsCache* cache() const { return cache_.get(); }
    LrclibClient* client() const { return client_; }
    int lookups() const { return lookups_; }

private:
    bool online() const;
    QColor accent() const;
    void loadFile(const plugin::Track& track, bool force);
    void loadStream(const plugin::Track& track, const QString& streamTitle, bool force);
    void lookup(const LyricsQuery& query, bool force);
    void manualSearch(const QString& text);
    void onFound(int number, const LyricsQuery& query, const std::optional<Lyrics>& lyrics);
    void onFailed(int number, const QString& message);
    void show(const Lyrics& lyrics);
    void showMissing(const LyricsQuery& query);
    void updateTimer();
    void follow();
    void seek(qint64 ms);
    void onVisibility(bool visible);

    plugin::Context* ctx_ = nullptr;
    std::unique_ptr<LyricsCache> cache_;
    LrclibClient* client_ = nullptr;
    QPointer<LyricsPanel> panel_;
    QPointer<QDockWidget> dock_;
    QTimer* timer_ = nullptr;
    std::optional<QStringList> identity_;   // pesma za koju je tekst prikazan
    std::optional<int> pending_;
    QString heading_;
    QString song_;   // lokalni fajl pesme (prazno za radio)
    int lookups_ = 0;
};

}  // namespace aw::builtin
