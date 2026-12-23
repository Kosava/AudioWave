#pragma once
#include <QTimer>
#include <QWidget>
#include <array>
#include "engine.h"

namespace aw {
class AudioMonitor : public QWidget {
    Q_OBJECT
  public:
    enum Mode { Spectrum, Meters, Wave, Stereo, Response };
    static constexpr int N = 4096;
    static constexpr int Bands = 48;
    explicit AudioMonitor(Engine *engine, QWidget *parent = nullptr);
    void setMode(int mode);
    void setCurve(const EqSettings &eq);
    void consume(const float *samples, int frames, int rate);
    float peakHz() const { return peakHz_; }
    float rms(int channel) const { return levels_[channel]; }

  protected:
    void paintEvent(QPaintEvent *) override;
    void showEvent(QShowEvent *) override;
    void hideEvent(QHideEvent *) override;

  private:
    void tick();
    void analyze();
    void meter(QPainter &painter, QRectF rect, int channel);
    Engine *engine_;
    QTimer timer_;
    int mode_ = Spectrum;
    int rate_ = 48000;
    EqSettings eq_;
    std::array<float, 2 * N> samples_{};
    std::array<float, Bands> bars_{}, peaks_{};
    float levels_[2]{}, needles_[2]{};
    float peakHz_ = 0;
};
} // namespace aw
