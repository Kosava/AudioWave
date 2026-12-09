// cpp/gui/player/seek_slider.cpp
#include "player/seek_slider.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include <QApplication>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <QStyle>
#include <QStyleOptionSlider>

#include "util/time_format.h"

namespace aw {

namespace {

constexpr int kWaveHeight = 40;        // visina progress bara sa talasom
constexpr double kGamma = 0.8;         // malo podiže tiše delove, da se vidi oblik
constexpr double kMinHeight = 0.04;    // tanka linija i za tišinu (i još neanaliziran deo)

QColor withAlpha(QColor color, int alpha) {
    color.setAlpha(alpha);
    return color;
}

// Boja isticanja teme („accent“ je u ulozi Link; Highlight je boja selekcije u listi).
QColor accentOf(const QPalette& palette) { return palette.color(QPalette::Active, QPalette::Link); }

constexpr double kGlowPeriodMs = 1600.0;   // jedan „udah“ sjaja oko ručice

}  // namespace

SeekSlider::~SeekSlider() {
    if (bubble_ != nullptr && bubble_->parentWidget() != this) delete bubble_;   // dete prozora, ne trake
}

SeekSlider::SeekSlider(QWidget* parent) : QSlider(Qt::Horizontal, parent) {
    setRange(0, 0);
    setFocusPolicy(Qt::NoFocus);
    setMouseTracking(true);
    setEnabled(false);
    pulseTimer_.setInterval(kPulseIntervalMs);
    connect(&pulseTimer_, &QTimer::timeout, this, &SeekSlider::pulseStep);
    glowTimer_.setInterval(kGlowIntervalMs);
    connect(&glowTimer_, &QTimer::timeout, this, [this] { update(); });
    glowClock_.start();
}

void SeekSlider::setColors(const std::optional<SeekColors>& colors) {
    if (colors == colors_) return;
    colors_ = colors;
    update();
}

SeekColors SeekSlider::colors() const {
    if (colors_) return *colors_;
    const QPalette pal = palette();
    const QColor accent = accentOf(pal);
    const QColor text = pal.color(QPalette::Active, QPalette::WindowText);
    return SeekColors{accent, accent, withAlpha(text, 50), text, accent.lighter(130), accent, accent};
}

double SeekSlider::glow() const {
    if (!glowTimer_.isActive()) return 0.55;
    const double phase = static_cast<double>(glowClock_.elapsed()) / kGlowPeriodMs * 2.0 * M_PI;
    return (std::sin(phase) + 1.0) / 2.0;
}

SeekSlider::Look SeekSlider::lookFromName(const QString& name) {
    return name == u"waveform" ? Look::Waveform : Look::Classic;
}

SeekSlider::Shape SeekSlider::shapeFromName(const QString& name) {
    if (name == u"line") return Shape::Line;
    if (name == u"bars") return Shape::Bars;
    return Shape::Mirror;
}

void SeekSlider::setDuration(qint64 ms, bool seekable) {
    // QSlider radi sa int milisekundama (do ~24 dana), što je dovoljno i za najduže miksove.
    const int maximum = static_cast<int>(std::clamp<qint64>(ms, 0, std::numeric_limits<int>::max()));
    setRange(0, maximum);
    setEnabled(seekable && ms > 0);
    if (!isEnabled()) hideBubble();
    updatePulse();
}

void SeekSlider::setPosition(qint64 ms) {
    if (dragging_) return;
    const double pixel = static_cast<double>(maximum() - minimum()) / std::max(width(), 1);
    if (std::abs(static_cast<double>(ms - value())) < pixel && ms != maximum()) return;
    const bool blocked = blockSignals(true);
    setValue(static_cast<int>(std::clamp<qint64>(ms, minimum(), maximum())));
    blockSignals(blocked);
}

QRectF SeekSlider::waveRect() const { return QRectF(rect()).adjusted(1, 2, -1, -2); }

QRectF SeekSlider::barRect() const {
    const double pad = kKnobRadius + 4.0;   // ručica i sjaj ne izlaze iz widgeta
    const double height = 6.0;
    return QRectF(pad, (QWidget::height() - height) / 2.0, std::max(width() - 2 * pad, 1.0), height);
}

int SeekSlider::valueAt(double x) const {
    if (look_ == Look::Waveform) {
        const QRectF r = waveRect();
        const double t = std::clamp((x - r.left()) / std::max(r.width(), 1.0), 0.0, 1.0);
        return minimum() + static_cast<int>(std::lround(t * (maximum() - minimum())));
    }
    const QRectF r = barRect();
    const double t = std::clamp((x - r.left()) / std::max(r.width(), 1.0), 0.0, 1.0);
    return minimum() + static_cast<int>(std::lround(t * (maximum() - minimum())));
}

// ---- izgled i podaci ----------------------------------------------------------------------

void SeekSlider::setLook(Look look) {
    if (look == look_) return;
    look_ = look;
    updateGeometry();
    updatePulse();
    update();
}

void SeekSlider::setShape(Shape shape) {
    if (shape == shape_) return;
    shape_ = shape;
    update();
}

void SeekSlider::setFilePulse(bool on) {
    if (on == filePulse_) return;
    filePulse_ = on;
    updatePulse();
    update();
}

void SeekSlider::setWaveform(const std::optional<Waveform>& waveform) {
    waveform_ = waveform && waveform->valid() ? waveform : std::nullopt;
    levels_ = waveform_ ? waveformShape(*waveform_) : WaveformShape();
    update();
}

void SeekSlider::setLive(bool live) {
    if (live == live_) return;
    live_ = live;
    history_.clear();
    updatePulse();
    update();
}

void SeekSlider::setPlaying(bool playing) {
    if (playing == playing_) return;
    playing_ = playing;
    updatePulse();
}

bool SeekSlider::pulseWanted() const {
    return look_ == Look::Waveform && playing_ && (live_ || filePulse_) && levelSource_ && isVisible();
}

void SeekSlider::updatePulse() {
    // Ručica lagano pulsira dok muzika svira (samo kad se vidi: skriven prozor ne troši procesor).
    const bool glowWanted = playing_ && !live_ && isVisible() && isEnabled() && maximum() > minimum();
    if (glowWanted && !glowTimer_.isActive()) {
        glowTimer_.start();
    } else if (!glowWanted && glowTimer_.isActive()) {
        glowTimer_.stop();
        update();
    }
    if (pulseWanted()) {
        if (!pulseTimer_.isActive()) pulseTimer_.start();
    } else {
        pulseTimer_.stop();
        level_ = 0.0;
        update();
    }
}

void SeekSlider::pulseStep() {
    const OutputLevel l = levelSource_ ? levelSource_() : OutputLevel{};
    const double v = std::clamp(static_cast<double>(std::max(l.left, l.right)), 0.0, 1.0);
    // Brz uspon, sporiji pad: udarci se vide, a talas ne treperi.
    level_ = v > level_ ? level_ * 0.35 + v * 0.65 : level_ * 0.85 + v * 0.15;
    if (live_) {
        history_.append(static_cast<float>(level_));
        if (history_.size() > kHistory) history_.remove(0, history_.size() - kHistory);
    }
    update();
}

QSize SeekSlider::sizeHint() const {
    QSize size = QSlider::sizeHint();
    size.setHeight(look_ == Look::Waveform ? kWaveHeight : kClassicHeight);
    return size;
}

QSize SeekSlider::minimumSizeHint() const {
    QSize size = QSlider::minimumSizeHint();
    size.setHeight(look_ == Look::Waveform ? kWaveHeight : kClassicHeight);
    return size;
}

// ---- crtanje --------------------------------------------------------------------------------

std::pair<double, double> SeekSlider::columnLevel(double from, double to) const {
    if (!waveform_ || levels_.body.empty()) return {kMinHeight, kMinHeight * 0.5};
    const int first = std::clamp(static_cast<int>(std::floor(from)), 0, kWaveformBuckets - 1);
    const int last = std::clamp(static_cast<int>(std::ceil(to)), first + 1, kWaveformBuckets);
    double peak = 0.0;
    double body = 0.0;
    for (int i = first; i < last; ++i) {
        peak = std::max(peak, static_cast<double>(levels_.peak[static_cast<std::size_t>(i)]));
        body = std::max(body, static_cast<double>(levels_.body[static_cast<std::size_t>(i)]));
    }
    return {std::max(peak, kMinHeight), std::max(body, kMinHeight * 0.5)};
}

void SeekSlider::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    if (look_ == Look::Classic) {
        paintClassic(painter);
        return;
    }
    if (live_) {
        paintLive(painter, waveRect());
    } else {
        paintWaveform(painter);
    }
}

