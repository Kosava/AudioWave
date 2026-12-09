// cpp/gui/equalizer.cpp
#include "equalizer.h"

#include <algorithm>
#include <cmath>

#include <QGridLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QVBoxLayout>

namespace aw {

namespace {

// Oznaka vrednosti koja na dvoklik vraća svoj klizač na 0 dB.
class ValueLabel : public QLabel {
public:
    ValueLabel(QSlider* slider, QWidget* parent) : QLabel(parent), slider_(slider) {}

protected:
    void mouseDoubleClickEvent(QMouseEvent* event) override {
        slider_->setValue(0);
        event->accept();
    }

private:
    QSlider* slider_;
};

QString signedDb(double value) { return QString::asprintf("%+.1f", value); }

QString stereoText(int percent) {
    if (percent == 100) return QStringLiteral("Off");
    if (percent == 0) return QStringLiteral("Mono");
    return QStringLiteral("%1 %").arg(percent);
}

// Oznaka ExtraStereo vrednosti: dvoklik vraća 100 % (isključeno).
class StereoLabel : public QLabel {
public:
    StereoLabel(QSlider* slider, QWidget* parent) : QLabel(parent), slider_(slider) {}

protected:
    void mouseDoubleClickEvent(QMouseEvent* event) override {
        slider_->setValue(100);
        event->accept();
    }

private:
    QSlider* slider_;
};

}  // namespace

// ======================================================================
// EqualizerController
// ======================================================================

EqualizerController::EqualizerController(EqualizerSettings* settings, PlaybackController* playback, QObject* parent)
    : QObject(parent), settings_(settings), playback_(playback) {
    playback_->setStereoWidth(settings_->stereoWidth);
    push();
}

void EqualizerController::setStereoWidth(double width) {
    const double value = std::round(std::clamp(std::isfinite(width) ? width : 1.0, 0.0, 3.0) * 100.0) / 100.0;
    if (value == settings_->stereoWidth) return;
    settings_->stereoWidth = value;
    playback_->setStereoWidth(value);
    emit changed();
}

eq::EqState EqualizerController::state() const {
    return eq::EqState{settings_->enabled, settings_->preampDb, settings_->gainsDb, settings_->preventClipping};
}

QStringList EqualizerController::presetNames() const {
    QStringList names;
    for (const auto& [name, gains] : eq::presets()) names.append(name);
    QStringList user = settings_->userPresets.keys();
    std::sort(user.begin(), user.end(),
              [](const QString& a, const QString& b) { return a.toCaseFolded() < b.toCaseFolded(); });
    return names + user;
}

bool EqualizerController::isUserPreset(const QString& name) const {
    if (!settings_->userPresets.contains(name)) return false;
    return std::none_of(eq::presets().cbegin(), eq::presets().cend(), [&name](const auto& p) { return p.first == name; });
}

void EqualizerController::push() {
    playback_->setEqualizer(state());
    emit changed();
}

void EqualizerController::setEnabled(bool enabled) {
    if (settings_->enabled == enabled) return;
    settings_->enabled = enabled;
    push();
}

void EqualizerController::setGain(int band, double gainDb) {
    if (band < 0 || band >= eq::kBands) return;
    eq::Gains gains = settings_->gainsDb;
    gains[band] = gainDb;
    setGains(gains);
}

void EqualizerController::setGains(const eq::Gains& raw, const QString& preset) {
    const eq::Gains gains = eq::clampGains(raw);
    if (gains == settings_->gainsDb && preset == settings_->preset) return;
    settings_->gainsDb = gains;
    settings_->preset = preset.isEmpty() ? matchingPreset(gains) : preset;
    if (!settings_->enabled && std::any_of(gains.cbegin(), gains.cend(), [](double g) { return g != 0.0; })) {
        settings_->enabled = true;   // pomeren klizač = korisnik želi da čuje razliku
    }
    push();
}

void EqualizerController::setPreamp(double preampDb) {
    const double value = eq::round1(std::clamp(preampDb, -eq::kMaxDb, eq::kMaxDb));
    if (value == settings_->preampDb) return;
    settings_->preampDb = value;
    push();
}

void EqualizerController::setPreventClipping(bool on) {
    if (settings_->preventClipping == on) return;
    settings_->preventClipping = on;
    push();
}

void EqualizerController::applyPreset(const QString& name) {
    for (const auto& [preset, gains] : eq::presets()) {
        if (preset == name) {
            setGains(gains, name);
            return;
        }
    }
    if (settings_->userPresets.contains(name)) setGains(settings_->userPresets.value(name), name);
}

void EqualizerController::savePreset(const QString& raw) {
    const QString name = raw.trimmed().left(40);
    if (name.isEmpty()) throw PresetError(QStringLiteral("Please enter a name."));
    const bool builtin =
        std::any_of(eq::presets().cbegin(), eq::presets().cend(), [&name](const auto& p) { return p.first == name; });
    if (builtin || name == kEqCustom) {
        throw PresetError(QStringLiteral("“%1” is a built-in preset. Please choose another name.").arg(name));
    }
    settings_->userPresets.insert(name, settings_->gainsDb);
    settings_->preset = name;
    emit changed();
}

void EqualizerController::deletePreset(const QString& name) {
    if (!isUserPreset(name)) return;
    settings_->userPresets.remove(name);
    if (settings_->preset == name) settings_->preset.clear();
    emit changed();
}

void EqualizerController::reset() {
    settings_->preampDb = 0.0;
    setGains(eq::Gains(eq::kBands, 0.0), QStringLiteral("Flat"));
    push();
}

QString EqualizerController::matchingPreset(const eq::Gains& gains) const {
    for (const auto& [name, values] : eq::presets()) {
        if (eq::clampGains(values) == gains) return name;
    }
    for (auto it = settings_->userPresets.cbegin(); it != settings_->userPresets.cend(); ++it) {
        if (eq::clampGains(it.value()) == gains) return it.key();
    }
    return {};
}

// ======================================================================
// ResponseCurve
// ======================================================================

ResponseCurve::ResponseCurve(QWidget* parent) : QWidget(parent), freqs_(eq::curveFrequencies(140)) {
    setMinimumHeight(70);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    points_ = QList<double>(freqs_.size(), 0.0);
}

void ResponseCurve::setState(const eq::EqState& state) {
    state_ = state;
    const double preamp = state.effectivePreamp();
    for (qsizetype i = 0; i < freqs_.size(); ++i) points_[i] = eq::responseDb(state.gainsDb, freqs_.at(i), preamp);
    update();
}

void ResponseCurve::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const QRectF rect = QRectF(this->rect()).adjusted(4, 4, -4, -4);
    QColor grid = palette().color(QPalette::Mid);
    grid.setAlpha(110);
    painter.setPen(QPen(grid, 1));
    static constexpr double limit = 15.0;
    auto y = [&rect](double db) { return rect.center().y() - std::clamp(db, -limit, limit) / limit * rect.height() / 2; };
    auto x = [&rect](double freq) { return rect.left() + (std::log10(freq) - std::log10(20.0)) / 3.0 * rect.width(); };
    for (double db : {-12.0, -6.0, 0.0, 6.0, 12.0}) painter.drawLine(QPointF(rect.left(), y(db)), QPointF(rect.right(), y(db)));
    for (double freq : eq::kFrequencies) painter.drawLine(QPointF(x(freq), rect.top()), QPointF(x(freq), rect.bottom()));
    const QColor color = state_.enabled ? palette().color(QPalette::Highlight) : palette().color(QPalette::PlaceholderText);
    QPainterPath path;
    for (qsizetype i = 0; i < freqs_.size(); ++i) {
        const QPointF point(x(freqs_.at(i)), y(state_.enabled ? points_.at(i) : 0.0));
        if (i == 0) {
            path.moveTo(point);
        } else {
            path.lineTo(point);
        }
    }
    painter.setPen(QPen(color, 2));
    painter.drawPath(path);
}

