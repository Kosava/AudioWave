// cpp/gui/dialogs/about_dialog.h
// Help → About: lični „About“ prozor kao u PyQt6 verziji (ui/dialogs/about.py).
//
// Gore zaglavlje u gradijentu sa ikonicom aplikacije, imenom i verzijom (u bojama ikonice, pa
// prati temu), ispod opis, autor, licenca i autorska prava, dugmad GitHub / Project Page,
// „Buy Me a Coffee“ i red sa tehnologijama. Ostatak prozora je u mirnoj temi dijaloga, kao i
// svi ostali dijalozi.
#pragma once

#include <functional>

#include <QColor>
#include <QDialog>
#include <QIcon>
#include <QLabel>
#include <QPushButton>
#include <QUrl>
#include <QWidget>

namespace aw {

// Podaci o programu i autoru (isti kao u PyQt6 verziji).
namespace about {
inline constexpr char16_t kAppName[] = u"AudioWave";
inline constexpr char16_t kDescription[] = u"Modern desktop music player with theme support, inspired by Winamp and AIMP";
inline constexpr char16_t kAuthor[] = u"Košava (Alen)";
inline constexpr char16_t kAuthorGithub[] = u"https://github.com/Kosava";
inline constexpr char16_t kProjectUrl[] = u"https://github.com/Kosava/AudioWave";
inline constexpr char16_t kCoffeeUrl[] = u"https://buymeacoffee.com/kosava";
inline constexpr char16_t kLicense[] = u"MIT License";
inline constexpr char16_t kCopyright[] = u"© 2025–2026 Košava";
}  // namespace about

// Zaglavlje: gradijent, ikonica, ime i verzija se crtaju ručno, pa ih paleta mirne teme ne menja.
class AboutHeader : public QWidget {
    Q_OBJECT

public:
    AboutHeader(QIcon icon, QColor from, QColor to, QColor ink, QString version, QWidget* parent = nullptr);
    QSize sizeHint() const override { return {420, 190}; }
    QColor from() const { return from_; }
    QColor to() const { return to_; }
    QColor ink() const { return ink_; }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    QIcon icon_;
    QColor from_;
    QColor to_;
    QColor ink_;
    QString version_;
};

struct AboutInfo {
    QString version;            // npr. „0.4.1“
    QString backend;            // izlaz zvuka (npr. „PipeWire“), prazno = ne prikazuje se
    QIcon icon;                 // ikonica aplikacije u bojama teme
    QColor from{0x66, 0x7e, 0xea};   // gradijent zaglavlja (podrazumevano kao u PyQt6 verziji)
    QColor to{0x76, 0x4b, 0xa2};
    QColor ink{Qt::white};           // tekst u zaglavlju (u temi: `on_accent`, kao talas na ikonici)
};

class AboutDialog : public QDialog {
    Q_OBJECT

public:
    using UrlOpener = std::function<void(const QUrl&)>;

    // `openUrl`: otvaranje linkova (podrazumevano QDesktopServices; testovi ga zamenjuju).
    explicit AboutDialog(const AboutInfo& info, QWidget* parent = nullptr, UrlOpener openUrl = {});

    AboutHeader* header;
    QLabel* description;
    QLabel* authorValue;
    QLabel* licenseValue;
    QLabel* copyrightValue;
    QPushButton* githubButton;
    QPushButton* projectButton;
    QPushButton* coffeeButton;
    QLabel* techLabel;
    QPushButton* closeButton;

private:
    QPushButton* linkButton(const QString& text, const QString& url);

    UrlOpener openUrl_;
};

}  // namespace aw
