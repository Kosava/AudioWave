#include "dialogs/audio_studio.h"
#include "player/audio_monitor.h"
// cpp/tests/gui/test_audio_ui.cpp
// Faza 5 u interfejsu: Preferences → Sound (ReplayGain, crossfade), ExtraStereo uz ekvilajzer i
// progress bar sa talasom pesme i pulsom (Preferences → Appearance → Seek bar).
#include <cmath>

#include <QComboBox>
#include <QDataStream>
#include <QDoubleSpinBox>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include "dialogs/preferences_dialog.h"
#include "gui_support.h"
#include "main_window.h"
#include "test_support.h"

using namespace aw;
using namespace aw::test;

namespace {

struct Rig {
    explicit Rig(AppConfig start = {}, ThemeManager* themes = nullptr) {
        config = std::move(start);
        controller = std::make_unique<PlaybackController>(&engine, nullptr, 10'000);
        player = std::make_unique<PlaylistPlayer>(controller.get());
        session = std::make_unique<SessionStore>(tmp.filePath(QStringLiteral("session")));
        manager = std::make_unique<PlaylistManager>(QList<PlaylistPtr>{Playlist::create(QStringLiteral("P"))});
        waveforms = std::make_unique<WaveformService>(tmp.filePath(QStringLiteral("waveforms")));
        MainWindowServices services;
        services.player = player.get();
        services.icons = &icons;
        services.config = &config;
        services.session = session.get();
        services.manager = manager.get();
        services.waveforms = waveforms.get();
        services.themes = themes;
        services.bus = BusConnection(QStringLiteral("aw-no-bus"));
        window = std::make_unique<MainWindow>(services);
        window->resize(900, 500);
        window->show();
        if (!QTest::qWaitForWindowExposed(window.get())) qWarning("window not exposed");
    }
    ~Rig() {
        window.reset();
        controller->shutdown();
    }
    SeekSlider* slider() const { return window->playerBar->seekSlider; }
    // Engine „pušta“ fajl ili stream.
    void play(const QString& uri, qint64 duration) {
        const quint64 id = controller->playUri(uri);
        engine.startTrack(id, uri, duration, duration > 0);
        controller->poll();
    }

    QTemporaryDir tmp;
    FakeAudioEngine engine;
    std::unique_ptr<PlaybackController> controller;
    std::unique_ptr<PlaylistPlayer> player;
    AppConfig config;
    std::unique_ptr<SessionStore> session;
    std::unique_ptr<PlaylistManager> manager;
    std::unique_ptr<WaveformService> waveforms;
    IconProvider icons;
    std::unique_ptr<MainWindow> window;
};

// Koliko piksela slike ima boju blisku `color`.
int pixelsLike(const QImage& image, const QColor& color) {
    int n = 0;
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            const QColor c = image.pixelColor(x, y);
            if (std::abs(c.red() - color.red()) + std::abs(c.green() - color.green()) + std::abs(c.blue() - color.blue()) < 40) ++n;
        }
    }
    return n;
}

}  // namespace

class TestAudioUi : public QObject {
    Q_OBJECT

private slots:
    void stereoSpectrumAndStudio() {
        AudioMonitor monitor(nullptr);
        float data[8192];
        for (int i = 0; i < 4096; ++i) {
            data[2*i] = .2 * std::sin(2 * M_PI * i / 32);
            data[2*i+1] = -data[2*i];
        }
        monitor.consume(data,4096,48000);
        QCOMPARE(monitor.peakHz(),1500.f);
        QVERIFY(std::abs(monitor.rms(0) - .141421) < .0001);
        QCOMPARE(monitor.rms(0),monitor.rms(1));
        for (int i = 0; i < 4; ++i) {
            monitor.setMode(i);
            QVERIFY(!monitor.grab().isNull());
        }
        Rig rig;
        auto* studio = rig.window->findChild<AudioStudio*>();
        QVERIFY(studio);
        QString path = rig.tmp.filePath(QStringLiteral("profile.ini"));
        {
            AudioStudio editor(rig.controller.get(), &rig.config.playback, path);
            editor.findChild<QDoubleSpinBox*>()->setValue(-4.5);
        }
        AudioStudio editor(rig.controller.get(), &rig.config.playback, path);
        QCOMPARE(editor.findChild<QDoubleSpinBox*>()->value(),-4.5);
    }

