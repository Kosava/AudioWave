// cpp/gui/themes/theme.h
// Model teme: semantički tokeni boja, izvedene boje, učitavanje iz JSON-a i provera kontrasta.
//
// Tema u JSON-u zadaje osnovne tokene (requiredTokens); ostali (hover, pressed, groove…) se
// izvode mešanjem, ali svaki može i da se zada ručno. Korisnička tema može da nasledi ugrađenu
// (`"base": "nord"`) i promeni samo nekoliko boja. Format je isti kao u Python verziji:
//
//     {"schema": 1, "id": "my-nord", "name": "My Nord", "base": "nord",
//      "colors": {"accent": "#b48ead"}}
//
// Tokeni za gradijente (izgled prenet iz stare PyQt6 verzije) su takođe izvedeni, pa stare i
// korisničke teme rade bez izmene:
//   accent_alt                 druga boja gradijenta progress bara i play dugmeta (podrazumevano = accent)
//   player_top, player_bottom  dijagonalni gradijent pozadine plejera (podrazumevano = raised)
//   player_text                tekst, ikone i progress bar na plejeru (podrazumevano = text)
//   title                      boja naslova pesme u plejeru (podrazumevano = player_text)
//   on_accent                  ikona na play dugmetu (podrazumevano: bela ili crna, šta se bolje vidi)
//   radio                      tab radio plejliste i oznaka LIVE (podrazumevano: warning)
#pragma once

#include <memory>
#include <stdexcept>

#include <QHash>
#include <QJsonObject>
#include <QJsonValue>
#include <QList>
#include <QMap>
#include <QMetaType>
#include <QString>
#include <QStringList>

#include "themes/colors.h"

namespace aw {

inline constexpr int kThemeSchema = 1;

// Osnovni tokeni (moraju biti zadati), izvedeni tokeni i svi zajedno, redom.
const QStringList& requiredTokens();
const QStringList& derivedTokens();
const QStringList& allTokens();
// Opis tokena za uređivač tema („Window background, menu bar and status bar“).
QString tokenDescription(const QString& token);

// Neispravan opis teme (poruka kaže šta tačno ne valja).
class ThemeError : public std::runtime_error {
public:
    explicit ThemeError(const QString& message) : std::runtime_error(message.toStdString()), message_(message) {}
    QString message() const { return message_; }

private:
    QString message_;
};

struct ContrastRule {
    QString foreground;
    QString background;
    double minimum;
    QString purpose;
};

// Pravila čitljivosti koja svaka ugrađena tema mora da ispuni (proverava se testovima).
// 4.5 je WCAG AA za običan tekst; 3.0 za grafičke elemente (ikone, progress bar).
const QList<ContrastRule>& contrastRules();

struct Theme {
    QString id;
    QString name;
    bool dark = true;
    QHash<QString, Rgba> colors;      // svi tokeni (osnovni i izvedeni)
    QMap<QString, QString> authored;  // boje zadate u fajlu (i nasleđene), pre izvođenja
    int radius = 6;
    bool builtin = false;
    QString source;                   // fajl teme (prazno za temu koja nije iz fajla)

    Rgba color(const QString& token) const { return colors.value(token); }
    QString hex(const QString& token) const { return colors.value(token).hex(); }
    QStringList contrastProblems() const;

    // Poređenje bez `source` (kao dataclass sa compare=False).
    bool operator==(const Theme& other) const {
        return id == other.id && name == other.name && dark == other.dark && colors == other.colors &&
               authored == other.authored && radius == other.radius && builtin == other.builtin;
    }
};

using ThemePtr = std::shared_ptr<const Theme>;
using ThemeMap = QHash<QString, ThemePtr>;

// Svi tokeni: zadati se koriste kakvi jesu, ostali se izvode iz osnovnih.
QHash<QString, Rgba> deriveColors(const QMap<QString, QString>& authored, bool dark);

// Pravi temu iz JSON dokumenta; ThemeError opisuje prvu grešku.
Theme parseTheme(const QJsonValue& document, const QString& where = QStringLiteral("theme"),
                 const ThemeMap* bases = nullptr, bool builtin = false, const QString& source = {});
// Čita JSON fajl teme (iz foldera ili iz Qt resursa).
Theme loadThemeFile(const QString& path, const ThemeMap* bases = nullptr, bool builtin = false);
// JSON opis teme (kao fajl u folderu tema): zadate boje, bez izvedenih.
QJsonObject themeDocument(const Theme& theme);

}  // namespace aw

Q_DECLARE_METATYPE(aw::ThemePtr)
