#include "audio_monitor.h"
#include <QPainter>
#include <QPainterPath>
#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>

namespace aw {
namespace {
constexpr double pi = std::numbers::pi;
using Bin = std::complex<float>;
constexpr int N = AudioMonitor::N;

void fft(std::array<Bin, N> &a) {
    for (int i = 1, j = 0; i < N; ++i) {
        int bit = N / 2;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j)
            std::swap(a[i], a[j]);
    }
    for (int len = 2; len <= N; len *= 2) {
        const auto step = std::polar(1.f, float(-2 * pi / len));
        for (int i = 0; i < N; i += len) {
            Bin w(1.f);
            for (int k = 0; k < len / 2; ++k) {
                const auto u = a[i + k], v = w * a[i + k + len / 2];
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
                w *= step;
            }
        }
    }
}
double db(double x) { return 20 * std::log10(std::max(x, 1e-6)); }
const QColor mint(90, 231, 191), blue(101, 165, 255), amber(255, 185, 89), grid(39, 55, 74);
} // namespace

AudioMonitor::AudioMonitor(Engine *engine, QWidget *parent) : QWidget(parent), engine_(engine) {
    setMinimumSize(460, 215);
    timer_.setInterval(33);
    connect(&timer_, &QTimer::timeout, this, &AudioMonitor::tick);
}
void AudioMonitor::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    setMode(mode_);
}
void AudioMonitor::hideEvent(QHideEvent *event) {
    timer_.stop();
    if (engine_)
        engine_->enable_analyzer(false);
    QWidget::hideEvent(event);
}
void AudioMonitor::setMode(int mode) {
    mode_ = mode;
    const bool live = isVisible() && mode != Response && engine_;
    if (engine_) {
        rate_ = engine_->sample_rate();
        engine_->enable_analyzer(live);
    }
    if (live)
        timer_.start();
    else
        timer_.stop();
    update();
}
void AudioMonitor::setCurve(const EqSettings &eq) {
    eq_ = eq;
    update();
}

void AudioMonitor::tick() {
    std::array<float, 2 * N> buffer;
    int n = 0;
    bool got = false;
    for (int i = 0; i < 4; ++i) {
        n = static_cast<int>(engine_->read_analyzer(buffer.data(), N));
        if (n)
            got = true;
        if (n)
            consume(buffer.data(), n, engine_->sample_rate());
        if (n < N)
            break;
    }
    if (!got) {
        buffer.fill(0);
        consume(buffer.data(), std::min(N, rate_ / 30), rate_);
    }
}
void AudioMonitor::consume(const float *src, int n, int rate) {
    if (n <= 0 || rate <= 0)
        return;
    rate_ = rate;
    if (n > N) {
        src += 2 * (n - N);
        n = N;
    }
    std::move(samples_.begin() + 2 * n, samples_.end(), samples_.begin());
    std::copy_n(src, 2 * n, samples_.end() - 2 * n);
    for (int c = 0; c < 2; ++c) {
        double sum = 0;
        for (int i = 0; i < n; ++i)
            sum += double(src[2 * i + c]) * src[2 * i + c];
        levels_[c] = std::sqrt(sum / n);
        const double tau = levels_[c] > needles_[c] ? 0.09 : 0.22;
        needles_[c] += (levels_[c] - needles_[c]) * (1 - std::exp(-n / (tau * rate)));
    }
    if (mode_ == Spectrum)
        analyze();
    update();
}

void AudioMonitor::analyze() {
    // Pack L and R into one complex FFT. Separate the two spectra so opposite phases cannot cancel.
    std::array<Bin, N> data;
    for (int i = 0; i < N; ++i)
        data[i] = Bin(samples_[2 * i], samples_[2 * i + 1]) * float(0.5 - 0.5 * std::cos(2 * pi * i / N));
    fft(data);
    std::array<float, N / 2> bins{};
    int peak = 0;
    for (int i = 1; i < N / 2; ++i) {
        const auto mirror = std::conj(data[N - i]);
        bins[i] = 2.f / N * std::max(std::abs(data[i] + mirror), std::abs(data[i] - mirror));
        if (bins[i] > bins[peak])
            peak = i;
    }
    peakHz_ = bins[peak] > 0.0001f ? float(peak) * rate_ / N : 0;
    const auto edge = [this](int b) {
        const double hz = 25 * std::pow(std::min(20000., rate_ * 0.5) / 25., double(b) / Bands);
        return std::clamp(int(std::round(hz * N / rate_)), 1, N / 2 - 1);
    };
    for (int b = 0; b < Bands; ++b) {
        const int first = edge(b), end = std::max(first + 1, edge(b + 1));
        const float level = *std::max_element(bins.begin() + first, bins.begin() + end);
        bars_[b] = std::max(bars_[b] - 0.045f, float(std::clamp((db(level) + 72) / 72, 0., 1.)));
        peaks_[b] = std::max(bars_[b], peaks_[b] - 0.012f);
    }
}

