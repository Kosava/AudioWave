// cpp/gui/themes/theme_manager.h
// ThemeManager: registar tema (ugrađene + korisničke) i primena teme na celu aplikaciju bez restarta.
//
// Primena teme:
// 1. upiše male SVG ikone u bojama teme (strelice, kvačica, zatvaranje taba) u keš,
//    jer ih QSS može da koristi samo kao fajlove;
// 2. postavi QPalette i stylesheet na QApplication — Qt sam ponovo iscrta sve prozore,
//    menije i dijaloge;
// 3. emituje `themeChanged`, da prozor ponovo oboji SVG ikone akcija.
//
// Korisničke teme su JSON fajlovi u `$XDG_DATA_HOME/audiowave-next/themes/`. Lista se ponovo
// čita pri otvaranju menija tema, pa izmena fajla aktivne teme odmah menja izgled. Neispravan
// fajl se preskače, uz poruku u logu. Ugrađene teme i base.qss su u Qt resursima (:/themes/).
//
// Dijalozi (Preferences, Equalizer, Plugin Manager, Theme Creator, Track Info, poruke…) ne prate
// šarene teme: uvek dobijaju mirnu temu iste svetline (tamna tema → Graphite, svetla → Arctic Light),
// da ostanu čitljivi uz svaku temu. ThemeManager to radi sam, filterom događaja na aplikaciji.
#pragma once

#include <QColor>
#include <QHash>
#include <QJsonValue>
#include <QList>
#include <QObject>
#include <QPalette>
#include <QString>
#include <QStringList>

#include "themes/theme.h"

namespace aw {

inline const QString kDefaultTheme = QStringLiteral("midnight");
// Teme za dijaloge (uz tamnu, odnosno svetlu temu prozora).
inline const QString kDialogDarkTheme = QStringLiteral("graphite");
inline const QString kDialogLightTheme = QStringLiteral("arctic-light");

// Ugrađene teme, redom kao u meniju.
const QStringList& builtinThemeIds();
// Sve ugrađene teme iz resursa; baca ThemeError ako neka ne valja (greška u paketu).
ThemeMap loadBuiltinThemes();
// `${token}`, `${token@40}` (boja sa 40 % neprozirnosti), `${radius}`, `${radius_small}`, `${icon_<ime>}` → vrednosti.
// Baca ThemeError za nepoznat ili neispravan placeholder.
QString renderStylesheet(const Theme& theme, const QString& templateText, const QHash<QString, QString>& assets);

class ThemeManager : public QObject {
    Q_OBJECT

public:
    // `assetDir`: keš SVG ikona za QSS; `userDir`: korisničke teme (prazno = bez njih).
    explicit ThemeManager(QString assetDir, QString userDir = {}, QObject* parent = nullptr);

    QString assetDir() const { return assetDir_; }
    QString userDir() const { return userDir_; }
    // Ugrađene teme (redosledom iz specifikacije), zatim korisničke po imenu.
    QList<ThemePtr> themes() const;
    ThemePtr current() const { return current_; }
    ThemePtr committed() const { return committed_; }
    ThemePtr theme(const QString& id) const;
    // Greške iz poslednjeg čitanja korisničkih tema.
    QStringList errors() const { return errors_; }

    // Ponovo čita korisničke teme. Ako se aktivna promenila ili nestala, odmah se primenjuje nova verzija.
    void reload(bool reapply = true);
    // Primenjuje temu; nepoznat id daje podrazumevanu temu (vraća stvarno primenjenu).
    ThemePtr apply(const QString& id);
    // Da li je prikazana tema samo pregled (nije sačuvana kao izbor korisnika).
    bool previewing() const { return current_ && current_ != committed_; }
    // Prikazuje temu koja još nije sačuvana (uređivač tema); izbor korisnika se ne menja.
    void preview(const ThemePtr& theme);
    // Vraća temu koju je korisnik izabrao pre pregleda.
    void endPreview();

    // Tema iz JSON opisa (sa nasleđivanjem ugrađenih); ThemeError ako opis ne valja.
    Theme parse(const QJsonValue& document, const QString& where = QStringLiteral("theme")) const;
    // Upisuje korisničku temu u folder tema (zamenjuje fajl iste teme) i vraća je iz registra.
    ThemePtr saveUserTheme(const QJsonValue& document);
    void deleteUserTheme(const QString& id);

    // Boja tokena trenutne teme.
    QColor color(const QString& token) const;
    QString styleSheet() const { return styleSheet_; }

    // Mirna tema dijaloga za trenutnu temu i njen stylesheet.
    ThemePtr dialogTheme() const { return dialogTheme_; }
    QString dialogStyleSheet() const { return dialogStyleSheet_; }
    // Primenjuje temu dijaloga na prozor (radi se samo, pri prikazivanju svakog QDialog-a).
    void styleDialog(QWidget* dialog) const;

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

signals:
    void themeChanged(const aw::ThemePtr& theme);

private:
    void show(const ThemePtr& theme);
    QHash<QString, QString> writeAssets(const Theme& theme, const QString& prefix = {});
    void removeStaleAssets(const QStringList& keep);

    QString assetDir_;
    QString userDir_;
    QString template_;
    ThemeMap builtin_;
    ThemeMap user_;
    QStringList errors_;
    ThemePtr current_;
    ThemePtr committed_;   // izabrana tema; za vreme pregleda se razlikuje od current_
    QString styleSheet_;
    ThemePtr dialogTheme_;
    QString dialogStyleSheet_;
    QPalette dialogPalette_;
    QString dialogKey_;    // otisak teme dijaloga; dijalog sa istim otiskom se ne stilizuje ponovo
};

}  // namespace aw
