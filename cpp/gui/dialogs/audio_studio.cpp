#include "audio_studio.h"
#include "player/audio_monitor.h"
#include "playback/controller.h"
#include "settings/config.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QTabWidget>
namespace aw {
AudioStudio::AudioStudio(PlaybackController *c, PlaybackSettings *options, const QString &path,
                         QWidget *parent)
    : QDialog(parent), controller_(c), store_(path, QSettings::IniFormat) {
    setWindowTitle(tr("Audio Studio"));
    resize(760, 620);
    auto *layout = new QVBoxLayout(this);
    auto *status = new QLabel;
    status->setWordWrap(true);
    layout->addWidget(status);
    auto refresh = [c, status] {
        auto *engine = c->captureEngine();
        if (!engine)
            return;
        QString mode = tr("Shared / DSP");
        if (engine->direct_output())
            mode = c->muted() || c->volume() != 1 ? tr("Direct PCM16 • volume modified")
                                                  : tr("Direct PCM16 • unity gain");
        status->setText(tr("%1 • %2 • %3 Hz • %4")
                            .arg(c->backendName(), c->deviceName())
                            .arg(engine->sample_rate())
                            .arg(mode));
    };
    refresh();
    connect(c, &PlaybackController::volumeChanged, this, refresh);
    connect(c, &PlaybackController::mutedChanged, this, refresh);
    connect(c, &PlaybackController::deviceChanged, this, refresh);
    auto *tabs = new QTabWidget;
    layout->addWidget(tabs);
    auto *visual = new QWidget;
    tabs->addTab(visual, tr("Visualizer"));
    auto *v = new QVBoxLayout(visual);
    auto *mode = new QComboBox;
    mode->addItems({tr("Spectrum"), tr("VU meters"), tr("Waveform"), tr("Stereo phase")});
    auto *monitor = new AudioMonitor(c->captureEngine());
    v->addWidget(mode);
    v->addWidget(monitor, 1);
    v->addWidget(new QLabel(tr("Signal before volume control • 0 VU = −18 dBFS RMS")));
    connect(mode, &QComboBox::currentIndexChanged, monitor, &AudioMonitor::setMode);
    auto *eq = new QWidget;
    tabs->addTab(eq, tr("Parametric EQ"));
    auto *grid = new QGridLayout(eq);
    grid->setVerticalSpacing(3);
    curve_ = new AudioMonitor(nullptr);
    curve_->setMode(AudioMonitor::Response);
    if (auto *engine = c->captureEngine()) {
        float zero[2]{};
        curve_->consume(zero, 1, engine->sample_rate());
        if (engine->direct_output())
            tabs->setTabEnabled(1, false);
    }
    grid->addWidget(curve_, 0, 0, 1, 6);
    auto *row = new QHBoxLayout;
    grid->addLayout(row, 1, 0, 1, 6);
    enabled_ = new QCheckBox(tr("Enable"));
    row->addWidget(enabled_);
    auto *presets = new QComboBox;
    presets->addItems({tr("Flat"), tr("Bass"), tr("Voice"), tr("Loudness")});
    store_.beginGroup(QStringLiteral("profiles"));
    presets->addItems(store_.childKeys());
    store_.endGroup();
    presets->setCurrentIndex(-1);
    presets->setPlaceholderText(tr("Load profile"));
    row->addWidget(presets, 1);
    auto *save = new QPushButton(tr("Save as…"));
    auto *del = new QPushButton(tr("Delete"));
    row->addWidget(save);
    row->addWidget(del);
    auto field = [&](int r, int col, double min, double max, double step, double initial,
                     const QString &suffix) {
        auto *box = new QDoubleSpinBox;
        box->setRange(min, max);
        box->setSingleStep(step);
        box->setValue(initial);
        box->setSuffix(suffix);
        box->setKeyboardTracking(false);
        fields_.append(box);
        grid->addWidget(box, r, col);
        connect(box, &QDoubleSpinBox::valueChanged, this, [this] { apply(); });
    };
    grid->addWidget(new QLabel(tr("Preamp")), 2, 0);
    field(2, 1, -24, 24, .5, 0, tr(" dB"));
    for (int col : {0, 3}) {
        grid->addWidget(new QLabel(tr("Frequency")), 3, col);
        grid->addWidget(new QLabel(tr("Gain")), 3, col + 1);
        grid->addWidget(new QLabel(tr("Q")), 3, col + 2);
    }
    for (int i = 0; i < 10; ++i) {
        int r = 4 + i % 5, col = i / 5 * 3;
        field(r, col, 20, 20000, 10, kEqFrequencies[i], tr(" Hz"));
        field(r, col + 1, -24, 24, .5, 0, tr(" dB"));
        field(r, col + 2, .2, 12, .05, 1.41, {});
    }
    connect(enabled_, &QCheckBox::toggled, this, [this] { apply(); });
    connect(presets, &QComboBox::activated, this, [this, presets](int i) {
        if (i >= 4) {
            load(store_.value(QStringLiteral("profiles/") + presets->currentText()).toList());
            return;
        }
        QVariantList values{i != 0, i ? -6 : 0};
        for (int j = 0; j < 10; ++j) {
            int gain = 0;
            if ((i == 1 || i == 3) && j <= 2)
                gain = 4;
            if (i == 2 && j >= 5 && j <= 7)
                gain = 3;
            if (i == 3 && j >= 8)
                gain = 3;
            values << kEqFrequencies[j] << gain << 1.41;
        }
        load(values);
    });
    connect(save, &QPushButton::clicked, this, [this, presets] {
        auto name = QInputDialog::getText(this, tr("Save profile"), tr("New profile name")).trimmed();
        if (name.isEmpty())
            return;
        if (name.contains(u'/') || name.contains(u'\\') || presets->findText(name) >= 0) {
            QMessageBox::warning(this, tr("Profile"), tr("Choose a unique name without slashes."));
            return;
        }
        store_.setValue(QStringLiteral("profiles/") + name, store_.value(QStringLiteral("active")));
        store_.sync();
        presets->addItem(name);
        presets->setCurrentIndex(presets->count() - 1);
    });
    connect(del, &QPushButton::clicked, this, [this, presets] {
        int i = presets->currentIndex();
        if (i < 4 || QMessageBox::question(this, tr("Profile"),
                                           tr("Delete %1?").arg(presets->currentText())) != QMessageBox::Yes)
            return;
        store_.remove(QStringLiteral("profiles/") + presets->currentText());
        presets->removeItem(i);
        presets->setCurrentIndex(-1);
    });
    load(store_.value(QStringLiteral("active")).toList());
    auto *out = new QWidget;
    tabs->addTab(out, tr("Output"));
    output(out, options);
}
void AudioStudio::load(const QVariantList &list) {
    if (list.size() != fields_.size() + 1)
        return;
    loading_ = true;
    enabled_->setChecked(list.first().toBool());
    for (int i = 0; i < fields_.size(); ++i)
        fields_[i]->setValue(list[i + 1].toDouble());
    loading_ = false;
    apply();
}
void AudioStudio::apply() {
    if (loading_)
        return;
    EqSettings eq;
    eq.enabled = enabled_->isChecked();
    eq.preamp_db = fields_[0]->value();
    for (int i = 0; i < 10; ++i) {
        eq.frequencies[i] = fields_[1 + i * 3]->value();
        eq.gains_db[i] = fields_[2 + i * 3]->value();
        eq.quality[i] = fields_[3 + i * 3]->value();
    }
    curve_->setCurve(eq);
    if (auto *engine = controller_->captureEngine())
        engine->set_parametric(eq);
    QVariantList list{eq.enabled};
    for (auto *box : fields_)
        list << box->value();
    store_.setValue(QStringLiteral("active"), list);
}
void AudioStudio::output(QWidget *page, PlaybackSettings *opt) {
    auto *form = new QFormLayout(page);
    auto *rate = new QComboBox;
    rate->addItem(tr("Device default"), 0);
    for (int hz : {44100, 48000, 88200, 96000, 176400, 192000})
        rate->addItem(QString::number(hz), hz);
    rate->setCurrentIndex(rate->findData(opt->outputRate));
    form->addRow(tr("Sample rate (Hz)"), rate);
    auto *period = new QSpinBox;
    period->setRange(4, 100);
    period->setSpecialValueText(tr("Auto"));
    period->setValue(opt->periodMs);
    form->addRow(tr("Requested period (ms)"), period);
    auto *buffer = new QSpinBox;
    buffer->setRange(100, 5000);
    buffer->setValue(opt->bufferMs);
    form->addRow(tr("Decoder buffer (ms)"), buffer);
    auto *direct = new QCheckBox(tr("Exclusive PCM16 • bit-perfect at unity gain"));
    direct->setChecked(opt->direct);
    form->addRow(direct);
    auto *hw = new QLineEdit(opt->alsaHw);
#ifdef Q_OS_LINUX
    form->addRow(tr("ALSA hardware device"), hw);
    hw->setEnabled(opt->direct);
    connect(direct, &QCheckBox::toggled, hw, &QLineEdit::setEnabled);
#else
    hw->setParent(page);
    hw->hide();
#endif
    auto *info = new QLabel(
        tr("Exclusive mode accepts only stereo 16-bit PCM or FLAC at the device rate. DSP and crossfade are "
           "bypassed. Mute and volume remain active. Check amplifier volume before choosing 100% gain."));
    info->setWordWrap(true);
    form->addRow(info);
    auto *applyButton = new QPushButton(tr("Apply on next launch"));
    form->addRow(applyButton);
    auto *result = new QLabel;
    form->addRow(result);
    connect(applyButton, &QPushButton::clicked, this, [=] {
#ifdef Q_OS_LINUX
        if (direct->isChecked() &&
            !QRegularExpression(QStringLiteral("^hw:[0-9]+,[0-9]+$")).match(hw->text()).hasMatch()) {
            result->setText(tr("Use an ALSA device such as hw:0,0."));
            return;
        }
#endif
        opt->alsaHw = hw->text();
        opt->outputRate = rate->currentData().toInt();
        opt->periodMs = period->value() == 4 ? 0 : period->value();
        opt->bufferMs = buffer->value();
        opt->direct = direct->isChecked();
        result->setText(tr("Restart AudioWave to use these settings."));
    });
}
} // namespace aw
