// cpp/tests/gui/test_mini_player.cpp
// Mini Player (ugrađeni plugin): otvaranje i povratak na veliki prozor, prikaz pesme, dugmad,
// točkić, talas i puls, podešavanja, ponovno otvaranje pri pokretanju i boje teme.
#include <QApplication>
#include <QComboBox>
#include <QCheckBox>
#include <QJsonDocument>
#include <QMenuBar>
#include <QPlainTextEdit>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QWheelEvent>

#include "gui_support.h"
#include "main_window.h"
#include "mini-player/mini_player.h"
#include "player/track_text.h"
#include "plugins/plugin_manager.h"
#include "test_support.h"
#include "themes/theme_manager.h"

using namespace aw;
using namespace aw::test;
using builtin::MiniPlayerPlugin;
using builtin::MiniPlayerWindow;

namespace {

QList<BuiltinPlugin> miniOnly() {
    QList<BuiltinPlugin> out;
    for (const BuiltinPlugin& p : builtinPlugins()) {
        if (p.directory.endsWith(QStringLiteral("/mini-player"))) out.append(p);
    }
    return out;
}

struct Rig {
    explicit Rig(AppConfig start = {}, bool withThemes = false) {
        config = std::move(start);
        if (withThemes) {
            themes = std::make_unique<ThemeManager>(tmp.filePath(QStringLiteral("assets")), tmp.filePath(QStringLiteral("themes")));
            themes->apply(QStringLiteral("midnight"));
        }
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
        services.themes = themes.get();
        services.bus = BusConnection(QStringLiteral("aw-no-bus"));
        window = std::make_unique<MainWindow>(services);
        startPlugins();
        window->resize(900, 500);
        window->show();
        if (!QTest::qWaitForWindowExposed(window.get())) qWarning("window not exposed");
    }
    ~Rig() {
        plugins.reset();
        window.reset();
        controller->shutdown();
    }
    void startPlugins() {
        isolatePluginsFromHost(tmp.filePath(QStringLiteral("plugin-settings")));
        plugins = std::make_unique<PluginManager>(
            PluginHost{window.get(), themes.get(), tmp.filePath(QStringLiteral("plugin-data")),
                       tmp.filePath(QStringLiteral("plugin-settings"))},
            &config.plugins, QString(), miniOnly());
        window->attachPlugins(plugins.get());
        plugins->start();
    }
    MiniPlayerPlugin* plugin() const { return dynamic_cast<MiniPlayerPlugin*>(plugins->instance(QStringLiteral("mini-player"))); }
    MiniPlayerWindow* mini() const { return plugin()->window(); }
    QString settingsFile() const { return tmp.filePath(QStringLiteral("plugin-settings/mini-player.json")); }
    QJsonObject savedSettings() const { return QJsonDocument::fromJson(readText(settingsFile()).toUtf8()).object(); }
    void play(const QString& uri, qint64 duration, const QString& title = {}, const QString& artist = {}) {
        const quint64 id = controller->playUri(uri);
        engine.startTrack(id, uri, duration, duration > 0, title, artist);
        controller->poll();
    }
    void openMini() {
        plugin()->action()->trigger();
        QVERIFY(QTest::qWaitForWindowExposed(mini()));
    }

    QTemporaryDir tmp;
    FakeAudioEngine engine;
    std::unique_ptr<ThemeManager> themes;
    std::unique_ptr<PlaybackController> controller;
    std::unique_ptr<PlaylistPlayer> player;
    AppConfig config;
    std::unique_ptr<SessionStore> session;
    std::unique_ptr<PlaylistManager> manager;
    std::unique_ptr<WaveformService> waveforms;
    IconProvider icons;
    std::unique_ptr<MainWindow> window;
    std::unique_ptr<PluginManager> plugins;
};

QAction* viewMenuAction(MainWindow* window, const QString& text) {
    for (QAction* top : window->menuBar()->actions()) {
        if (top->text() != u"&View" || !top->menu()) continue;
        for (QAction* a : top->menu()->actions()) {
            if (a->text() == text) return a;
        }
    }
    return nullptr;
}

}  // namespace

class TestMiniPlayer : public QObject {
    Q_OBJECT

private slots:
    void actionIsInViewAndPluginsMenus() {
        Rig rig;
        QVERIFY(rig.plugins->record(QStringLiteral("mini-player"))->active());   // uključen podrazumevano
        QAction* action = rig.plugin()->action();
        QVERIFY(action != nullptr);
        QCOMPARE(action->shortcut().toString(), QStringLiteral("Ctrl+M"));
        QVERIFY(action->isCheckable());
        QCOMPARE(viewMenuAction(rig.window.get(), QStringLiteral("Mini Player")), action);
        QVERIFY(rig.window->pluginsMenu->actions().contains(action));
    }

