// cpp/gui/themes/wm_theme.h
// Tema za labwc i Openbox u bojama AudioWave teme.
//
// Upisuje ~/.local/share/themes/AudioWave/openbox-3/themerc, pa naslovne trake SVIH prozora
// (koje crta window manager) izgledaju kao AudioWave: aktivan prozor u gradijentu plejera, neaktivan
// mirno, meniji radne površine u bojama teme. Tema se uvek zove „AudioWave“, pa se u rc.xml
// podesi samo jednom; posle svake promene teme labwc se osveži sam (signal SIGHUP, isto što radi
// `labwc --reconfigure`), a Openbox posle `openbox --reconfigure`.
#pragma once

#include <QString>

namespace aw {

struct Theme;

namespace wmtheme {

inline constexpr char16_t kName[] = u"AudioWave";

// Sadržaj fajla themerc za datu temu.
QString themerc(const Theme& theme);
// Podrazumevani folder sa temama (~/.local/share/themes).
QString defaultThemesDir();
// Putanja do themerc fajla u folderu sa temama.
QString themercPath(const QString& themesDir);
// Upisuje temu; vraća putanju do fajla ili prazno (a `error` kaže zašto).
QString write(const Theme& theme, const QString& themesDir, QString* error = nullptr);
// Traži od labwc-a da ponovo učita temu (ako radi pod labwc-om). Vraća da li je poslato.
bool reloadLabwc();
// Isečak za ~/.config/labwc/rc.xml koji uključuje temu.
QString labwcSnippet();

}  // namespace wmtheme
}  // namespace aw
