// cpp/gui/themes/palette.cpp
#include "themes/palette.h"

#include <utility>

namespace aw {

QPalette buildPalette(const Theme& theme) {
    auto c = [&theme](const char* token) { return theme.color(QString::fromLatin1(token)); };
    using Role = QPalette::ColorRole;
    QPalette palette;
    const std::pair<Role, Rgba> roles[] = {
        {Role::Window, c("window")},
        {Role::WindowText, c("text")},
        {Role::Base, c("surface")},
        {Role::AlternateBase, c("surface_alt")},
        {Role::ToolTipBase, c("tooltip")},
        {Role::ToolTipText, c("text")},
        {Role::PlaceholderText, c("text_muted")},
        {Role::Text, c("text")},
        {Role::Button, c("raised")},
        {Role::ButtonText, c("text")},
        {Role::BrightText, c("error")},
        {Role::Highlight, c("selection")},
        {Role::HighlightedText, c("selection_text")},
        {Role::Link, c("accent")},
        {Role::LinkVisited, c("accent")},
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
        {Role::Accent, c("accent")},
#endif
        // Fusion iz ovih crta reljef ivica (dugmad, okviri, checkbox).
        {Role::Light, mix(c("raised"), c("text"), 0.12)},
        {Role::Midlight, mix(c("raised"), c("text"), 0.06)},
        {Role::Mid, c("border")},
        {Role::Dark, mix(c("border"), c("window"), 0.4)},
        {Role::Shadow, mix(c("window"), Rgba{0, 0, 0, 255}, 0.5)},
    };
    for (const auto& [role, color] : roles) palette.setColor(role, color.toQColor());

    // Bez fokusa selekcija ostaje jasno vidljiva (Qt bi je inače posivio).
    palette.setColor(QPalette::Inactive, Role::Highlight, c("selection_inactive").toQColor());
    palette.setColor(QPalette::Inactive, Role::HighlightedText, c("selection_text").toQColor());

    const QColor disabled = c("text_disabled").toQColor();
    for (Role role : {Role::WindowText, Role::Text, Role::ButtonText, Role::HighlightedText, Role::PlaceholderText}) {
        palette.setColor(QPalette::Disabled, role, disabled);
    }
    palette.setColor(QPalette::Disabled, Role::Highlight, mix(c("surface"), c("selection"), 0.5).toQColor());
    palette.setColor(QPalette::Disabled, Role::Button, c("window").toQColor());
    palette.setColor(QPalette::Disabled, Role::Base, c("window").toQColor());
    return palette;
}

}  // namespace aw