    void savedSoundSettingsReachTheEngineAtStartup() {
        AppConfig config;
        config.audio.replayGainMode = QStringLiteral("track");
        config.audio.replayGainPreampDb = 2.5;
        config.audio.crossfade = true;
        config.audio.crossfadeSeconds = 5.0;
        config.audio.crossfadeManualMs = 300;
        config.equalizer.stereoWidth = 1.4;
        Rig rig(config);
        QCOMPARE(rig.engine.replayGain.mode, ReplayGainMode::Track);
        QCOMPARE(rig.engine.replayGain.preamp_db, 2.5f);
        QCOMPARE(rig.engine.crossfade.auto_ms, 5000);
        QCOMPARE(rig.engine.crossfade.manual_ms, 300);
        QCOMPARE(rig.engine.stereoWidth, 1.4);
    }

    void soundPageChangesReplayGainAndCrossfade() {
        Rig rig;
        PreferencesDialog* prefs = rig.window->showPreferences(QStringLiteral("sound"));
        QCOMPARE(prefs->currentPage(), QStringLiteral("sound"));
        QVERIFY(!prefs->replayGainPreamp->isEnabled());   // ReplayGain isključen
        QVERIFY(!prefs->crossfadeSeconds->isEnabled());
        prefs->replayGainMode->setCurrentIndex(prefs->replayGainMode->findData(QStringLiteral("album")));
        emit prefs->replayGainMode->activated(prefs->replayGainMode->currentIndex());
        QCOMPARE(rig.config.audio.replayGainMode, QStringLiteral("album"));
        QCOMPARE(rig.engine.replayGain.mode, ReplayGainMode::Album);
        QVERIFY(prefs->replayGainPreamp->isEnabled());
        prefs->replayGainPreamp->setValue(-3.0);
        QCOMPARE(rig.engine.replayGain.preamp_db, -3.0f);
        prefs->replayGainClipping->setChecked(false);
        QVERIFY(!rig.engine.replayGain.prevent_clipping);

        prefs->crossfade->setChecked(true);
        QVERIFY(prefs->crossfadeSeconds->isEnabled());
        QCOMPARE(rig.engine.crossfade.auto_ms, 4000);   // podrazumevano 4 s
        prefs->crossfadeSeconds->setValue(2.5);
        QCOMPARE(rig.engine.crossfade.auto_ms, 2500);
        QCOMPARE(rig.config.audio.crossfadeSeconds, 2.5);
        prefs->crossfadeManual->setValue(500);
        QCOMPARE(rig.engine.crossfade.manual_ms, 500);
        prefs->crossfadeAlbum->setChecked(true);
        QVERIFY(rig.config.audio.crossfadeSameAlbum);
        QVERIFY(rig.controller->crossfade().sameAlbum);
        prefs->crossfade->setChecked(false);
        QCOMPARE(rig.engine.crossfade.auto_ms, 0);
    }

    void extraStereoSliderSitsWithTheEqualizer() {
        Rig rig;
        EqualizerWindow* eq = rig.window->showEqualizer();
        EqualizerPanel* panel = eq->panel;
        QCOMPARE(panel->stereo->value(), 100);
        QCOMPARE(panel->stereoValue->text(), QStringLiteral("Off"));
        panel->stereo->setValue(150);
        QCOMPARE(rig.engine.stereoWidth, 1.5);
        QCOMPARE(rig.config.equalizer.stereoWidth, 1.5);
        QCOMPARE(panel->stereoValue->text(), QStringLiteral("150 %"));
        panel->stereo->setValue(0);
        QCOMPARE(panel->stereoValue->text(), QStringLiteral("Mono"));
        QCOMPARE(rig.engine.stereoWidth, 0.0);
        // Isti klizač u Preferences → Equalizer prati promenu.
        PreferencesDialog* prefs = rig.window->showPreferences(QStringLiteral("equalizer"));
        QCOMPARE(prefs->equalizer->stereo->value(), 0);
        // ExtraStereo ne zavisi od uključenja ekvilajzera.
        QVERIFY(!rig.config.equalizer.enabled);
    }

