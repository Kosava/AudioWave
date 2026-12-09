// cpp/gui/window/title_bar.h
// Sopstvena naslovna traka glavnog prozora (kad prozor nema okvir radne površine), u dva stila:
//
//   classic („kao Linux WM“, podrazumevano)
//     ┌──────────────────────────────────────────────────────────┐
//     │ ☰ ◉       Artist - Pesma — AudioWave         _ □ ✕ │  ← gradijent teme (player_top → player_bottom)
//     └──────────────────────────────────────────────────────────┘
//     Kao naslovna traka u labwc/Openbox-u: aktivan prozor ima traku u bojama teme, neaktivan
//     mirnu (boja površine i prigušen tekst). Meniji (File, Edit, View…) su skriveni u jednom
//     meniju, koji otvaraju:
//       • dugme ☰ (može da se isključi u podešavanjima: setMenuButtonVisible),
//       • klik na ikonicu programa,
//       • desni klik bilo gde na traci.
//     Taster Alt privremeno pokazuje klasičan red sa menijima ispod trake (kao u Firefox-u):
//       • kratak pritisak na Alt pokaže red, sledeći (ili Esc, ili klik negde drugde) ga sakrije;
//       • Alt + slovo menija (Alt+F…) odmah otvara taj meni, a red se sakrije kad se meni zatvori.
//     Red sa menijima može i da stoji stalno (setMenuBarAlwaysVisible, View → Always Show Menu Bar).
//
//   modern (kao u PyQt6 verziji)
//     │ ◉ File Edit View …     Artist - Pesma — AudioWave     _ □ ✕ │  (jedan red, boja prozora)
//
// Sakriven red sa menijima nije „hide()“ nego visina 0: traka menija ostaje vidljiva za Qt, pa
// prečice iz menija (i one koje pluginovi dodaju) rade i dok se red ne vidi.
// Prevlačenje trake pomera prozor, dvoklik ga uvećava. Meniji su isti QMenu objekti kao u
// (sakrivenoj) traci menija prozora, pa sve što pluginovi dodaju u menije ovde odmah postoji.
#pragma once

#include <functional>
#include <optional>

#include <QColor>
#include <QElapsedTimer>
#include <QIcon>
#include <QLabel>
#include <QMainWindow>
#include <QMenu>
#include <QMenuBar>
#include <QPoint>
#include <QToolButton>
#include <QWidget>

#include "widgets/elided_label.h"

class QBoxLayout;

namespace aw {

class TitleBar : public QWidget {
    Q_OBJECT

public:
    enum class Style { Classic, Modern };

    static constexpr int kHeight = 36;          // modern: jedan red
    static constexpr int kCaptionHeight = 30;   // classic: red sa naslovom
    static constexpr int kAltTapMs = 400;       // duže držanje Alt-a nije „tap“ (npr. Alt + prevlačenje prozora)
    // Ikona u datoj boji (nevažeća boja = boja teksta iz palete).
    using IconFactory = std::function<QIcon(const QString& name, const QColor& color)>;

    // `menus`: traka menija prozora čiji se meniji prikazuju ovde.
    TitleBar(QMainWindow* window, QMenuBar* menus, IconFactory icons, QWidget* parent = nullptr);
    ~TitleBar() override;

    void setStyle(Style style);
    Style style() const { return style_; }
    static Style styleFromName(const QString& name);   // „modern“ → Modern, sve ostalo → Classic

    // Classic: red sa menijima stalno vidljiv (inače se pokazuje na Alt).
    void setMenuBarAlwaysVisible(bool visible);
    bool menuBarAlwaysVisible() const { return menuBarAlways_; }
    // Classic: dugme ☰ levo od ikonice (bez njega meni otvara klik na ikonicu, desni klik i Alt).
    void setMenuButtonVisible(bool visible);
    bool menuButtonVisible() const { return menuButtonVisible_; }
    // Da li se red sa menijima trenutno vidi (classic); modern ih uvek ima u redu sa naslovom.
    bool menuRowShown() const;
    void revealMenuRow();
    void collapseMenuRow();

    // Glavni meni (☰, klik na ikonicu, desni klik): svi meniji programa kao podmeniji.
    QMenu* mainMenu() const { return mainMenu_; }
    void popupMainMenu(const QPoint& globalPos);

    // Boje teksta i ikona u redu sa naslovom: aktivan i neaktivan prozor (classic); modern koristi `active`.
    void setCaptionColors(const QColor& active, const QColor& inactive);
    QColor captionColor() const;   // boja koja se trenutno koristi

    void setLogo(const QIcon& icon);
    // Ponovo boji ikone dugmadi (posle promene teme).
    void refreshIcons();
    bool active() const { return active_; }

    QWidget* caption;     // red sa dugmetom ☰, logotipom, naslovom i dugmadima prozora
    QToolButton* menuButton;
    QLabel* logo;
    QWidget* menuRow;     // classic: red sa menijima ispod naslova
    QMenuBar* menuBar;
    ElidedLabel* title;
    QToolButton* minimizeButton;
    QToolButton* maximizeButton;
    QToolButton* closeButton;

protected:
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    QToolButton* button(const char* name, const QString& tip);
    void relayout();
    void setActive(bool active);
    void repolish();
    void syncMenus();
    void syncMaximize();
    void toggleMaximize();
    void fillMainMenu();
    void menuClosed();
    bool hidesMenuRow() const;   // classic, red nije stalno vidljiv
    void watchKeys(bool on);
    bool handleKey(QObject* watched, QEvent* event);
    bool isMnemonic(const QKeyEvent* event) const;

    QMainWindow* window_;
    QMenuBar* source_;
    IconFactory icons_;
    QMenu* mainMenu_ = nullptr;
    Style style_ = Style::Classic;
    bool active_ = true;
    bool menuBarAlways_ = false;
    bool menuButtonVisible_ = true;
    bool revealed_ = false;
    QObject* keyWatcher_ = nullptr;   // filter tastera na nivou aplikacije (samo dok se red krije)
    // Alt: pritisnut (i kad), da li je u međuvremenu pritisnut i drugi taster.
    bool altDown_ = false;
    bool altUsed_ = false;
    bool altWasRevealed_ = false;
    QElapsedTimer altTimer_;
    QColor activeColor_;
    QColor inactiveColor_;
    QBoxLayout* captionLayout_ = nullptr;
    std::optional<QPoint> dragFrom_;   // ručno pomeranje kad sistem to ne radi sam
    QIcon logoIcon_;
};

}  // namespace aw
