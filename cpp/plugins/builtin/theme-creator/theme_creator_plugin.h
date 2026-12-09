// cpp/plugins/builtin/theme-creator/theme_creator_plugin.h
// Theme Creator: uređivač tema sa pregledom uživo i proverom čitljivosti (Plugins → Theme Creator…).
// Sačuvana tema je običan JSON fajl u folderu tema, pa radi i kad je plugin isključen.
#pragma once

#include <QPointer>

#include <audiowave/plugin_api.h>

#include "theme-creator/theme_editor.h"

namespace aw::builtin {

class ThemeCreatorPlugin : public plugin::Plugin {
public:
    void activate(plugin::Context& ctx) override;
    void deactivate() override;

    ThemeEditor* openEditor();
    ThemeEditor* editor() const { return editor_; }

private:
    void onSaved(const QString& themeId);

    plugin::Context* ctx_ = nullptr;
    QPointer<ThemeEditor> editor_;
};

}  // namespace aw::builtin
