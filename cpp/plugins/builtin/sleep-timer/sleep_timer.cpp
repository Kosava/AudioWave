// cpp/plugins/builtin/sleep-timer/sleep_timer.cpp
#include "sleep-timer/sleep_timer.h"

#include <algorithm>
#include <cmath>

#include <QAction>
#include <QComboBox>
#include <QFormLayout>
#include <QInputDialog>
#include <QMenu>
#include <QSpinBox>
#include <QTimer>
#include <QWidget>

namespace aw::builtin {

namespace {

const std::pair<int, const char*> kPresets[] = {
    {15, "15 Minutes"}, {30, "30 Minutes"}, {45, "45 Minutes"}, {60, "1 Hour"}, {90, "90 Minutes"}};

const QList<std::pair<QString, QString>>& actions() {
    static const QList<std::pair<QString, QString>> list{{QStringLiteral("stop"), QStringLiteral("Stop playback")},
                                                         {QStringLiteral("pause"), QStringLiteral("Pause playback")}};
    return list;
}

}  // namespace

QString formatRemaining(double seconds) {
    const int whole = std::max(static_cast<int>(seconds + 0.999), 0);
    if (whole < 60) return QStringLiteral("%1 s").arg(whole);
    const int minutes = (whole + 59) / 60;
    if (minutes < 60) return QStringLiteral("%1 min").arg(minutes);
    return QStringLiteral("%1 h %2 min").arg(minutes / 60).arg(minutes % 60, 2, 10, QLatin1Char('0'));
}

void SleepTimerPlugin::activate(plugin::Context& ctx) {
    ctx_ = &ctx;
    clock_.start();
    tick_ = new QTimer(ctx.qobject());
    tick_->setInterval(1000);
    QObject::connect(tick_, &QTimer::timeout, ctx.qobject(), ctx.guard([this] { onTick(); }));
    fade_ = new QTimer(ctx.qobject());
    QObject::connect(fade_, &QTimer::timeout, ctx.qobject(), ctx.guard([this] { onFadeStep(); }));

    menu_ = ctx.addMenu(QStringLiteral("Sleep Timer"), QStringLiteral("timer"));
    for (const auto& [minutes, label] : kPresets) {
        ctx.addAction(QString::fromLatin1(label), [this, m = minutes] { start(m * 60.0); }, plugin::ActionOptions::inMenu(menu_));
    }
    ctx.addAction(QStringLiteral("Custom…"), [this] { askCustom(); }, plugin::ActionOptions::inMenu(menu_));
    menu_->addSeparator();
    cancelAction_ = ctx.addAction(QStringLiteral("Cancel Timer"), [this] { cancel(); }, plugin::ActionOptions::inMenu(menu_));
    updateMenu();
}

void SleepTimerPlugin::deactivate() {
    if (fadeFrom_) ctx_->player().setVolume(*fadeFrom_);   // isključivanje usred utišavanja vraća jačinu
    fadeFrom_.reset();
    deadlineMs_.reset();
}

std::optional<double> SleepTimerPlugin::remaining() const {
    if (!deadlineMs_) return std::nullopt;
    return std::max(static_cast<double>(*deadlineMs_ - clock_.elapsed()) / 1000.0, 0.0);
}

void SleepTimerPlugin::start(double seconds) {
    abortFade();
    deadlineMs_ = clock_.elapsed() + static_cast<qint64>(seconds * 1000.0);
    tick_->start();
    const QString verb = action() == u"pause" ? QStringLiteral("pauses") : QStringLiteral("stops");
    ctx_->showStatus(QStringLiteral("Sleep timer: playback %1 in %2").arg(verb, formatRemaining(seconds)));
    updateMenu();
}

void SleepTimerPlugin::cancel() {
    const bool wasRunning = deadlineMs_.has_value() || fadeFrom_.has_value();
    abortFade();
    deadlineMs_.reset();
    tick_->stop();
    updateMenu();
    if (wasRunning) ctx_->showStatus(QStringLiteral("Sleep timer cancelled"));
}

void SleepTimerPlugin::expireNow() {
    if (!deadlineMs_) return;
    deadlineMs_ = clock_.elapsed();
    onTick();
}

QString SleepTimerPlugin::action() const {
    const QString value = ctx_->settings().stringValue(QStringLiteral("action"), QStringLiteral("stop"));
    return value == u"pause" ? value : QStringLiteral("stop");
}

int SleepTimerPlugin::fadeSeconds() const {
    const int value = ctx_->settings().intValue(QStringLiteral("fade_seconds"), kSleepDefaultFadeS);
    return value >= 0 && value <= 120 ? value : kSleepDefaultFadeS;
}

void SleepTimerPlugin::askCustom() {
    bool ok = false;
    const int minutes = QInputDialog::getInt(ctx_->window(), QStringLiteral("Sleep Timer"),
                                             QStringLiteral("Stop playback after (minutes):"),
                                             ctx_->settings().intValue(QStringLiteral("custom_minutes"), 20), 1, 720, 1, &ok);
    if (ok) {
        ctx_->settings().setValue(QStringLiteral("custom_minutes"), minutes);
        start(minutes * 60.0);
    }
}

void SleepTimerPlugin::updateMenu() {
    if (!menu_) return;
    const std::optional<double> left = remaining();
    if (fadeFrom_) {
        menu_->setTitle(QStringLiteral("Sleep Timer (fading out…)"));
    } else if (!left) {
        menu_->setTitle(QStringLiteral("Sleep Timer"));
    } else {
        menu_->setTitle(QStringLiteral("Sleep Timer (%1 left)").arg(formatRemaining(*left)));
    }
    if (cancelAction_) cancelAction_->setEnabled(left.has_value() || fadeFrom_.has_value());
}

void SleepTimerPlugin::onTick() {
    const std::optional<double> left = remaining();
    if (!left) {
        tick_->stop();
    } else if (*left <= 0) {
        tick_->stop();
        deadlineMs_.reset();
        expire();
    }
    updateMenu();
}

void SleepTimerPlugin::expire() {
    plugin::Player& player = ctx_->player();
    const int fade = fadeSeconds();
    if (player.state() != u"playing" || fade == 0) {
        finish();
        return;
    }
    fadeFrom_ = player.volume();
    fadeStep_ = 0;
    fade_->setInterval(std::max(fade * 1000 / kSleepFadeSteps, 10));
    fade_->start();
    updateMenu();
}

void SleepTimerPlugin::onFadeStep() {
    if (!fadeFrom_) {
        fade_->stop();
        return;
    }
    ++fadeStep_;
    const double level = *fadeFrom_ * std::max(1.0 - static_cast<double>(fadeStep_) / kSleepFadeSteps, 0.0);
    ctx_->player().setVolume(level);
    if (fadeStep_ >= kSleepFadeSteps) finish();
}

void SleepTimerPlugin::finish() {
    plugin::Player& player = ctx_->player();
    const bool pause = action() == u"pause";
    if (player.state() == u"playing" || player.state() == u"opening") {
        if (pause) {
            player.pause();
        } else {
            player.stop();
        }
    }
    abortFade();
    updateMenu();
    ctx_->showStatus(QStringLiteral("Sleep timer: playback %1").arg(pause ? QStringLiteral("paused") : QStringLiteral("stopped")),
                     8000);
}

void SleepTimerPlugin::abortFade() {
    fade_->stop();
    if (fadeFrom_) {
        ctx_->player().setVolume(*fadeFrom_);
        fadeFrom_.reset();
    }
}

QWidget* SleepTimerPlugin::createSettingsWidget(QWidget* parent) {
    auto* widget = new QWidget(parent);
    auto* form = new QFormLayout(widget);
    auto* fade = new QSpinBox(widget);
    fade->setObjectName(QStringLiteral("fadeSeconds"));
    fade->setRange(0, 120);
    fade->setSuffix(QStringLiteral(" s"));
    fade->setSpecialValueText(QStringLiteral("No fade"));
    fade->setValue(fadeSeconds());
    QObject::connect(fade, &QSpinBox::valueChanged, widget,
                     [this](int value) { ctx_->settings().setValue(QStringLiteral("fade_seconds"), value); });
    auto* choice = new QComboBox(widget);
    choice->setObjectName(QStringLiteral("action"));
    for (const auto& [key, label] : actions()) choice->addItem(label, key);
    choice->setCurrentIndex(std::max(choice->findData(action()), 0));
    QObject::connect(choice, &QComboBox::currentIndexChanged, widget, [this, choice](int) {
        ctx_->settings().setValue(QStringLiteral("action"), choice->currentData().toString());
    });
    form->addRow(QStringLiteral("Fade out over:"), fade);
    form->addRow(QStringLiteral("When the time is up:"), choice);
    return widget;
}

}  // namespace aw::builtin
