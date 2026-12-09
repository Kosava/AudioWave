// cpp/gui/player/volume_control.h
// Kontrola jačine zvuka: dugme za Mute, traka 0–100 % i procenat.
//
// Traka je crtana ručno (kao u PyQt6 verziji): zaobljena, sa gradijentom u bojama teme koji lagano
// „diše“ dok muzika svira. Klik ili prevlačenje postavlja jačinu, točkić je menja u koracima.
#pragma once

#include <functional>
#include <optional>

#include <QColor>
#include <QElapsedTimer>
#include <QIcon>
#include <QLabel>
#include <QSlider>
#include <QTimer>
#include <QToolButton>
#include <QWidget>

namespace aw {

using IconFactory = std::function<QIcon(const QString& name)>;

// Boje trake jačine (plejer ih zadaje iz teme; bez njih se koriste boje iz palete).
struct VolumeColors {
    QColor fillFrom;   // levi kraj i kraj gradijenta
    QColor fillTo;     // sredina gradijenta
    QColor track;      // prazan deo
    QColor outline;    // tanka ivica koja „diše“
    bool operator==(const VolumeColors&) const = default;
};

// Traka jačine: QSlider (vrednost 0–100, valueChanged) sa sopstvenim crtanjem i mišem.
class VolumeSlider : public QSlider {
    Q_OBJECT

public:
    static constexpr int kBreathIntervalMs = 50;
    explicit VolumeSlider(QWidget* parent = nullptr);

    void setColors(const std::optional<VolumeColors>& colors);
    VolumeColors colors() const;
    // Gradijent „diše“ samo dok muzika svira (i prozor se vidi).
    void setPlaying(bool playing);
    bool breathing() const { return timer_.isActive(); }

    QSize sizeHint() const override { return {120, 16}; }
    QSize minimumSizeHint() const override { return {60, 16}; }

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private:
    int valueAt(double x) const;
    void updateTimer();

    std::optional<VolumeColors> colors_;
    bool playing_ = false;
    bool dragging_ = false;
    QTimer timer_;
    QElapsedTimer clock_;
};

class VolumeControl : public QWidget {
    Q_OBJECT

public:
    static constexpr int kWheelStep = 5;

    explicit VolumeControl(IconFactory iconFactory, QWidget* parent = nullptr);

    // Postavlja prikaz bez emitovanja signala.
    void setVolume(double volume);
    void setMuted(bool muted);
    void refreshIcons() { refresh(); }
    void setPlaying(bool playing) { slider->setPlaying(playing); }

    QToolButton* muteButton;
    VolumeSlider* slider;
    QLabel* percentLabel;

signals:
    void volumeChanged(double volume);   // 0..1
    void muteToggled(bool muted);

protected:
    void wheelEvent(QWheelEvent* event) override;

private:
    void refresh();

    IconFactory icon_;
    bool muted_ = false;
    int wheelRemainder_ = 0;   // touchpad šalje male korake; skupljaju se do jednog „zuba“ (120)
};

}  // namespace aw
