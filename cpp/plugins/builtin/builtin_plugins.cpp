// cpp/plugins/builtin/builtin_plugins.cpp
// Spisak ugrađenih pluginova: manifest iz resursa (:/plugins/<id>/plugin.json) i funkcija koja
// pravi primerak. Novi ugrađeni plugin se dodaje ovde i u cpp/gui/CMakeLists.txt.
// MPRIS i obaveštenja rade preko D-Bus-a (AW_HAVE_DBUS), a gamepad preko Linux evdev-a
// (AW_HAVE_GAMEPAD); bez njih (npr. na Windowsu) ti pluginovi ne postoje.
#include "plugins/plugin_manager.h"

#ifdef AW_HAVE_DBUS
#include "desktop/desktop_plugins.h"
#endif
#ifdef AW_HAVE_GAMEPAD
#include "gamepad/gamepad_plugin.h"
#endif
#include "lyrics/lyrics_plugin.h"
#include "mini-player/mini_player.h"
#include "radio-finder/radio_finder_plugin.h"
#include "sleep-timer/sleep_timer.h"
#include "theme-creator/theme_creator_plugin.h"

namespace aw {

namespace {

template <typename T>
BuiltinPlugin makeBuiltin(const char* id) {
    return {QStringLiteral(":/plugins/") + QString::fromLatin1(id), {}, [] { return std::make_unique<T>(); }};
}

}  // namespace

QList<BuiltinPlugin> builtinPlugins() {
    QList<BuiltinPlugin> plugins;
#ifdef AW_HAVE_GAMEPAD
    plugins.append(makeBuiltin<builtin::GamepadPlugin>("gamepad"));
#endif
    plugins.append(makeBuiltin<builtin::LyricsPlugin>("lyrics"));
    plugins.append(makeBuiltin<builtin::MiniPlayerPlugin>("mini-player"));
#ifdef AW_HAVE_DBUS
    plugins.append(makeBuiltin<builtin::MprisPlugin>("mpris"));
    plugins.append(makeBuiltin<builtin::NotificationsPlugin>("notifications"));
#endif
    plugins.append(makeBuiltin<builtin::RadioFinderPlugin>("radio-finder"));
    plugins.append(makeBuiltin<builtin::SleepTimerPlugin>("sleep-timer"));
    plugins.append(makeBuiltin<builtin::ThemeCreatorPlugin>("theme-creator"));
    return plugins;
}

}  // namespace aw