void SeekSlider::paintKnob(QPainter& painter, const QPointF& center, const SeekColors& c) {
    // Sjaj koji „diše“, beli (u boji teksta plejera) prsten i tačka u gradijentu teme.
    const double g = glow();
    const double glowRadius = kKnobRadius * 2.1;
    QRadialGradient halo(center, glowRadius);
    halo.setColorAt(0.0, withAlpha(c.glow, static_cast<int>(70 + 140 * g)));
    halo.setColorAt(0.55, withAlpha(c.glow, static_cast<int>(25 + 60 * g)));
    halo.setColorAt(1.0, withAlpha(c.glow, 0));
    painter.setPen(Qt::NoPen);
    painter.setBrush(halo);
    painter.drawEllipse(center, glowRadius, glowRadius);
    painter.setBrush(c.knob);
    painter.drawEllipse(center, kKnobRadius, kKnobRadius);
    QLinearGradient inner(center - QPointF(4, 4), center + QPointF(4, 4));
    inner.setColorAt(0.0, c.knobFrom);
    inner.setColorAt(1.0, c.knobTo);
    painter.setBrush(inner);
    painter.drawEllipse(center, kKnobRadius - 2.2, kKnobRadius - 2.2);
}

void SeekSlider::paintClassic(QPainter& painter) {
    const SeekColors c = colors();
    const QRectF r = barRect();
    const double radius = r.height() / 2.0;
    painter.setPen(Qt::NoPen);
    painter.setBrush(c.track);
    painter.drawRoundedRect(r, radius, radius);
    const bool active = isEnabled() && maximum() > minimum();
    if (!active) return;
    const double progress = static_cast<double>(value() - minimum()) / (maximum() - minimum());
    const double playX = r.left() + progress * r.width();
    if (playX > r.left()) {
        QLinearGradient fill(r.left(), 0, r.right(), 0);
        fill.setColorAt(0.0, c.fillFrom);
        fill.setColorAt(1.0, c.fillTo);
        painter.setBrush(fill);
        painter.drawRoundedRect(QRectF(r.left(), r.top(), playX - r.left(), r.height()), radius, radius);
    }
    if (hoverX_ >= r.left() - 2 && hoverX_ <= r.right() + 2 && !dragging_) {
        const double x = std::clamp(hoverX_, r.left(), r.right());
        painter.setPen(QPen(withAlpha(c.knob, 120), 2.0, Qt::SolidLine, Qt::RoundCap));
        painter.drawLine(QPointF(x, r.top() - 5), QPointF(x, r.bottom() + 5));
    }
    paintKnob(painter, QPointF(playX, r.center().y()), c);
}