void AudioMonitor::meter(QPainter &p, QRectF cell, int c) {
    p.save();
    p.setPen(Qt::NoPen);
    QLinearGradient paper(cell.topLeft(), cell.bottomLeft());
    paper.setColorAt(0, QColor("#f7e4b6"));
    paper.setColorAt(1, QColor("#c9aa75"));
    p.setBrush(paper);
    p.drawRoundedRect(cell, 9, 9);
    const double r = std::min(cell.width() * 0.55, cell.height() * 0.74);
    const QPointF pivot(cell.center().x(), cell.center().y() + r * 0.49);
    const auto point = [&](double value, double length) {
        const auto angle = (-48 + 96 * value) * pi / 180;
        return pivot + QPointF(std::sin(angle), -std::cos(angle)) * r * length;
    };
    const auto position = [](double vu) { return std::clamp(std::pow(10., (vu - 3) / 20), 0., 1.); };
    const QColor ink("#302823"), red("#b43322");
    for (int i = 0; i < 120; ++i) {
        p.setPen(QPen(i >= 120 * position(0) ? red : ink, 2.5));
        p.drawLine(point(i / 120., 0.93), point((i + 1) / 120., 0.93));
    }
    QFont f = font();
    f.setPixelSize(std::clamp(int(r * 0.075), 9, 14));
    f.setBold(true);
    p.setFont(f);
    for (int v : {-20, -10, -7, -5, -3, -2, -1, 0, 1, 2, 3}) {
        p.setPen(QPen(v > 0 ? red : ink, 1.5));
        const auto pos = position(v);
        p.drawLine(point(pos, 0.85), point(pos, 0.98));
        if (r < 175 && (v == -2 || v == -7 || v == 2))
            continue;
        p.drawText(QRectF(point(pos, 1.06) - QPointF(14, 9), QSizeF(28, 18)), Qt::AlignCenter,
                   (v > 0 ? QStringLiteral("+") : QString()) + QString::number(v));
    }
    p.setPen(ink);
    f.setPixelSize(int(r * 0.15));
    p.setFont(f);
    p.drawText(QRectF(pivot - QPointF(60, r * 0.52), QSizeF(120, r * 0.24)), Qt::AlignCenter,
               QStringLiteral("VU"));
    p.setPen(QPen(red, 2));
    p.drawLine(pivot, point(position(db(needles_[c]) + 18), 0.98));
    p.setPen(Qt::NoPen);
    p.setBrush(ink);
    p.drawEllipse(pivot, 7, 7);
    f.setPixelSize(12);
    p.setFont(f);
    p.setPen(ink);
    p.drawText(cell.adjusted(12, 0, -12, -10), Qt::AlignLeft | Qt::AlignBottom,
               c ? QStringLiteral("R") : QStringLiteral("L"));
    p.restore();
}