    void openingHidesTheMainWindowAndDoubleClickBringsItBack() {
        Rig rig;
        QVERIFY(!rig.plugin()->isOpen());
        rig.openMini();
        QVERIFY(rig.plugin()->isOpen());
        QVERIFY(!rig.window->isVisible());
        QVERIFY(rig.plugin()->action()->isChecked());
        QCOMPARE(rig.mini()->windowTitle(), QStringLiteral("AudioWave Mini"));   // ime iz pravila za labwc
        QVERIFY(rig.mini()->windowFlags().testFlag(Qt::FramelessWindowHint));
        QCOMPARE(rig.mini()->size(), QSize(builtin::kMiniWidth + 2 * builtin::kMiniShadow,
                                           builtin::kMiniHeight + 2 * builtin::kMiniShadow));
        QCOMPARE(rig.savedSettings().value(QStringLiteral("open")).toBool(), true);

        QTest::mouseDClick(rig.mini(), Qt::LeftButton, {}, QPoint(60, 60));
        QVERIFY(!rig.plugin()->isOpen());
        QVERIFY(rig.window->isVisible());
        QVERIFY(!rig.plugin()->action()->isChecked());
        QCOMPARE(rig.savedSettings().value(QStringLiteral("open")).toBool(), false);

        // Bez sakrivanja velikog prozora (podešavanje).
        rig.plugins->record(QStringLiteral("mini-player"))->context->settings().setValue(QStringLiteral("hide_main"), false);
        rig.openMini();
        QVERIFY(rig.window->isVisible());
        QTest::keyClick(rig.mini(), Qt::Key_Escape);   // Esc = nazad
        QVERIFY(!rig.plugin()->isOpen());
    }