// ======================================================================
// EqualizerPanel
// ======================================================================

EqualizerPanel::EqualizerPanel(EqualizerController* eq, QWidget* parent) : QWidget(parent), eq_(eq) {
    setObjectName(QStringLiteral("equalizerPanel"));
    enabled = new QCheckBox(QStringLiteral("Enable equalizer"), this);
    connect(enabled, &QCheckBox::toggled, this, [this](bool on) {
        if (!updating_) eq_->setEnabled(on);
    });
    presets = new QComboBox(this);
    presets->setObjectName(QStringLiteral("eqPresets"));
    presets->setMinimumContentsLength(14);
    connect(presets, &QComboBox::activated, this, [this](int index) {
        const QString name = presets->itemText(index);
        if (name != kEqCustom) eq_->applyPreset(name);
    });
    saveButton = new QPushButton(QStringLiteral("Save…"), this);
    saveButton->setToolTip(QStringLiteral("Save the current settings as your own preset"));
    connect(saveButton, &QPushButton::clicked, this, &EqualizerPanel::savePresetDialog);
    deleteButton = new QPushButton(QStringLiteral("Delete"), this);
    connect(deleteButton, &QPushButton::clicked, this, [this] { eq_->deletePreset(presets->currentText()); });
    resetButton = new QPushButton(QStringLiteral("Reset"), this);
    resetButton->setToolTip(QStringLiteral("All bands and the preamp back to 0 dB"));
    connect(resetButton, &QPushButton::clicked, eq_, &EqualizerController::reset);
    auto* top = new QHBoxLayout;
    top->addWidget(enabled);
    top->addStretch(1);
    top->addWidget(new QLabel(QStringLiteral("Preset:"), this));
    top->addWidget(presets);
    top->addWidget(saveButton);
    top->addWidget(deleteButton);
    top->addWidget(resetButton);

    auto* grid = new QGridLayout;
    grid->setHorizontalSpacing(6);
    preamp = makeSlider(QStringLiteral("Preamp"));
    preampValue = new ValueLabel(preamp, this);
    addColumn(grid, 0, preamp, preampValue, QStringLiteral("Preamp"));
    connect(preamp, &QSlider::valueChanged, this, [this](int v) {
        if (!updating_) eq_->setPreamp(v / static_cast<double>(kEqSliderScale));
    });
    grid->setColumnMinimumWidth(1, 14);
    for (int band = 0; band < eq::kBands; ++band) {
        QSlider* slider = makeSlider(QString::number(eq::kFrequencies[band], 'g', 6) + QStringLiteral(" Hz"));
        auto* value = new ValueLabel(slider, this);
        sliders.append(slider);
        values.append(value);
        addColumn(grid, band + 2, slider, value, QString::fromLatin1(eq::kBandLabels[band]));
        connect(slider, &QSlider::valueChanged, this, [this, band](int v) {
            if (!updating_) eq_->setGain(band, v / static_cast<double>(kEqSliderScale));
        });
    }
    auto* scale = new QVBoxLayout;
    const QString max = QString::number(eq::kMaxDb, 'g', 6);
    const QStringList marks{QStringLiteral("+%1 dB").arg(max), QStringLiteral("0 dB"), QStringLiteral("−%1 dB").arg(max)};
    for (const QString& text : marks) {
        auto* label = new QLabel(text, this);
        label->setForegroundRole(QPalette::PlaceholderText);
        scale->addWidget(label);
        if (text != marks.last()) scale->addStretch(1);
    }
    grid->addLayout(scale, 1, eq::kBands + 2);

    clipping = new QCheckBox(QStringLiteral("Prevent clipping"), this);
    clipping->setToolTip(QStringLiteral("Lower the volume as much as the bands raise it, so loud parts don't distort"));
    connect(clipping, &QCheckBox::toggled, this, [this](bool on) {
        if (!updating_) eq_->setPreventClipping(on);
    });
    curve = new ResponseCurve(this);

    stereo = new QSlider(Qt::Horizontal, this);
    stereo->setObjectName(QStringLiteral("extraStereo"));
    stereo->setRange(0, 300);
    stereo->setSingleStep(5);
    stereo->setPageStep(25);
    stereo->setTickPosition(QSlider::TicksBelow);
    stereo->setTickInterval(50);
    stereo->setAccessibleName(QStringLiteral("ExtraStereo"));
    stereo->setToolTip(QStringLiteral("Stereo width: 100 % leaves the sound as it is, less narrows it (0 % = mono), "
                                      "more widens it. Double-click the value to turn it off."));
    stereoValue = new StereoLabel(stereo, this);
    stereoValue->setMinimumWidth(fontMetrics().horizontalAdvance(QStringLiteral("Mono_00")));
    connect(stereo, &QSlider::valueChanged, this, [this](int v) {
        stereoValue->setText(stereoText(v));
        if (!updating_) eq_->setStereoWidth(v / 100.0);
    });
    auto* bottom = new QHBoxLayout;
    bottom->addWidget(clipping);
    bottom->addStretch(1);
    bottom->addWidget(new QLabel(QStringLiteral("ExtraStereo:"), this));
    bottom->addWidget(stereo, 1);
    bottom->addWidget(stereoValue);

    auto* layout = new QVBoxLayout(this);
    layout->addLayout(top);
    layout->addLayout(grid, 1);
    layout->addWidget(curve);
    layout->addLayout(bottom);
    connect(eq_, &EqualizerController::changed, this, &EqualizerPanel::refresh);
    refresh();
}