void SeekSlider::paintWaveform(QPainter& painter) {
    const QRectF r = waveRect();
    const SeekColors colors = this->colors();
    const QColor accent = colors.fillTo;
    const QColor text = colors.knob;
    const bool active = isEnabled() && maximum() > minimum();
    const double progress = active ? static_cast<double>(value() - minimum()) / (maximum() - minimum()) : 0.0;
    const double playX = r.left() + progress * r.width();
    const bool pulse = filePulse_ && playing_ && level_ > 0.0;
    // Puls: talas oko pozicije se izdiže sa jačinom muzike.
    const double spread = std::max(r.width() * 0.07, 24.0);
    const auto boost = [&](double x) {
        if (!pulse) return 1.0;
        const double d = (x - playX) / spread;
        return 1.0 + 0.55 * level_ * std::exp(-d * d);
    };

    const QColor playedPeak = withAlpha(accent, 130);
    const QColor playedBody = accent;
    const QColor restPeak = withAlpha(text, active ? 40 : 28);
    const QColor restBody = withAlpha(text, active ? 80 : 50);

    const auto drawClipped = [&](const std::function<void(const QColor&, const QColor&)>& draw) {
        painter.save();
        painter.setClipRect(QRectF(r.left() - 1, rect().top(), playX - r.left() + 1, rect().height()));
        draw(playedPeak, playedBody);
        painter.restore();
        painter.save();
        painter.setClipRect(QRectF(playX, rect().top(), rect().right() - playX + 1, rect().height()));
        draw(restPeak, restBody);
        painter.restore();
    };

    const double perBucket = kWaveformBuckets / std::max(r.width(), 1.0);
    if (shape_ == Shape::Bars) {
        // Stubići (kao SoundCloud): gore pune visine, dole kratak odraz.
        constexpr double barWidth = 2.5;
        constexpr double gap = 1.0;
        const double baseline = r.top() + r.height() * 0.72;
        const double up = baseline - r.top();
        const double down = r.bottom() - baseline;
        QPainterPath bars;
        QPainterPath mirror;
        for (double x = r.left(); x + barWidth <= r.right() + 0.5; x += barWidth + gap) {
            const double from = (x - r.left()) * perBucket;
            const auto [peak, body] = columnLevel(from, from + (barWidth + gap) * perBucket);
            // Visina stubića je glasnoća dela, uz malo udaraca (vrhova); najglasniji deo do vrha.
            const double level = (0.75 * body + 0.25 * peak) / (0.75 * WaveformShape::kBodyTop + 0.25);
            const double h = std::min(level * boost(x + barWidth / 2), 1.0);
            bars.addRoundedRect(QRectF(x, baseline - h * up, barWidth, std::max(h * up, 1.0)), 1.0, 1.0);
            mirror.addRect(QRectF(x, baseline + 1.0, barWidth, std::max(h * down, 0.5)));
        }
        drawClipped([&](const QColor& peakColor, const QColor& bodyColor) {
            painter.fillPath(bars, bodyColor);
            painter.fillPath(mirror, withAlpha(peakColor, peakColor.alpha() / 2));
        });
    } else if (shape_ == Shape::Line) {
        // Linija: obris vrhova odozdo nagore, ispunjen providnim gradijentom.
        const double bottom = r.bottom();
        QPainterPath outline;
        QPainterPath area;
        area.moveTo(r.left(), bottom);
        bool first = true;
        for (double x = r.left(); x <= r.right(); x += 1.0) {
            const double from = (x - r.left()) * perBucket;
            const auto [peak, body] = columnLevel(from, from + perBucket);
            const double y = bottom - std::min((peak * 0.35 + body * 0.65) * boost(x), 1.0) * r.height();
            if (first) {
                outline.moveTo(x, y);
                first = false;
            } else {
                outline.lineTo(x, y);
            }
            area.lineTo(x, y);
        }
        area.lineTo(r.right(), bottom);
        area.closeSubpath();
        drawClipped([&](const QColor& peakColor, const QColor& bodyColor) {
            QLinearGradient fill(0, r.top(), 0, bottom);
            fill.setColorAt(0.0, withAlpha(bodyColor, bodyColor.alpha() * 2 / 3));
            fill.setColorAt(1.0, withAlpha(peakColor, 12));
            painter.fillPath(area, fill);
            painter.strokePath(outline, QPen(bodyColor, 1.6));
        });
    } else {
        // Ogledalo: obris vrhova (svetlije) i telo, glasnoća (puna boja), simetrično oko sredine.
        const double mid = r.center().y();
        const double half = r.height() / 2.0;
        QPolygonF peaks;
        QPolygonF bodies;
        QVector<QPointF> peakBottom;
        QVector<QPointF> bodyBottom;
        for (double x = r.left(); x <= r.right(); x += 1.0) {
            const double from = (x - r.left()) * perBucket;
            const auto [peak, body] = columnLevel(from, from + perBucket);
            const double b = boost(x);
            const double ph = std::min(peak * b, 1.0) * half;
            const double bh = std::min(body * b, 1.0) * half;
            peaks << QPointF(x, mid - ph);
            peakBottom << QPointF(x, mid + ph);
            bodies << QPointF(x, mid - bh);
            bodyBottom << QPointF(x, mid + bh);
        }
        for (auto it = peakBottom.crbegin(); it != peakBottom.crend(); ++it) peaks << *it;
        for (auto it = bodyBottom.crbegin(); it != bodyBottom.crend(); ++it) bodies << *it;
        drawClipped([&](const QColor& peakColor, const QColor& bodyColor) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(peakColor);
            painter.drawPolygon(peaks);
            painter.setBrush(bodyColor);
            painter.drawPolygon(bodies);
        });
    }

    if (active) {
        // Pozicija: tanka linija i ručica koja pulsira (kao na klasičnoj traci).
        painter.setPen(QPen(withAlpha(text, 150), 1.5));
        painter.drawLine(QPointF(playX, rect().top() + 1), QPointF(playX, rect().bottom() - 1));
        if (hoverX_ >= r.left() && hoverX_ <= r.right() && !dragging_) {
            painter.setPen(QPen(withAlpha(text, 120), 1.0, Qt::DashLine));
            painter.drawLine(QPointF(hoverX_, r.top()), QPointF(hoverX_, r.bottom()));
        }
        // Na liniji ili stubićima ručica je pri dnu talasa, na ogledalu u sredini.
        const double y = shape_ == Shape::Mirror ? r.center().y() : r.bottom() - kKnobRadius - 1.0;
        paintKnob(painter, QPointF(std::clamp(playX, r.left() + kKnobRadius, r.right() - kKnobRadius), y), colors);
    }
}

