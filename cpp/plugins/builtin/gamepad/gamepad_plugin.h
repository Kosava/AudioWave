// cpp/plugins/builtin/gamepad/gamepad_plugin.h
// Gamepad Control: plejer sa kontrolerom (Xbox, PlayStation, 8BitDo… — sve što Linux vidi kao gamepad).
//
// Podrazumevani raspored (menja se u podešavanjima):
//     A — pusti pesmu pod kursorom      B — play/pauza          X — stop        Y — idi na pesmu koja svira
//     D-pad / leva palica gore-dole — kretanje kroz plejlistu (zadržano ponavlja)
//     D-pad levo-desno — premotavanje 5 s     LB / RB — prethodna / sledeća pesma
//     LT / RT — tiše / glasnije               View — mute          Menu — sledeća plejlista
//
// Podrazumevano kontroler upravlja plejerom samo dok je prozor AudioWave-a aktivan, da igranje
// igara ne bi menjalo muziku. Kontroler se može priključiti i izvući bilo kad.
#pragma once

#include <functional>

#include <QHash>
#include <QLabel>
#include <QComboBox>
#include <QMap>
#include <QPointer>
#include <QStringList>

#include <audiowave/plugin_api.h>

#include "gamepad/gamepad_mapper.h"
#include "gamepad/linux_input.h"

class QFileSystemWatcher;
class QTimer;

namespace aw::builtin {

inline constexpr qint64 kGamepadSeekStepMs = 5000;
inline constexpr double kGamepadVolumeStep = 0.03;
inline constexpr int kGamepadPageRows = 10;
inline constexpr int kGamepadRescanDelayMs = 700;   // udev postavlja dozvole malo posle pojave eventN

const QList<std::pair<QString, QString>>& gamepadActionLabels();   // radnja → opis, redom
const QHash<QString, QString>& gamepadDefaultMapping();             // taster → radnja

class GamepadPlugin : public plugin::Plugin {
public:
    void activate(plugin::Context& ctx) override;
    void deactivate() override;
    QWidget* createSettingsWidget(QWidget* parent) override;
    bool hasSettings() const override { return true; }

    QList<InputDevice> devices() const;
    // Otvara novopriključene kontrolere i zatvara one kojih više nema.
    void rescan();
    QHash<QString, QString> mapping() const;
    void setButton(const QString& button, const QString& action);
    bool onlyWhenActive() const;
    QString statusText() const;
    GamepadMapper* mapper() const { return mapper_; }
    const QMap<QString, QString>& problems() const { return problems_; }

    QStringList handled;   // izvršene radnje (dijagnostika i testovi)
    QHash<QString, QPointer<QComboBox>> settingsCombos;
    // Zamenjuju ih testovi (lažni uređaj, prozor u fokusu).
    OpenDevice openDevice = openInputDevice;
    std::function<bool()> windowActive;

private:
    void drop(const QString& path);
    void onLost(const QString& path, const QString& reason);
    void updateRepeating();
    void onPressed(const QString& button, bool repeat);
    void run(const QString& action);
    void seek(qint64 delta);
    void refreshSettingsLabel();

    plugin::Context* ctx_ = nullptr;
    QString devicesFile_;
    QString devDir_;
    GamepadMapper* mapper_ = nullptr;
    QMap<QString, EventReader*> readers_;   // putanja → čitač (redom pronalaženja: vidi order_)
    QStringList order_;
    QMap<QString, QString> problems_;
    QTimer* rescanTimer_ = nullptr;
    QFileSystemWatcher* watcher_ = nullptr;
    QPointer<QLabel> settingsLabel_;
};

}  // namespace aw::builtin
