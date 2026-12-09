// cpp/plugins/builtin/desktop/desktop_plugins.cpp
#include "desktop/desktop_plugins.h"

#include <QCheckBox>
#include <QFormLayout>
#include <QSpinBox>
#include <QWidget>

#include "integration/mpris.h"
#include "integration/notifications.h"
#include "main_window.h"
#include "plugins/plugin_context.h"

namespace aw::builtin {

namespace {

PluginContextImpl& internal(plugin::Context& ctx) {
    return dynamic_cast<PluginContextImpl&>(ctx);
}

}  // namespace

// ---- MPRIS -----------------------------------------------------------------------------------

void MprisPlugin::activate(plugin::Context& ctx) {
    MainWindow* window = internal(ctx).host().window;
    service_ = new MprisService(window->playerApi(), window->bus(), [window] { window->showWindow(); },
                                [window] { window->quitApp(); }, ctx.qobject());
    QString why;
    if (!service_->start(&why)) throw plugin::PluginError(why);
}

void MprisPlugin::deactivate() {
    if (service_ != nullptr) service_->stop();   // objekat briše kontekst (roditelj je ctx.qobject())
}

// ---- obaveštenja -------------------------------------------------------------------------------

void NotificationsPlugin::activate(plugin::Context& ctx) {
    ctx_ = &ctx;
    PluginContextImpl& impl = internal(ctx);
    MainWindow* window = impl.host().window;
    service_ = new NotificationsService(window->playerApi(), window->bus(), &impl.rawSettings(),
                                        [window] { return window->isActiveWindow() && !window->isMinimized(); },
                                        ctx.qobject());
    QString why;
    if (!service_->start(&why)) throw plugin::PluginError(why);
}

void NotificationsPlugin::deactivate() {
    if (service_ != nullptr) service_->stop();
}

QWidget* NotificationsPlugin::createSettingsWidget(QWidget* parent) {
    auto* widget = new QWidget(parent);
    auto* form = new QFormLayout(widget);
    auto* hidden = new QCheckBox(QStringLiteral("Only when the AudioWave window is not in front"), widget);
    hidden->setObjectName(QStringLiteral("onlyWhenHidden"));
    hidden->setChecked(ctx_->settings().boolValue(QStringLiteral("only_when_hidden"), true));
    QObject::connect(hidden, &QCheckBox::toggled, widget,
                     [this](bool on) { ctx_->settings().setValue(QStringLiteral("only_when_hidden"), on); });
    auto* timeout = new QSpinBox(widget);
    timeout->setObjectName(QStringLiteral("timeoutSeconds"));
    timeout->setRange(0, 60);
    timeout->setSuffix(QStringLiteral(" s"));
    timeout->setSpecialValueText(QStringLiteral("Desktop default"));
    timeout->setValue(ctx_->settings().intValue(QStringLiteral("timeout_seconds"), kDefaultNotificationTimeoutS));
    QObject::connect(timeout, &QSpinBox::valueChanged, widget,
                     [this](int value) { ctx_->settings().setValue(QStringLiteral("timeout_seconds"), value); });
    form->addRow(hidden);
    form->addRow(QStringLiteral("Show for:"), timeout);
    return widget;
}

}  // namespace aw::builtin