void SeekSlider::paintLive(QPainter& painter, const QRectF& r) {
    // Radio: talas nivoa iz poslednjih nekoliko sekundi teče sleva nadesno (najnovije desno).
    const QColor accent = colors().fillTo;
    const int n = static_cast<int>(history_.size());
    const double mid = r.center().y();
    const double half = r.height() / 2.0;
    QLinearGradient fade(r.left(), 0, r.right(), 0);
    fade.setColorAt(0.0, withAlpha(accent, 0));
    fade.setColorAt(0.35, withAlpha(accent, 90));
    fade.setColorAt(1.0, accent);
    painter.setPen(Qt::NoPen);
    if (n < 2) {
        painter.setBrush(fade);
        painter.drawRect(QRectF(r.left(), mid - 0.75, r.width(), 1.5));
        return;
    }
    const double step = r.width() / (kHistory - 1);
    const double start = r.right() - (n - 1) * step;
    const auto height = [&](int i) { return std::max(std::pow(static_cast<double>(history_.at(i)), kGamma), kMinHeight); };
    if (shape_ == Shape::Bars) {
        QPainterPath bars;
        for (int i = 0; i < n; ++i) {
            const double x = start + i * step;
            const double h = height(i) * half;
            bars.addRoundedRect(QRectF(x - step * 0.35, mid - h, step * 0.7, 2 * h), 1.0, 1.0);
        }
        painter.fillPath(bars, fade);
        return;
    }
    QPainterPath top;
    top.moveTo(start, mid - height(0) * half);
    for (int i = 1; i < n; ++i) {
        // Glatka kriva kroz tačke (srednje tačke kao kontrolne).
        const QPointF prev(start + (i - 1) * step, mid - height(i - 1) * half);
        const QPointF cur(start + i * step, mid - height(i) * half);
        top.quadTo(prev, (prev + cur) / 2.0);
    }
    top.lineTo(start + (n - 1) * step, mid - height(n - 1) * half);
    if (shape_ == Shape::Line) {
        painter.strokePath(top, QPen(QBrush(fade), 2.0));
        return;
    }
    QPainterPath shape = top;
    for (int i = n - 1; i >= 0; --i) shape.lineTo(start + i * step, mid + height(i) * half);
    shape.closeSubpath();
    painter.fillPath(shape, fade);
}