    void waveformSeekBarShowsTheTrack() {
        Rig rig;
        const QString wav = writeWav(rig.tmp.filePath(QStringLiteral("song.wav")), 1.5);
        rig.play(wav, 1500);
        QCOMPARE(rig.slider()->look(), SeekSlider::Look::Classic);
        QVERIFY(!rig.slider()->waveform());   // klasičan izgled ne analizira fajl
        QVERIFY(rig.waveforms->waitForIdle());
        QVERIFY(!rig.slider()->waveform());

        PreferencesDialog* prefs = rig.window->showPreferences(QStringLiteral("appearance"));
        QVERIFY(!prefs->waveformStyle->isEnabled());
        prefs->seekBar->setCurrentIndex(prefs->seekBar->findData(QStringLiteral("waveform")));
        emit prefs->seekBar->activated(prefs->seekBar->currentIndex());
        QCOMPARE(rig.config.appearance.seekBar, QStringLiteral("waveform"));
        QVERIFY(prefs->waveformStyle->isEnabled());
        QCOMPARE(rig.slider()->look(), SeekSlider::Look::Waveform);
        QCOMPARE(rig.slider()->sizeHint().height(), 40);
        QVERIFY(rig.waveforms->waitForIdle());
        QVERIFY(waitUntil([&] { return rig.slider()->waveform().has_value() && rig.slider()->waveform()->progress >= 1.0; }));
        QCOMPARE(rig.slider()->waveform()->uri, wav);

        // Klik po talasu premotava linearno po širini.
        const int x = rig.slider()->width() / 2;
        QVERIFY(std::abs(rig.slider()->valueAt(x) - 750) < 20);
        QTest::mouseClick(rig.slider(), Qt::LeftButton, {}, QPoint(x, rig.slider()->height() / 2));
        QVERIFY(std::abs(rig.engine.lastCall(QStringLiteral("seek"))->args.at(0).toLongLong() - 750) < 20);

        // Odsvirani deo je u boji isticanja teme (accent; levo od pozicije), ostatak nije.
        const QColor accent = rig.slider()->palette().color(QPalette::Link);
        for (const QString& style : {QStringLiteral("mirror"), QStringLiteral("line"), QStringLiteral("bars")}) {
            prefs->waveformStyle->setCurrentIndex(prefs->waveformStyle->findData(style));
            emit prefs->waveformStyle->activated(prefs->waveformStyle->currentIndex());
            QCOMPARE(rig.slider()->shape(), SeekSlider::shapeFromName(style));
            const QImage image = rig.slider()->grab().toImage();
            const int w = image.width();
            const QImage left = image.copy(4, 0, w / 2 - 12, image.height());
            const QImage right = image.copy(w / 2 + 8, 0, w / 2 - 12, image.height());
            QVERIFY2(pixelsLike(left, accent) > 30, qPrintable(style));
            QVERIFY2(pixelsLike(right, accent) < pixelsLike(left, accent) / 4, qPrintable(style));
        }

        // Nazad na klasičan: talas ostaje u memoriji, a klizač crta temu.
        prefs->seekBar->setCurrentIndex(prefs->seekBar->findData(QStringLiteral("classic")));
        emit prefs->seekBar->activated(prefs->seekBar->currentIndex());
        QCOMPARE(rig.slider()->look(), SeekSlider::Look::Classic);
    }

