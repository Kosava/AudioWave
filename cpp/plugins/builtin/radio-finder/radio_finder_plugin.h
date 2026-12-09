// cpp/plugins/builtin/radio-finder/radio_finder_plugin.h
// Internet Radio Finder: pretraga stanica iz Radio Browser direktorijuma, puštanje i omiljene.
//
// Panel se otvara iz Plugins → Radio Finder (Ctrl+Shift+R). Mreža se koristi tek kad je panel prvi
// put prikazan, nikad pri samom pokretanju aplikacije dok je panel zatvoren. Puštena stanica ide u
// plejlistu „Radio“ (podešava se); ponovno puštanje iste stanice koristi postojeću stavku.
#pragma once

#include <memory>

#include <QDockWidget>
#include <QPointer>

#include <audiowave/plugin_api.h>

#include "radio-finder/radio_panel.h"
#include "radio-finder/station_info.h"

namespace aw::builtin {

inline const QString kDefaultRadioPlaylist = QStringLiteral("Radio");

class RadioFinderPlugin : public plugin::Plugin {
public:
    void activate(plugin::Context& ctx) override;
    void deactivate() override;
    QWidget* createSettingsWidget(QWidget* parent) override;
    bool hasSettings() const override { return true; }

    void play(const Station& station);
    void addToCurrent(const Station& station);
    // Dijalog sa podacima stanice; ako upravo svira, i sa onim što engine prima. Vlasnik je pozivalac.
    std::unique_ptr<StationInfoDialog> stationInfo(const Station& station);

    RadioBrowserClient* client() const { return client_; }
    FaviconLoader* favicons() const { return favicons_; }
    Favorites* favorites() const { return favorites_.get(); }
    RadioFinderPanel* panel() const { return panel_; }
    QDockWidget* dock() const { return dock_; }
    // Prikaz dijaloga Station Info (testovi ga zamenjuju).
    std::function<void(QDialog*)> exec = [](QDialog* dialog) { dialog->exec(); };

private:
    QString targetPlaylist() const;
    void onVisibility(bool visible);

    plugin::Context* ctx_ = nullptr;
    RadioBrowserClient* client_ = nullptr;
    FaviconLoader* favicons_ = nullptr;
    std::unique_ptr<Favorites> favorites_;
    QPointer<RadioFinderPanel> panel_;
    QPointer<QDockWidget> dock_;
};

}  // namespace aw::builtin