// ---- miš ----------------------------------------------------------------------------------

void SeekSlider::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton || !isEnabled()) {
        QSlider::mousePressEvent(event);
        return;
    }
    const int value = valueAt(event->position().x());
    dragging_ = true;
    pressValue_ = value;
    setSliderDown(true);
    setValue(value);
    emit seekPreview(value);
    emit seekRequested(value);
    event->accept();
}

void SeekSlider::mouseMoveEvent(QMouseEvent* event) {
    const int value = valueAt(event->position().x());
    hoverX_ = event->position().x();
    update();
    if (dragging_) {
        setValue(value);
        emit seekPreview(value);
        event->accept();
    }
    if (isEnabled() && maximum() > minimum()) {
        showBubble(hoverX_, value);
    } else {
        hideBubble();
    }
}

// Vreme ispod miša. Ranije je to bio QToolTip: on je poseban prozor koji kasni za mišem, pa je
// pri pomeranju udesno miš „uletao“ u njega i traka nije dobijala pokrete (trzalo je). Sada je to
// obično dete prozora, iznad trake, kroz koje miš prolazi — isto glatko u oba smera.
void SeekSlider::showBubble(double x, int value) {
    QWidget* host = window();
    if (bubble_ != nullptr && bubble_->parentWidget() != host) {
        delete bubble_;   // traka je premeštena u drugi prozor
    }
    if (bubble_ == nullptr) {
        bubble_ = new QLabel(host);
        bubble_->setObjectName(QStringLiteral("seekTimeBubble"));
        bubble_->setAttribute(Qt::WA_TransparentForMouseEvents);
        bubble_->setAlignment(Qt::AlignCenter);
        QFont font = bubble_->font();
#if QT_VERSION >= QT_VERSION_CHECK(6, 7, 0)
        font.setFeature(QFont::Tag("tnum"), 1);   // cifre iste širine: oblačić ne „pleše“
#endif
        bubble_->setFont(font);
        if (qApp->styleSheet().isEmpty()) {   // bez teme: boje oblačića iz palete (u temi: base.qss)
            bubble_->setAutoFillBackground(true);
            bubble_->setBackgroundRole(QPalette::ToolTipBase);
            bubble_->setForegroundRole(QPalette::ToolTipText);
            bubble_->setMargin(4);
        }
    }
    bubble_->setText(formatMs(value));
    bubble_->adjustSize();
    const QSize size = bubble_->size();
    const QPoint origin = host == this ? QPoint(0, 0) : mapTo(host, QPoint(0, 0));
    constexpr int kGap = 4;
    // Iznad trake, centrirano na mišu; ako gore nema mesta, ispod; uvek unutar prozora.
    int left = origin.x() + static_cast<int>(std::lround(x)) - size.width() / 2;
    int top = origin.y() - size.height() - kGap;
    if (top < 0) top = origin.y() + height() + kGap;
    left = std::clamp(left, 2, std::max(host->width() - size.width() - 2, 2));
    top = std::clamp(top, 0, std::max(host->height() - size.height(), 0));
    bubble_->move(left, top);
    bubble_->raise();
    bubble_->show();
}