    void radioPulsesWithTheMusic() {
        AppConfig config;
        config.appearance.seekBar = QStringLiteral("waveform");
        Rig rig(config);
        rig.play(QStringLiteral("http://radio.example.com/live"), -1);
        QVERIFY(rig.slider()->live());
        QVERIFY(!rig.slider()->isEnabled());   // radio se ne premotava
        QVERIFY(rig.slider()->pulsing());
        rig.engine.level = OutputLevel{0.8f, 0.6f};
        rig.controller->expireLevelWindow();
        rig.slider()->pulseStep();
        QVERIFY(rig.slider()->level() > 0.4);
        QCOMPARE(rig.slider()->history().size(), 1);
        for (int i = 0; i < SeekSlider::kHistory + 20; ++i) {
            rig.controller->expireLevelWindow();
            rig.slider()->pulseStep();
        }
        QCOMPARE(rig.slider()->history().size(), SeekSlider::kHistory);   // samo poslednjih nekoliko sekundi
        QVERIFY(rig.slider()->level() < 0.1);   // tišina: nivo polako pada
        const QImage image = rig.slider()->grab().toImage();
        QVERIFY(!image.isNull());

        rig.engine.setState(PlaybackState::Paused);
        rig.controller->poll();
        QVERIFY(!rig.slider()->pulsing());   // pauza: nema animacije
        rig.engine.setState(PlaybackState::Playing);
        rig.controller->poll();
        QVERIFY(rig.slider()->pulsing());
        rig.window->hide();
        QVERIFY(!rig.slider()->pulsing());   // skriven prozor ne troši procesor
    }

    void filesPulseOnlyWhenAsked() {
        AppConfig config;
        config.appearance.seekBar = QStringLiteral("waveform");
        Rig rig(config);
        const QString wav = writeWav(rig.tmp.filePath(QStringLiteral("a.wav")), 1.0);
        rig.play(wav, 1000);
        QVERIFY(!rig.slider()->live());
        QVERIFY(!rig.slider()->pulsing());
        PreferencesDialog* prefs = rig.window->showPreferences(QStringLiteral("appearance"));
        prefs->seekBarPulse->setChecked(true);
        QVERIFY(rig.config.appearance.seekBarPulse);
        QVERIFY(rig.slider()->pulsing());
        QVERIFY(rig.waveforms->waitForIdle());
        QVERIFY(waitUntil([&] { return rig.slider()->waveform().has_value(); }));
        rig.engine.level = OutputLevel{1.0f, 1.0f};
        rig.controller->expireLevelWindow();
        rig.slider()->pulseStep();
        QVERIFY(rig.slider()->history().isEmpty());   // fajl: talas pesme, bez istorije nivoa
        QVERIFY(!rig.slider()->grab().toImage().isNull());
        prefs->seekBarPulse->setChecked(false);
        QVERIFY(!rig.slider()->pulsing());
    }

    void newTrackDropsTheOldWaveform() {
        AppConfig config;
        config.appearance.seekBar = QStringLiteral("waveform");
        Rig rig(config);
        const QString a = writeWav(rig.tmp.filePath(QStringLiteral("a.wav")), 1.0);
        const QString b = writeWav(rig.tmp.filePath(QStringLiteral("b.wav")), 2.0);
        rig.play(a, 1000);
        QVERIFY(rig.waveforms->waitForIdle());
        QVERIFY(waitUntil([&] { return rig.slider()->waveform().has_value(); }));
        rig.play(b, 2000);
        QVERIFY(!rig.slider()->waveform() || rig.slider()->waveform()->uri == b);
        QVERIFY(rig.waveforms->waitForIdle());
        QVERIFY(waitUntil([&] { return rig.slider()->waveform() && rig.slider()->waveform()->uri == b; }));
        QCOMPARE(rig.slider()->waveform()->durationMs, 2000);
        rig.engine.finishTrack(*rig.controller->currentRequestId());
        rig.controller->poll();
        QVERIFY(!rig.slider()->waveform());   // zaustavljeno: prazan progress bar
    }

