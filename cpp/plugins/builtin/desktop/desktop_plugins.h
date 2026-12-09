// cpp/plugins/builtin/desktop/desktop_plugins.h
// Integracije sa desktopom kao ugrađeni pluginovi (isti id-jevi kao u Python verziji):
// - "mpris": multimedijalni tasteri, KDE/GNOME media widgeti, playerctl (MprisService);
// - "notifications": obaveštenje kad počne nova pesma (NotificationsService).
// Rade preko D-Bus-a aplikacije, pa koriste unutrašnji kontekst (PluginContextImpl).
#pragma once

#include <audiowave/plugin_api.h>

namespace aw {
class MprisService;
class NotificationsService;
}  // namespace aw

namespace aw::builtin {


class MprisPlugin : public plugin::Plugin {
public:
    void activate(plugin::Context& ctx) override;
    void deactivate() override;
    MprisService* service() const { return service_; }

private:
    MprisService* service_ = nullptr;
};

class NotificationsPlugin : public plugin::Plugin {
public:
    void activate(plugin::Context& ctx) override;
    void deactivate() override;
    QWidget* createSettingsWidget(QWidget* parent) override;
    bool hasSettings() const override { return true; }
    NotificationsService* service() const { return service_; }

private:
    plugin::Context* ctx_ = nullptr;
    NotificationsService* service_ = nullptr;
};

}  // namespace aw::builtin