void SeekSlider::hideBubble() {
    if (bubble_ != nullptr) bubble_->hide();
}

void SeekSlider::mouseReleaseEvent(QMouseEvent* event) {
    if (!dragging_ || event->button() != Qt::LeftButton) {
        QSlider::mouseReleaseEvent(event);
        return;
    }
    const int value = valueAt(event->position().x());
    dragging_ = false;
    if (!rect().contains(event->position().toPoint())) hideBubble();   // prevučeno van trake
    setSliderDown(false);
    setValue(value);
    if (value != pressValue_) emit seekRequested(value);
    event->accept();
}

void SeekSlider::leaveEvent(QEvent* event) {
    hoverX_ = -1.0;
    if (!dragging_) hideBubble();
    update();
    QSlider::leaveEvent(event);
}

void SeekSlider::wheelEvent(QWheelEvent* event) {
    event->ignore();   // točkić ne sme slučajno da premota pesmu
}

void SeekSlider::showEvent(QShowEvent* event) {
    QSlider::showEvent(event);
    updatePulse();
}

void SeekSlider::hideEvent(QHideEvent* event) {
    QSlider::hideEvent(event);
    hideBubble();
    pulseTimer_.stop();   // skriven prozor (u traci) ne troši procesor na animaciju
    glowTimer_.stop();
}

}  // namespace aw