void AudioMonitor::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(), QColor("#0c1421"));
    const QRectF plot = QRectF(rect()).adjusted(45, 28, -22, -31);
    QFont f = font();
    f.setPixelSize(11);
    p.setFont(f);
    p.setPen(QColor("#aabdd5"));
    p.drawText(15, 17,
               mode_ == Meters     ? QStringLiteral("0 VU = −18 dBFS RMS")
               : mode_ == Spectrum ? QStringLiteral("FFT 4096   ·   Hann   ·   %1 Hz").arg(qRound(peakHz_))
               : mode_ == Response ? QStringLiteral("PARAMETRIC EQ   ·   dB")
               : mode_ == Stereo   ? QStringLiteral("STEREO   ·   M / S")
                                   : QStringLiteral("WAVEFORM   ·   L + R"));
    p.drawText(QRect(0, 3, width() - 14, 19), Qt::AlignRight | Qt::AlignVCenter,
               QStringLiteral("%1 Hz").arg(rate_));
    if (mode_ == Meters) {
        const double w = (width() - 46) / 2.;
        for (int c = 0; c < 2; ++c)
            meter(p, QRectF(16 + c * (w + 14), 30, w, height() - 47), c);
        return;
    }
    for (int i = 0; i <= 6; ++i) {
        const double y = plot.top() + plot.height() * i / 6.;
        p.setPen(grid);
        p.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
        if (mode_ == Spectrum || mode_ == Response) {
            p.setPen(QColor("#92aac9"));
            p.drawText(QRectF(0, y - 8, 37, 16), Qt::AlignRight | Qt::AlignVCenter,
                       QString::number(mode_ == Spectrum ? -12 * i : 18 - 6 * i));
        }
    }
    if (mode_ == Spectrum || mode_ == Response) {
        const auto high = std::min(20000., rate_ * 0.5);
        for (const int hz : {25, 63, 125, 250, 500, 1000, 2000, 4000, 8000, 16000}) {
            if (hz > high)
                break;
            const auto x = plot.left() + plot.width() * std::log(hz / 25.) / std::log(high / 25.);
            p.setPen(grid);
            p.drawLine(QPointF(x, plot.top()), QPointF(x, plot.bottom()));
            p.setPen(QColor("#92aac9"));
            p.drawText(QRectF(x - 20, plot.bottom() + 6, 40, 17), Qt::AlignCenter,
                       hz < 1000 ? QString::number(hz) : QString::number(hz / 1000) + u'k');
        }
    }
    p.setClipRect(plot);
    if (mode_ == Spectrum) {
        QLinearGradient color(plot.bottomLeft(), plot.topLeft());
        color.setColorAt(0, QColor("#3461b6"));
        color.setColorAt(0.64, mint);
        color.setColorAt(1, amber);
        const auto w = plot.width() / Bands;
        for (int i = 0; i < Bands; ++i) {
            const auto x = plot.left() + i * w;
            const auto h = bars_[i] * plot.height();
            p.fillRect(QRectF(x, plot.bottom() - h, w - 2, h), color);
            p.fillRect(QRectF(x, plot.bottom() - peaks_[i] * plot.height(), w - 2, 2), amber);
        }
        return;
    }
    if (mode_ == Response) {
        QPainterPath line;
        for (int i = 0; i <= plot.width(); ++i) {
            const auto hz = 25 * std::pow(std::min(20000., rate_ * 0.5) / 25, i / plot.width());
            const QPointF point(plot.left() + i, plot.center().y() - Equalizer::response_db(eq_, hz, rate_) *
                                                                         plot.height() / 36);
            if (!i)
                line.moveTo(point);
            else
                line.lineTo(point);
        }
        p.setPen(QPen(mint, 2));
        p.drawPath(line);
        return;
    }
    if (mode_ == Stereo) {
        const auto center = plot.center();
        const auto r = std::min(plot.width(), plot.height()) * 0.48;
        p.setPen(grid);
        p.drawEllipse(center, r, r);
        p.drawLine(center - QPointF(0, r), center + QPointF(0, r));
        p.setPen(QColor(88, 230, 190, 145));
        for (int i = 0; i < N; ++i) {
            const auto l = samples_[2 * i], right = samples_[2 * i + 1];
            p.drawPoint(center + QPointF(l - right, -l - right) * (r / 2));
        }
        return;
    }
    for (int c = 0; c < 2; ++c) {
        QPainterPath path;
        for (int i = 0; i < N; ++i) {
            const auto pt =
                QPointF(plot.left() + plot.width() * i / (N - 1),
                        plot.top() + plot.height() * (0.25 + c * 0.5 - 0.24 * samples_[2 * i + c]));
            if (i == 0)
                path.moveTo(pt);
            else
                path.lineTo(pt);
        }
        p.setPen(QPen(c ? mint : blue, 1.25));
        p.drawPath(path);
    }
}
} // namespace aw