    // Snimci progress bara za ručnu proveru izgleda (AW_SCREENSHOT_DIR=/putanja).
    void screenshots() {
        const QString dir = qEnvironmentVariable("AW_SCREENSHOT_DIR");
        if (dir.isEmpty()) QSKIP("AW_SCREENSHOT_DIR not set");
        QTemporaryDir tmp;
        // Pesma sa tihim uvodom, glasnim refrenom i utišavanjem na kraju.
        const QString song = tmp.filePath(QStringLiteral("song.wav"));
        {
            const int rate = 22050;
            const double seconds = 60.0;
            const quint32 frames = static_cast<quint32>(seconds * rate);
            QByteArray bytes;
            QDataStream st(&bytes, QIODevice::WriteOnly);
            st.setByteOrder(QDataStream::LittleEndian);
            st.writeRawData("RIFF", 4);
            st << quint32(36 + frames * 4);
            st.writeRawData("WAVEfmt ", 8);
            st << quint32(16) << quint16(1) << quint16(2) << quint32(rate) << quint32(rate * 4) << quint16(4) << quint16(16);
            st.writeRawData("data", 4);
            st << quint32(frames * 4);
            quint32 seed = 12345;
            for (quint32 i = 0; i < frames; ++i) {
                const double t = static_cast<double>(i) / rate;
                double env = t < 8 ? 0.15 + t / 8 * 0.35 : t < 20 ? 0.5 : t < 34 ? 0.9 : t < 40 ? 0.45 : t < 52 ? 0.95 : 0.95 * (60 - t) / 8;
                const double beat = 0.55 + 0.45 * std::pow(std::max(0.0, std::cos(t * M_PI * 2.0)), 6.0);
                seed = seed * 1664525u + 1013904223u;
                const double noise = (static_cast<double>(seed >> 8) / 16777216.0 - 0.5) * 0.6;
                const double v = env * beat * (0.6 * std::sin(2 * M_PI * 110 * t) + noise);
                const auto sample = static_cast<qint16>(std::clamp(v, -1.0, 1.0) * 30000);
                st << sample << sample;
            }
            touch(song, bytes);
        }
        for (const char* themeId : {"midnight", "arctic-light", "dracula"}) {
            ThemeManager themes(tmp.filePath(QStringLiteral("assets")), tmp.filePath(QStringLiteral("themes")));
            themes.apply(QString::fromLatin1(themeId));
            for (const char* style : {"mirror", "line", "bars"}) {
                AppConfig config;
                config.appearance.seekBar = QStringLiteral("waveform");
                config.appearance.waveformStyle = QString::fromLatin1(style);
                config.appearance.seekBarPulse = true;
                Rig rig(config, &themes);
                rig.play(song, 60'000);
                QVERIFY(rig.waveforms->waitForIdle(60000));
                QVERIFY(waitUntil([&] { return rig.slider()->waveform() && rig.slider()->waveform()->progress >= 1.0; }));
                rig.engine.position = 23'000;
                rig.controller->expirePositionThrottle();
                rig.controller->poll();
                rig.engine.level = OutputLevel{0.9f, 0.9f};
                rig.controller->expireLevelWindow();
                rig.slider()->pulseStep();
                rig.engine.level = OutputLevel{0.9f, 0.9f};
                rig.controller->expireLevelWindow();
                rig.slider()->pulseStep();
                QTest::qWait(30);
                QVERIFY(rig.window->playerBar->grab().save(
                    QStringLiteral("%1/seekbar-%2-%3.png").arg(dir, QString::fromLatin1(themeId), QString::fromLatin1(style))));
            }
            AppConfig radio;
            radio.appearance.seekBar = QStringLiteral("waveform");
            Rig rig(radio, &themes);
            rig.play(QStringLiteral("http://radio.example.com/live"), -1);
            for (int i = 0; i < SeekSlider::kHistory; ++i) {
                const double t = i * 0.033;
                rig.engine.level = OutputLevel{static_cast<float>(0.35 + 0.5 * std::pow(std::abs(std::sin(t * 3.1)), 4.0) +
                                                                  0.1 * std::sin(t * 17.0)),
                                               0.0f};
                rig.controller->expireLevelWindow();
                rig.slider()->pulseStep();
            }
            QVERIFY(rig.window->playerBar->grab().save(
                QStringLiteral("%1/seekbar-%2-radio.png").arg(dir, QString::fromLatin1(themeId))));
        }
    }
};

QTEST_MAIN(TestAudioUi)

#include "test_audio_ui.moc"
