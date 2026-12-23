// cpp/gui/player/player_bar.h
// Gornji deo prozora: podaci o pesmi, progress bar sa vremenom, transport i jačina zvuka.
// Raspored i izgled kao u PyQt6 verziji: centriran naslov i izvođač, progress bar sa vremenom
// ispod, okrugla dugmad (veliko play dugme u sredini) i jačina zvuka; pozadina je gradijent teme.
//
// Dugmad transporta su vezana za akcije glavnog prozora (Transport), pa dugme, meni i prečica
// uvek rade isto i imaju isto stanje (omogućeno/onemogućeno).
#pragma once

#include <functional>
#include <optional>

#include <QAction>
#include <QFrame>
#include <QLabel>
#include <QToolButton>

#include "icons.h"
#include "playback/controller.h"
#include "playback/waveform.h"
#include "settings/config.h"
#include "themes/theme.h"
#include "player/cover_art.h"
#include "player/seek_slider.h"
#include "player/volume_control.h"
#include "widgets/elided_label.h"

namespace aw {

inline const QString kEmptyTitle = QStringLiteral("No track");
inline const QString kEmptySubtitle = QStringLiteral("Double-click a track in the playlist to play it");

struct Transport {
    QAction* playPause = nullptr;
    QAction* stop = nullptr;
    QAction* previous = nullptr;
    QAction* next = nullptr;
    QAction* shuffle = nullptr;
    QAction* repeat = nullptr;
};

class PlayerBar : public QFrame {
    Q_OBJECT

public:
    static constexpr int kCoverSize = 64;
    using NameHint = std::function<QString(const QString& uri)>;

    PlayerBar(PlaybackController* controller, IconProvider* icons, const Transport& transport, QWidget* parent = nullptr,
              CoverLoader* coverLoader = nullptr, NameHint nameHint = {});

    void refreshIcons();
    void showOnlineCover(const QImage& image) { onCover(coverUri_, image); }
    // Prikaz stanja Shuffle i Repeat ("off" | "playlist" | "track") na dugmadima.
    void updateModes(bool shuffle, const QString& repeat);
    // Ponovo ispisuje naslov (npr. kad se u plejlisti promeni ime stanice).
    void refreshTrackText() { showTrackText(); }
    // Izgled progress bara (Preferences → Appearance → Seek bar). Talas pesme daje `waveforms`.
    void applySeekBar(const AppearanceSettings& settings, WaveformService* waveforms);
    // Boje plejera iz teme (tekst i ikone, progress bar, jačina); nullptr = boje iz palete.
    void applyTheme(const Theme* theme);
    QColor iconColor() const;

    QLabel* coverLabel;
    ElidedLabel* titleLabel;
    ElidedLabel* subtitleLabel;
    QLabel* timeLabel;    // proteklo vreme (levo ispod progress bara)
    QLabel* totalLabel;   // trajanje (desno ispod progress bara)
    SeekSlider* seekSlider;
    QToolButton* previousButton = nullptr;
    QToolButton* playButton = nullptr;
    QToolButton* stopButton = nullptr;
    QToolButton* nextButton = nullptr;
    QToolButton* shuffleButton = nullptr;
    QToolButton* favoriteButton = nullptr;
    QToolButton* repeatButton = nullptr;
    VolumeControl* volume;

private:
    QIcon icon(const QString& name) const;       // za dugmad na plejeru (player_text)
    QIcon menuIcon(const QString& name) const;   // za akcije u menijima (boja teksta teme)
    QToolButton* toolButton(const char* name, QAction* action, const QSize& iconSize, int size);
    // Dugmad nisu vezana za akcije preko setDefaultAction: ikone na plejeru su u boji plejera, a iste
    // akcije u meniju Playback u boji teksta. Stanje (omogućeno, uključeno, opis) prati akciju.
    void syncButtons();
    QString buttonIconName(const QToolButton* button) const;
    void showTime(qint64 position);
    void showTrackText();
    void onState(PlaybackState state);
    void onPosition(qint64 ms);
    void onDuration(qint64 ms);
    void onTrack(const EngineTrackInfo& info);
    void onCover(const QString& uri, const QImage& image);
    void onWaveform(const Waveform& waveform);
    void requestWaveform();

    PlaybackController* controller_;
    IconProvider* icons_;
    Transport transport_;
    CoverLoader* coverLoader_;
    NameHint nameHint_;
    std::optional<EngineTrackInfo> info_;
    qint64 duration_ = -1;
    QString repeatMode_ = QStringLiteral("off");
    QString coverUri_;
    WaveformService* waveforms_ = nullptr;
    QWidget* coverBalance_ = nullptr;   // prazno mesto desno, iste širine kao omot (naslov ostaje u sredini)
    QColor iconColor_;                  // tekst i ikone na plejeru (player_text)
    QColor playIconColor_;              // ikona na play dugmetu (on_accent)
};

}  // namespace aw
