// cpp/gui/player/volume_control.cpp
#include "player/volume_control.h"

#include <algorithm>
#include <cmath>

#include <QHBoxLayout>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QWheelEvent>

namespace aw {

namespace {

constexpr double kBreathPeriodMs = 2200.0;   // jedan „udah“ gradijenta
constexpr double kBarHeight = 8.0;

QColor withAlpha(QColor color, int alpha) {
    color.setAlpha(std::clamp(alpha, 0, 255));
    return color;
}

}  // namespace

// ======================================================================
// VolumeSlider
// ======================================================================

VolumeSlider::VolumeSlider(QWidget* parent) : QSlider(Qt::Horizontal, parent) {
    setRange(0, 100);
    setFocusPolicy(Qt::NoFocus);
    setCursor(Qt::PointingHandCursor);
    setAttribute(Qt::WA_OpaquePaintEvent, false);
    timer_.setInterval(kBreathIntervalMs);
    connect(&timer_, &QTimer::timeout, this, [this] { update(); });
    clock_.start();
}

void VolumeSlider::setColors(const std::optional<VolumeColors>& colors) {
    if (colors == colors_) return;
    colors_ = colors;
    update();
}

VolumeColors VolumeSlider::colors() const {
    if (colors_) return *colors_;
    const QPalette pal = palette();
    const QColor accent = pal.color(QPalette::Active, QPalette::Link);
    const QColor text = pal.color(QPalette::Active, QPalette::WindowText);
    return VolumeColors{accent, accent.lighter(120), withAlpha(text, 45), accent};
}

void VolumeSlider::setPlaying(bool playing) {
    if (playing == playing_) return;
    playing_ = playing;
    updateTimer();
}

void VolumeSlider::updateTimer() {
    if (playing_ && isVisible()) {
        if (!timer_.isActive()) timer_.start();
    } else if (timer_.isActive()) {
        timer_.stop();
        update();
    }
}

void VolumeSlider::showEvent(QShowEvent* event) {
    QSlider::showEvent(event);
    updateTimer();
}

void VolumeSlider::hideEvent(QHideEvent* event) {
    QSlider::hideEvent(event);
    timer_.stop();   // skriven prozor ne troši procesor na animaciju
}

int VolumeSlider::valueAt(double x) const {
    const double t = std::clamp(x / std::max(width(), 1), 0.0, 1.0);
    return minimum() + static_cast<int>(std::lround(t * (maximum() - minimum())));
}

void VolumeSlider::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const VolumeColors c = colors();
    const QRectF bar(0.5, (height() - kBarHeight) / 2.0, width() - 1.0, kBarHeight);
    const double radius = kBarHeight / 2.0;
    // Disanje: 0.85..1.0 dok muzika svira, inače mirno.
    const double phase = timer_.isActive() ? static_cast<double>(clock_.elapsed()) / kBreathPeriodMs * 2.0 * M_PI : M_PI / 2;
    const double breath = std::sin(phase) * 0.15 + 0.85;

    painter.setPen(Qt::NoPen);
    painter.setBrush(c.track);
    painter.drawRoundedRect(bar, radius, radius);

    const double fraction = static_cast<double>(value() - minimum()) / std::max(maximum() - minimum(), 1);
    const double fillWidth = fraction * bar.width();
    if (fillWidth > 0.5) {
        const QRectF fill(bar.left(), bar.top(), std::max(fillWidth, kBarHeight), bar.height());
        QLinearGradient gradient(fill.left(), 0, fill.right(), 0);
        gradient.setColorAt(0.0, withAlpha(c.fillFrom, static_cast<int>(c.fillFrom.alpha() * breath)));
        gradient.setColorAt(0.5, withAlpha(c.fillTo, static_cast<int>(c.fillTo.alpha() * breath)));
        gradient.setColorAt(1.0, withAlpha(c.fillFrom, static_cast<int>(c.fillFrom.alpha() * breath)));
        painter.setBrush(gradient);
        painter.drawRoundedRect(fill, radius, radius);
    }
    if (value() > minimum()) {
        const double glow = std::sin(phase) * 0.2 + 0.6;
        painter.setPen(QPen(withAlpha(c.outline, static_cast<int>(glow * 120)), 1.0));
        painter.setBrush(Qt::NoBrush);
        painter.drawRoundedRect(bar, radius, radius);
    }
}

