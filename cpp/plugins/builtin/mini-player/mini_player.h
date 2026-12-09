// cpp/plugins/builtin/mini-player/mini_player.h
// Mini Player: mali prozor u obliku kapsule — omot, naslov koji klizi kad je predugačak, talas
// pesme kao progress bar i tri dugmeta (prethodna, play/pauza, sledeća).
//
// - Dugmad se pojave kad je miš iznad prozora; u mirovanju talas zauzme celu širinu.
// - Prevlačenje bilo gde pomera prozor, točkić miša menja jačinu, dvoklik vraća veliki prozor,
//   desni klik otvara meni (oblik talasa, uvek iznad ostalih, zatvaranje).
// - Talas je isti kao na progress baru (keš talasa se deli); radio umesto talasa ima puls.
// - Na Wayland-u program sam ne može da stoji iznad drugih prozora ni da bira mesto na ekranu:
//   za labwc u podešavanjima plugina je gotovo pravilo za rc.xml.
//
// Ugrađeni plugin: pored javnog API-ja koristi i delove glavnog prozora (kontroler reprodukcije,
// omote, talase), kao i progress bar.
#pragma once

#include <memory>
#include <optional>

#include <QPointer>
#include <QTimer>
#include <QToolButton>
#include <QWidget>

#include <audiowave/plugin_api.h>

#include "playback/audio_engine.h"
#include "player/seek_slider.h"

class QAction;
class QLabel;

namespace aw {
class MainWindow;
}

namespace aw::builtin {

inline constexpr int kMiniWidth = 460;        // kapsula
inline constexpr int kMiniHeight = 96;
inline constexpr int kMiniShadow = 16;        // prostor za senku oko kapsule
inline constexpr int kMiniHideDelayMs = 450;  // dugmad nestaju malo posle izlaska miša

// Naslov koji polako klizi kad ne stane (sa kratkom pauzom na početku).
class MarqueeLabel : public QWidget {
    Q_OBJECT

public:
    static constexpr int kStepMs = 33;
    static constexpr int kPauseMs = 1600;

    explicit MarqueeLabel(QWidget* parent = nullptr);
    void setText(const QString& text);
    QString text() const { return text_; }
    bool scrolling() const { return timer_.isActive(); }
    int offset() const { return static_cast<int>(offset_); }
    void step();   // za testove: jedan korak klizanja

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private:
    void restart();
    int textWidth() const;

    QString text_;
    QTimer timer_;
    double offset_ = 0.0;
    int pause_ = 0;
};

// Okrugao „play“ u boji isticanja teme, sa sjajem.
class PlayButton : public QToolButton {
    Q_OBJECT

public:
    explicit PlayButton(QWidget* parent = nullptr);
    void setPlaying(bool playing);
    bool playing() const { return playing_; }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    bool playing_ = false;
};

struct MiniColors {
    QColor surface;
    QColor border;
    QColor text;
    QColor muted;
    QColor accent;
    QColor raised;
};

class MiniPlayerWindow : public QWidget {
    Q_OBJECT

public:
    MiniPlayerWindow(MainWindow* main, plugin::Context& ctx);
    ~MiniPlayerWindow() override;

    void applyColors(const MiniColors& colors);
    void setShape(SeekSlider::Shape shape);
    void setAlwaysOnTop(bool on);
    bool alwaysOnTop() const { return onTop_; }
    // Dugmad vidljiva (miš je iznad prozora ili ništa ne svira).
    bool controlsShown() const;
    void showControls(bool show);

    MarqueeLabel* title;
    QLabel* subtitle;
    QLabel* time;
    QLabel* cover;
    SeekSlider* seek;
    QWidget* controls;
    QToolButton* previous;
    PlayButton* play;
    QToolButton* next;

signals:
    void restoreRequested();    // dvoklik: nazad na veliki prozor
    void closeRequested();
    void shapeChosen(aw::SeekSlider::Shape shape);
    void alwaysOnTopChosen(bool on);
    void moved(const QPoint& position);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void moveEvent(QMoveEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    // Bez kompozitora (X11 bez picom/xcompmgr) prozirnost ne radi: prozor se iseca po obliku kapsule.
    void updateWindowShape();
    QRectF capsuleRect() const;
    void onTrack(const EngineTrackInfo& info);
    void onState(PlaybackState state);
    void onPosition(qint64 ms);
    void showText();
    void showTime(qint64 position);
    void showCover(const QImage& image);
    void requestWaveform();
    void updateControls();

    MainWindow* main_;
    plugin::Context& ctx_;
    std::optional<EngineTrackInfo> info_;
    MiniColors colors_;
    QImage coverImage_;
    QTimer hideTimer_;
    bool hovered_ = false;
    bool onTop_ = true;
    bool composited_ = true;           // prozirni uglovi i senka rade (kompozitor postoji)
    std::optional<QPoint> dragFrom_;   // ručno pomeranje kad sistem to ne radi sam
    double wheelRemainder_ = 0.0;
};

class MiniPlayerPlugin : public plugin::Plugin {
public:
    void activate(plugin::Context& ctx) override;
    void deactivate() override;
    QWidget* createSettingsWidget(QWidget* parent) override;
    bool hasSettings() const override { return true; }

    void open();
    void close();
    void toggle();
    bool isOpen() const { return window_ && window_->isVisible(); }
    MiniPlayerWindow* window() const { return window_.data(); }
    QAction* action() const { return action_; }

    // Pravilo za labwc (~/.config/labwc/rc.xml): uvek iznad ostalih, bez okvira, bez trake zadataka.
    static QString labwcRule();

private:
    MiniColors colors() const;
    void restyle();
    void save();

    plugin::Context* ctx_ = nullptr;
    MainWindow* main_ = nullptr;
    QPointer<MiniPlayerWindow> window_;
    QPointer<QAction> action_;
    bool hidMain_ = false;   // mini plejer je sakrio veliki prozor (pri zatvaranju ga vraća)
};

}  // namespace aw::builtin
