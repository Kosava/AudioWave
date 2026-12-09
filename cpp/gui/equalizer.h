// cpp/gui/equalizer.h
// Ekvilajzer u interfejsu: stanje (podešavanja + engine), panel sa klizačima i prozor.
// Uz ekvilajzer je i ExtraStereo (širina stereo slike, kao u Winamp-u).
//
// EqualizerController je jedino mesto koje menja ekvilajzer: piše u config.json i šalje engine-u.
// Panel postoji na dva mesta (prozor View → Equalizer i Preferences → Equalizer); oba slušaju
// `changed`, pa su uvek usklađena.
#pragma once

#include <stdexcept>

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QGridLayout>
#include <QLabel>
#include <QList>
#include <QObject>
#include <QPushButton>
#include <QSlider>
#include <QWidget>

#include "playback/controller.h"
#include "playback/equalizer_curve.h"
#include "settings/config.h"

namespace aw {

inline constexpr int kEqSliderScale = 10;   // klizač u desetinkama dB
inline const QString kEqCustom = QStringLiteral("Custom");

// Neispravno ime preseta (poruka je za korisnika).
class PresetError : public std::runtime_error {
public:
    explicit PresetError(const QString& message) : std::runtime_error(message.toStdString()), message_(message) {}
    QString message() const { return message_; }

private:
    QString message_;
};

class EqualizerController : public QObject {
    Q_OBJECT

public:
    // `settings` (config.equalizer) mora živeti duže od kontrolera; stanje se odmah šalje engine-u.
    EqualizerController(EqualizerSettings* settings, PlaybackController* playback, QObject* parent = nullptr);

    eq::EqState state() const;
    QString preset() const { return settings_->preset; }
    EqualizerSettings& settings() { return *settings_; }
    // Ugrađeni preseti redom, pa korisnikovi po imenu.
    QStringList presetNames() const;
    bool isUserPreset(const QString& name) const;

    void setEnabled(bool enabled);
    void setGain(int band, double gainDb);
    void setGains(const eq::Gains& gains, const QString& preset = {});
    void setPreamp(double preampDb);
    void setPreventClipping(bool on);
    // ExtraStereo: širina stereo slike (1 = bez promene, 0 = mono, do 3); ne zavisi od uključenja ekvilajzera.
    double stereoWidth() const { return settings_->stereoWidth; }
    void setStereoWidth(double width);
    void applyPreset(const QString& name);
    // Baca PresetError za prazno ime ili ime ugrađenog preseta.
    void savePreset(const QString& name);
    void deletePreset(const QString& name);
    void reset();

signals:
    void changed();

private:
    void push();
    QString matchingPreset(const eq::Gains& gains) const;

    EqualizerSettings* settings_;
    PlaybackController* playback_;
};

// Kriva odziva ekvilajzera (20 Hz – 20 kHz, ±15 dB), ista matematika kao u engine-u.
class ResponseCurve : public QWidget {
    Q_OBJECT

public:
    explicit ResponseCurve(QWidget* parent = nullptr);
    void setState(const eq::EqState& state);
    const QList<double>& points() const { return points_; }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    eq::EqState state_;
    QList<double> freqs_;
    QList<double> points_;
};

// Klizači (preamp + 10 opsega), preseti, uključivanje i kriva odziva.
class EqualizerPanel : public QWidget {
    Q_OBJECT

public:
    explicit EqualizerPanel(EqualizerController* eq, QWidget* parent = nullptr);

    // Prikaz prema stanju (posle izmene ovde, u drugom panelu ili iz podešavanja).
    void refresh();
    void savePresetDialog();

    QCheckBox* enabled;
    QComboBox* presets;
    QPushButton* saveButton;
    QPushButton* deleteButton;
    QPushButton* resetButton;
    QSlider* preamp;
    QLabel* preampValue;
    QList<QSlider*> sliders;
    QList<QLabel*> values;
    QCheckBox* clipping;
    ResponseCurve* curve;
    QSlider* stereo;          // ExtraStereo, u procentima (100 = isključeno)
    QLabel* stereoValue;

private:
    QSlider* makeSlider(const QString& name);
    void addColumn(QGridLayout* grid, int column, QSlider* slider, QLabel* value, const QString& caption);

    EqualizerController* eq_;
    bool updating_ = false;
};

class EqualizerWindow : public QDialog {
    Q_OBJECT

public:
    explicit EqualizerWindow(EqualizerController* eq, QWidget* parent = nullptr);
    EqualizerPanel* panel;
};

}  // namespace aw