QSlider* EqualizerPanel::makeSlider(const QString& name) {
    auto* slider = new QSlider(Qt::Vertical, this);
    slider->setRange(static_cast<int>(-eq::kMaxDb * kEqSliderScale), static_cast<int>(eq::kMaxDb * kEqSliderScale));
    slider->setSingleStep(5);
    slider->setPageStep(30);
    slider->setTickPosition(QSlider::TicksBothSides);
    slider->setTickInterval(6 * kEqSliderScale);
    slider->setMinimumHeight(150);
    slider->setAccessibleName(name);
    slider->setToolTip(name + QStringLiteral(" — drag, or use the arrow keys; double-click the value to reset"));
    return slider;
}

void EqualizerPanel::addColumn(QGridLayout* grid, int column, QSlider* slider, QLabel* value, const QString& caption) {
    value->setAlignment(Qt::AlignCenter);
    value->setMinimumWidth(fontMetrics().horizontalAdvance(QStringLiteral("+12.0")) + 4);
    auto* label = new QLabel(caption, this);
    label->setAlignment(Qt::AlignCenter);
    grid->addWidget(value, 0, column);
    grid->addWidget(slider, 1, column, Qt::AlignHCenter);
    grid->addWidget(label, 2, column);
}

void EqualizerPanel::refresh() {
    updating_ = true;
    const eq::EqState state = eq_->state();
    enabled->setChecked(state.enabled);
    clipping->setChecked(state.preventClipping);
    preamp->setValue(static_cast<int>(std::nearbyint(state.preampDb * kEqSliderScale)));
    preampValue->setText(signedDb(state.preampDb));
    for (int band = 0; band < eq::kBands && band < state.gainsDb.size(); ++band) {
        sliders[band]->setValue(static_cast<int>(std::nearbyint(state.gainsDb.at(band) * kEqSliderScale)));
        values[band]->setText(signedDb(state.gainsDb.at(band)));
    }
    const QStringList names = eq_->presetNames();
    const QString current = names.contains(eq_->preset()) ? eq_->preset() : kEqCustom;
    presets->clear();
    presets->addItems(current != kEqCustom ? names : QStringList{kEqCustom} + names);
    presets->setCurrentText(current);
    deleteButton->setEnabled(eq_->isUserPreset(current));
    curve->setState(state);
    const int width = static_cast<int>(std::lround(eq_->stereoWidth() * 100.0));
    stereo->setValue(width);
    stereoValue->setText(stereoText(width));
    updating_ = false;
}