void VolumeSlider::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) {
        QSlider::mousePressEvent(event);
        return;
    }
    dragging_ = true;
    setSliderDown(true);
    setValue(valueAt(event->position().x()));
    event->accept();
}

void VolumeSlider::mouseMoveEvent(QMouseEvent* event) {
    if (dragging_) {
        setValue(valueAt(event->position().x()));
        event->accept();
        return;
    }
    QSlider::mouseMoveEvent(event);
}

void VolumeSlider::mouseReleaseEvent(QMouseEvent* event) {
    if (!dragging_ || event->button() != Qt::LeftButton) {
        QSlider::mouseReleaseEvent(event);
        return;
    }
    dragging_ = false;
    setSliderDown(false);
    event->accept();
}

// ======================================================================
// VolumeControl
// ======================================================================

VolumeControl::VolumeControl(IconFactory iconFactory, QWidget* parent)
    : QWidget(parent), muteButton(new QToolButton(this)), slider(new VolumeSlider(this)),
      percentLabel(new QLabel(this)), icon_(std::move(iconFactory)) {
    muteButton->setObjectName(QStringLiteral("muteButton"));
    muteButton->setCheckable(true);
    muteButton->setAutoRaise(true);
    muteButton->setIconSize(QSize(18, 18));
    muteButton->setFixedSize(32, 32);
    muteButton->setFocusPolicy(Qt::NoFocus);
    connect(muteButton, &QToolButton::toggled, this, [this](bool checked) {
        muted_ = checked;
        refresh();
        emit muteToggled(checked);
    });

    slider->setObjectName(QStringLiteral("volumeSlider"));
    slider->setFixedWidth(120);
    connect(slider, &QSlider::valueChanged, this, [this](int value) {
        refresh();
        emit volumeChanged(value / 100.0);
    });

    percentLabel->setObjectName(QStringLiteral("volumeLabel"));
    percentLabel->setAlignment(Qt::AlignCenter);
    percentLabel->setMinimumWidth(percentLabel->fontMetrics().horizontalAdvance(QStringLiteral("100%")) + 14);
    percentLabel->setFixedHeight(percentLabel->fontMetrics().height() + 8);

    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);
    layout->addWidget(muteButton, 0, Qt::AlignVCenter);
    layout->addWidget(slider, 0, Qt::AlignVCenter);
    layout->addWidget(percentLabel, 0, Qt::AlignVCenter);
    refresh();
}

void VolumeControl::setVolume(double volume) {
    const bool blocked = slider->blockSignals(true);
    slider->setValue(static_cast<int>(std::nearbyint(volume * 100)));
    slider->blockSignals(blocked);
    slider->update();
    refresh();
}

void VolumeControl::setMuted(bool muted) {
    muted_ = muted;
    const bool blocked = muteButton->blockSignals(true);
    muteButton->setChecked(muted);
    muteButton->blockSignals(blocked);
    refresh();
}

void VolumeControl::wheelEvent(QWheelEvent* event) {
    wheelRemainder_ += event->angleDelta().y();
    const int steps = wheelRemainder_ / 120;   // ka nuli, pa gore i dole rade jednako
    wheelRemainder_ -= steps * 120;
    if (steps != 0) slider->setValue(slider->value() + steps * kWheelStep);
    event->accept();
}

void VolumeControl::refresh() {
    const int value = slider->value();
    QString name;
    if (muted_ || value == 0) {
        name = QStringLiteral("volume-mute");
    } else if (value < 50) {
        name = QStringLiteral("volume-low");
    } else {
        name = QStringLiteral("volume");
    }
    if (icon_) muteButton->setIcon(icon_(name));
    muteButton->setToolTip(muted_ ? QStringLiteral("Unmute (M)") : QStringLiteral("Mute (M)"));
    slider->setToolTip(QStringLiteral("Volume: %1%").arg(value));
    percentLabel->setText(muted_ ? QStringLiteral("Mute") : QStringLiteral("%1%").arg(value));
}

}  // namespace aw
