// cpp/plugins/builtin/sleep-timer/sleep_timer.h
// Sleep Timer: posle izabranog vremena utiša muziku i zaustavi (ili pauzira) reprodukciju.
// Koristi samo javni plugin API, pa služi i kao primer za pisanje pluginova.
#pragma once

#include <optional>

#include <QAction>
#include <QElapsedTimer>
#include <QMenu>
#include <QPointer>
#include <QString>

#include <audiowave/plugin_api.h>

class QTimer;

namespace aw::builtin {

inline constexpr int kSleepDefaultFadeS = 10;
inline constexpr int kSleepFadeSteps = 25;

// "45 s", "12 min", "1 h 05 min" (zaokružuje naviše, kao u Python verziji).
QString formatRemaining(double seconds);

class SleepTimerPlugin : public plugin::Plugin {
public:
    void activate(plugin::Context& ctx) override;
    void deactivate() override;
    QWidget* createSettingsWidget(QWidget* parent) override;
    bool hasSettings() const override { return true; }

    // ---- javno (koristi se i iz testova) ---------------------------------------------------
    std::optional<double> remaining() const;   // sekundi do isteka; nullopt kad tajmer ne radi
    void start(double seconds);
    void cancel();
    bool fading() const { return fadeFrom_.has_value(); }
    QMenu* menu() const { return menu_; }
    QAction* cancelAction() const { return cancelAction_; }
    // Isteklo vreme odmah (testovi ne čekaju minute).
    void expireNow();

private:
    QString action() const;
    int fadeSeconds() const;
    void askCustom();
    void updateMenu();
    void onTick();
    void expire();
    void onFadeStep();
    void finish();
    void abortFade();

    plugin::Context* ctx_ = nullptr;
    QElapsedTimer clock_;
    std::optional<qint64> deadlineMs_;    // u vremenu clock_
    std::optional<double> fadeFrom_;      // jačina pre utišavanja (vraća se posle)
    int fadeStep_ = 0;
    QTimer* tick_ = nullptr;
    QTimer* fade_ = nullptr;
    QPointer<QMenu> menu_;
    QPointer<QAction> cancelAction_;
};

}  // namespace aw::builtin