void EqualizerPanel::savePresetDialog() {
    const QString current = eq_->isUserPreset(eq_->preset()) ? eq_->preset() : QString();
    bool ok = false;
    const QString name = QInputDialog::getText(this, QStringLiteral("Save Preset"), QStringLiteral("Preset name:"),
                                               QLineEdit::Normal, current, &ok);
    if (!ok) return;
    try {
        eq_->savePreset(name);
    } catch (const PresetError& error) {
        QMessageBox::warning(this, QStringLiteral("Save Preset"), error.message());
    }
}

// ======================================================================
// EqualizerWindow
// ======================================================================

EqualizerWindow::EqualizerWindow(EqualizerController* eq, QWidget* parent) : QDialog(parent) {
    setObjectName(QStringLiteral("equalizerWindow"));
    setWindowTitle(QStringLiteral("Equalizer"));
    setModal(false);
    panel = new EqualizerPanel(eq, this);
    auto* layout = new QVBoxLayout(this);
    layout->addWidget(panel);
    auto* close = new QPushButton(QStringLiteral("Close"), this);
    connect(close, &QPushButton::clicked, this, &QDialog::close);
    auto* row = new QHBoxLayout;
    row->addStretch(1);
    row->addWidget(close);
    layout->addLayout(row);
}

}  // namespace aw