    void showsTheTrackAndTheButtonsControlPlayback() {
        Rig rig;
        rig.openMini();
        MiniPlayerWindow* mini = rig.mini();
        QCOMPARE(mini->title->text(), kEmptyTitle);
        QVERIFY(mini->controlsShown());   // ništa ne svira: dugmad se vide
        rig.play(QStringLiteral("/music/song.flac"), 180'000, QStringLiteral("Song"), QStringLiteral("Band"));
        QCOMPARE(mini->title->text(), displayTitle(*rig.controller->track()));
        QVERIFY(mini->subtitle->toolTip().contains(QStringLiteral("Band")));
        QCOMPARE(mini->time->text(), QStringLiteral("0:00 / 3:00"));
        QVERIFY(mini->play->playing());
        rig.engine.position = 65'000;
        rig.controller->expirePositionThrottle();
        rig.controller->poll();
        QCOMPARE(mini->time->text(), QStringLiteral("1:05 / 3:00"));

        mini->showControls(true);
        QTest::mouseClick(mini->play, Qt::LeftButton);
        QCOMPARE(rig.engine.count(QStringLiteral("pause")), 1);
        rig.engine.setState(PlaybackState::Paused);
        rig.controller->poll();
        QVERIFY(!mini->play->playing());
        QCOMPARE(mini->previous->isEnabled(), rig.window->transport.previous->isEnabled());
        QCOMPARE(mini->next->isEnabled(), rig.window->transport.next->isEnabled());

        // Klik po talasu premotava.
        const int x = mini->seek->width() / 2;
        QTest::mouseClick(mini->seek, Qt::LeftButton, {}, QPoint(x, mini->seek->height() / 2));
        QVERIFY(std::abs(rig.engine.lastCall(QStringLiteral("seek"))->args.at(0).toLongLong() - 90'000) < 2'000);

        rig.engine.finishTrack(*rig.controller->currentRequestId());
        rig.controller->poll();
        QCOMPARE(mini->title->text(), kEmptyTitle);
        QVERIFY(mini->time->text().isEmpty());
    }

    void buttonsHideAtRestAndComeBackOnHover() {
        Rig rig;
        rig.openMini();
        MiniPlayerWindow* mini = rig.mini();
        rig.play(QStringLiteral("/music/song.flac"), 180'000, QStringLiteral("Song"));
        QEvent leave(QEvent::Leave);
        QApplication::sendEvent(mini, &leave);
        QVERIFY(waitUntil([&] { return !mini->controlsShown(); }, 2000));   // talas preko cele širine
        const int restWidth = mini->seek->width();
        QEnterEvent enter(QPointF(50, 50), QPointF(50, 50), mini->mapToGlobal(QPointF(50, 50)));
        QApplication::sendEvent(mini, &enter);
        QVERIFY(mini->controlsShown());
        QApplication::processEvents();
        mini->layout()->activate();
        QVERIFY(mini->seek->width() < restWidth);
        // Pauza: dugmad se i dalje sakriju; zaustavljeno: ostaju.
        rig.engine.finishTrack(*rig.controller->currentRequestId());
        rig.controller->poll();
        QApplication::sendEvent(mini, &leave);
        QTest::qWait(builtin::kMiniHideDelayMs + 150);
        QVERIFY(mini->controlsShown());
    }

    void wheelChangesTheVolume() {
        Rig rig;
        rig.config.playback.volumeStep = 10;
        rig.openMini();
        rig.controller->setVolume(0.5);
        const QPointF at(60, 60);
        QWheelEvent up(at, rig.mini()->mapToGlobal(at), {}, QPoint(0, 120), Qt::NoButton, {}, Qt::NoScrollPhase, false);
        QApplication::sendEvent(rig.mini(), &up);
        QCOMPARE(rig.controller->volume(), 0.6);
        QWheelEvent half(at, rig.mini()->mapToGlobal(at), {}, QPoint(0, -60), Qt::NoButton, {}, Qt::NoScrollPhase, false);
        QApplication::sendEvent(rig.mini(), &half);
        QCOMPARE(rig.controller->volume(), 0.6);   // pola zuba (touchpad) se sabira
        QApplication::sendEvent(rig.mini(), &half);
        QVERIFY(std::abs(rig.controller->volume() - 0.5) < 1e-9);
    }

    void waveformShowsEvenWithTheClassicSeekBar() {
        Rig rig;   // glavni progress bar je klasičan
        rig.openMini();
        const QString wav = writeWav(rig.tmp.filePath(QStringLiteral("a.wav")), 1.0);
        rig.play(wav, 1000, QStringLiteral("A"));
        QVERIFY(rig.waveforms->waitForIdle());
        QVERIFY(waitUntil([&] { return rig.mini()->seek->waveform() && rig.mini()->seek->waveform()->progress >= 1.0; }));
        QCOMPARE(rig.mini()->seek->look(), SeekSlider::Look::Waveform);
        QCOMPARE(rig.mini()->seek->shape(), SeekSlider::Shape::Bars);   // podrazumevano stubići
        // Isti talas (iz zajedničkog servisa) dobija i veliki prozor, pa je spreman ako se tamo uključi.
        QVERIFY(rig.window->playerBar->seekSlider->waveform().has_value());
    }

    void radioPulsesInTheMiniPlayer() {
        Rig rig;
        rig.openMini();
        rig.play(QStringLiteral("http://radio.example.com/live"), -1);
        QVERIFY(rig.mini()->seek->live());
        QVERIFY(rig.mini()->seek->pulsing());
        QCOMPARE(rig.mini()->time->text(), QStringLiteral("LIVE"));
        rig.engine.level = OutputLevel{0.7f, 0.7f};
        rig.controller->expireLevelWindow();
        rig.mini()->seek->pulseStep();
        QCOMPARE(rig.mini()->seek->history().size(), 1);
        rig.mini()->hide();
        QVERIFY(!rig.mini()->seek->pulsing());
    }

    void reopensAtStartupWhenLeftOpen() {
        Rig rig;
        rig.openMini();
        rig.plugins.reset();   // izlaz iz programa dok je mini plejer otvoren
        QCOMPARE(rig.savedSettings().value(QStringLiteral("open")).toBool(), true);
        rig.window->show();
        rig.startPlugins();
        QVERIFY(waitUntil([&] { return rig.plugin()->isOpen(); }));
        QVERIFY(!rig.window->isVisible());
        QVERIFY(rig.plugin()->action()->isChecked());
    }

    void settingsChangeShapeAndAlwaysOnTop() {
        Rig rig;
        rig.openMini();
        QVERIFY(rig.mini()->alwaysOnTop());
        std::unique_ptr<QWidget> widget(rig.plugin()->createSettingsWidget(nullptr));
        auto* shape = widget->findChild<QComboBox*>(QStringLiteral("shape"));
        shape->setCurrentIndex(shape->findData(QStringLiteral("line")));
        emit shape->activated(shape->currentIndex());
        QCOMPARE(rig.mini()->seek->shape(), SeekSlider::Shape::Line);
        QCOMPARE(rig.savedSettings().value(QStringLiteral("shape")).toString(), QStringLiteral("line"));
        auto* top = widget->findChild<QCheckBox*>(QStringLiteral("on_top"));
        top->setChecked(false);
        QVERIFY(!rig.mini()->alwaysOnTop());
        QVERIFY(!rig.mini()->windowFlags().testFlag(Qt::WindowStaysOnTopHint));
        QCOMPARE(rig.savedSettings().value(QStringLiteral("on_top")).toBool(), false);
        auto* rule = widget->findChild<QPlainTextEdit*>(QStringLiteral("labwcRule"));
        QCOMPARE(rule->toPlainText(), MiniPlayerPlugin::labwcRule());
        QVERIFY(MiniPlayerPlugin::labwcRule().contains(QStringLiteral("title=\"AudioWave Mini\"")));
        QVERIFY(MiniPlayerPlugin::labwcRule().contains(QStringLiteral("ToggleAlwaysOnTop")));
    }

    void longTitlesScroll() {
        builtin::MarqueeLabel label;
        label.resize(120, 20);
        label.show();
        label.setText(QStringLiteral("Short"));
        QVERIFY(!label.scrolling());
        label.setText(QStringLiteral("A very long title that certainly does not fit into the mini player"));
        QVERIFY(label.scrolling());
        QCOMPARE(label.offset(), 0);
        for (int i = 0; i < builtin::MarqueeLabel::kPauseMs / builtin::MarqueeLabel::kStepMs + 5; ++i) label.step();
        QVERIFY(label.offset() > 0);   // posle pauze tekst klizi
        label.hide();
        QVERIFY(!label.scrolling());
    }

    void colorsFollowTheTheme() {
        Rig rig({}, true);
        rig.openMini();
        QCOMPARE(rig.mini()->palette().color(QPalette::Link), rig.themes->color(QStringLiteral("accent")));
        rig.themes->apply(QStringLiteral("dracula"));
        QCOMPARE(rig.mini()->palette().color(QPalette::Link), rig.themes->color(QStringLiteral("accent")));
        QCOMPARE(rig.mini()->palette().color(QPalette::Window), rig.themes->color(QStringLiteral("surface")));
    }

    void disablingThePluginBringsBackTheMainWindow() {
        Rig rig;
        rig.openMini();
        QVERIFY(!rig.window->isVisible());
        QVERIFY(rig.plugins->setEnabled(QStringLiteral("mini-player"), false));
        QVERIFY(rig.window->isVisible());
        QVERIFY(viewMenuAction(rig.window.get(), QStringLiteral("Mini Player")) == nullptr);
    }

    // Snimci za ručnu proveru izgleda (AW_SCREENSHOT_DIR=/putanja).
    void screenshots() {
        const QString dir = qEnvironmentVariable("AW_SCREENSHOT_DIR");
        if (dir.isEmpty()) QSKIP("AW_SCREENSHOT_DIR not set");
        for (const char* theme : {"midnight", "arctic-light", "dracula"}) {
            Rig rig({}, true);
            rig.themes->apply(QString::fromLatin1(theme));
            rig.openMini();
            const QString wav = writeWav(rig.tmp.filePath(QStringLiteral("song.wav")), 30.0);
            rig.play(wav, 30'000, QStringLiteral("Naslov pesme koja je predugačka za mini plejer"), QStringLiteral("Izvođač"));
            QVERIFY(rig.waveforms->waitForIdle(60000));
            QVERIFY(waitUntil([&] { return rig.mini()->seek->waveform().has_value(); }));
            rig.engine.position = 11'000;
            rig.controller->expirePositionThrottle();
            rig.controller->poll();
            rig.mini()->showControls(true);
            QTest::qWait(50);
            QVERIFY(rig.mini()->grab().save(QStringLiteral("%1/mini-%2-hover.png").arg(dir, QString::fromLatin1(theme))));
            rig.mini()->showControls(false);
            rig.mini()->layout()->activate();
            QTest::qWait(50);
            QVERIFY(rig.mini()->grab().save(QStringLiteral("%1/mini-%2-rest.png").arg(dir, QString::fromLatin1(theme))));
        }
    }
};

QTEST_MAIN(TestMiniPlayer)

#include "test_mini_player.moc"
