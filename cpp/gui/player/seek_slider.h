// cpp/gui/player/seek_slider.h
// Progress bar reprodukcije: klik bilo gde odmah pomera reprodukciju, prevlačenje daje pregled pozicije.
//
// Dva izgleda (Preferences → Appearance → Seek bar):
// - Classic: traka sa gradijentom i okruglom ručicom koja lagano pulsira (kao u PyQt6 verziji).
// - Waveform: talasni oblik cele pesme, kao u AIMP-u; odsvirani deo je u boji teme. Oblik je
//   ogledalo, linija ili stubići. Internet radio (i fajlovi, ako je uključen „Pulse“) uživo prati
//   ritam: radio crta talas koji teče, a kod fajla talas oko pozicije „diše“ sa muzikom.
#pragma once

#include <functional>
#include <optional>

#include <QSlider>
#include <QColor>
#include <QLabel>
#include <QPointer>
#include <QElapsedTimer>
#include <QTimer>
#include <QVector>

#include "playback/audio_engine.h"
#include "playback/waveform.h"

namespace aw {

// Boje progress bara (plejer ih zadaje iz teme; bez njih se koriste boje iz palete).
struct SeekColors {
    QColor fillFrom;   // odsvirani deo, levi kraj gradijenta
    QColor fillTo;     // odsvirani deo, desni kraj gradijenta (i talas)
    QColor track;      // prazan deo trake
    QColor knob;       // prsten ručice, linija ispod miša, neodsviran talas
    QColor knobFrom;   // tačka u sredini ručice (gradijent)
    QColor knobTo;
    QColor glow;       // sjaj oko ručice
    bool operator==(const SeekColors&) const = default;
};

class SeekSlider : public QSlider {
    Q_OBJECT

public:
    enum class Look { Classic, Waveform };
    enum class Shape { Mirror, Line, Bars };
    using LevelSource = std::function<OutputLevel()>;

    static constexpr int kPulseIntervalMs = 33;
    static constexpr int kGlowIntervalMs = 40;   // ritam pulsiranja ručice (~25 slika u sekundi)
    static constexpr int kClassicHeight = 26;
    static constexpr double kKnobRadius = 7.0;
    static constexpr int kHistory = 160;   // uzoraka nivoa u talasu radija (~5 s)

    explicit SeekSlider(QWidget* parent = nullptr);
    ~SeekSlider() override;

    bool dragging() const { return dragging_; }
    void setDuration(qint64 ms, bool seekable);
    // Ažuriranje iz plejera; ignoriše se dok korisnik prevlači. Pomeraj manji od jednog piksela se ne crta.
    void setPosition(qint64 ms);
    // Pretvara x koordinatu u vrednost, uz uračunatu širinu ručice i stil.
    int valueAt(double x) const;

    // ---- izgled -----------------------------------------------------------------------
    void setLook(Look look);
    Look look() const { return look_; }
    void setShape(Shape shape);
    Shape shape() const { return shape_; }
    // Fajlovi pulsiraju u ritmu (radio uvek, kad je izgled Waveform).
    void setFilePulse(bool on);
    bool filePulse() const { return filePulse_; }
    static Look lookFromName(const QString& name);
    static Shape shapeFromName(const QString& name);
    // Boje iz teme; nullopt = boje iz palete (accent = Link, tekst = WindowText).
    void setColors(const std::optional<SeekColors>& colors);
    SeekColors colors() const;

    // ---- podaci -----------------------------------------------------------------------
    // Talas trenutne pesme (delimičan dok traje analiza); nullopt = nema ga (još).
    void setWaveform(const std::optional<Waveform>& waveform);
    const std::optional<Waveform>& waveform() const { return waveform_; }
    // Beskrajan stream (radio): nema talasa ni pozicije, samo puls.
    void setLive(bool live);
    bool live() const { return live_; }
    void setPlaying(bool playing);
    // Odakle se čita nivo zvuka za puls (PlaybackController::outputLevel).
    void setLevelSource(LevelSource source) { levelSource_ = std::move(source); }
    // Da li puls trenutno radi (tajmer ~30 puta u sekundi).
    bool pulsing() const { return pulseTimer_.isActive(); }
    // Da li ručica pulsira (dok muzika svira i prozor je vidljiv).
    bool glowing() const { return glowTimer_.isActive(); }
    // Jačina sjaja ručice 0..1 (sinusno, kao u PyQt6 verziji).
    double glow() const;
    double level() const { return level_; }
    const QVector<float>& history() const { return history_; }
    // Za testove: jedan korak pulsa bez čekanja tajmera.
    void pulseStep();
    // Oblačić sa vremenom ispod miša (nullptr dok se miš nije pomerio preko trake).
    QLabel* timeBubble() const { return bubble_; }

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

signals:
    void seekRequested(qint64 ms);   // konačna pozicija (klik ili otpuštanje)
    void seekPreview(qint64 ms);     // tokom prevlačenja

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private:
    bool pulseWanted() const;
    void updatePulse();
    QRectF waveRect() const;
    QRectF barRect() const;   // traka klasičnog izgleda
    void paintClassic(QPainter& painter);
    void paintKnob(QPainter& painter, const QPointF& center, const SeekColors& colors);
    void paintWaveform(QPainter& painter);
    void paintLive(QPainter& painter, const QRectF& rect);
    // Visina talasa (0..1) u koloni [from, to) delova: obris vrhova i telo (glasnoća), po waveformShape.
    std::pair<double, double> columnLevel(double from, double to) const;
    void showBubble(double x, int value);
    void hideBubble();

    bool dragging_ = false;
    int pressValue_ = 0;
    Look look_ = Look::Classic;
    Shape shape_ = Shape::Mirror;
    bool filePulse_ = false;
    std::optional<Waveform> waveform_;
    WaveformShape levels_;   // visine talasa za crtanje (prilagođene pesmi)
    bool live_ = false;
    bool playing_ = false;
    LevelSource levelSource_;
    QTimer pulseTimer_;
    QTimer glowTimer_;
    QElapsedTimer glowClock_;
    std::optional<SeekColors> colors_;
    double level_ = 0.0;     // izglađen nivo 0..1
    QVector<float> history_;
    double hoverX_ = -1.0;
    QPointer<QLabel> bubble_;   // vreme ispod miša: dete prozora, iznad trake, „providno“ za miš
};

}  // namespace aw
