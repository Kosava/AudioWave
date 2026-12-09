// cpp/tests/gui/test_gamepad.cpp
// Gamepad Control: prepoznavanje kontrolera u /proc/bus/input/devices, čitanje evdev događaja,
// palice/okidači/d-pad sa ponavljanjem, i ceo plugin u prozoru sa lažnim uređajem (FIFO umesto
// /dev/input/eventN, isti binarni format kao jezgro). Prevod tests/test_gamepad.py.
#include <cerrno>

#include <fcntl.h>
#include <linux/input.h>
#include <sys/stat.h>
#include <unistd.h>

#include <QComboBox>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPushButton>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include "gamepad/gamepad_plugin.h"
#include "gui_support.h"
#include "main_window.h"
#include "plugins/plugin_manager.h"
#include "test_support.h"

using namespace aw;
using namespace aw::builtin;
using namespace aw::test;

namespace {

constexpr int kWord = static_cast<int>(sizeof(long) * 8);

QString keyWords(std::initializer_list<int> codes) {
    QMap<int, quint64> words;
    for (int code : codes) words[code / kWord] |= quint64{1} << (code % kWord);
    const int top = words.lastKey();
    QStringList out;
    for (int i = top; i >= 0; --i) out.append(QString::number(words.value(i, 0), 16));
    return out.join(u' ');
}

// Isečak pravog /proc/bus/input/devices: tastatura, miš, Xbox kontroler (xpadneo) i DualSense sa
// posebnim uređajem za senzore pokreta (on nije gamepad).
QString procDevices(const QString& eventXbox = QStringLiteral("event7"), const QString& extra = {}) {
    return QStringLiteral("I: Bus=0011 Vendor=0001 Product=0001 Version=ab41\n"
                          "N: Name=\"AT Translated Set 2 keyboard\"\n"
                          "H: Handlers=sysrq kbd leds event2\n"
                          "B: KEY=%1\n\n"
                          "I: Bus=0003 Vendor=046d Product=c52b Version=0111\n"
                          "N: Name=\"Logitech USB Receiver Mouse\"\n"
                          "H: Handlers=mouse0 event3\n"
                          "B: KEY=%2\n\n"
                          "I: Bus=0005 Vendor=045e Product=0b13 Version=0509\n"
                          "N: Name=\"Xbox Wireless Controller\"\n"
                          "H: Handlers=%3 js0\n"
                          "B: KEY=%4\n\n"
                          "I: Bus=0005 Vendor=054c Product=0ce6 Version=8100\n"
                          "N: Name=\"DualSense Wireless Controller Motion Sensors\"\n"
                          "H: Handlers=event9\n"
                          "B: KEY=0\n\n"
                          "I: Bus=0005 Vendor=054c Product=0ce6 Version=8100\n"
                          "N: Name=\"DualSense Wireless Controller\"\n"
                          "H: Handlers=event8\n"
                          "B: KEY=%5\n%6")
        .arg(keyWords({1, 2, 30, 57}), keyWords({0x110, 0x111}), eventXbox,
             keyWords({0x130, 0x131, 0x133, 0x134, 0x136, 0x137, 0x13a, 0x13b, 0x13c}), keyWords({0x130, 0x131, 0x133}), extra);
}

// FIFO na mestu /dev/input/eventN; test piše događaje kao što bi jezgro.
struct FakePad {
    explicit FakePad(QString p) : path(std::move(p)) {
        if (!QFileInfo::exists(path)) ::mkfifo(QFile::encodeName(path).constData(), 0600);
    }
    ~FakePad() { unplug(); }
    void connect() { fd = ::open(QFile::encodeName(path).constData(), O_WRONLY | O_NONBLOCK); }
    void send(int type, int code, int value) {
        input_event events[2]{};
        events[0].type = static_cast<__u16>(type);
        events[0].code = static_cast<__u16>(code);
        events[0].value = value;
        events[1].type = EV_SYN;
        [[maybe_unused]] const ssize_t n = ::write(fd, events, sizeof(events));
    }
    void press(int code) {
        send(kEvKey, code, 1);
        send(kEvKey, code, 0);
    }
    void unplug() {
        if (fd >= 0) ::close(fd);
        fd = -1;
    }
    QString path;
    int fd = -1;
};

struct Rig {
    Rig() {
        QDir().mkpath(tmp.filePath(QStringLiteral("dev")));
        proc = touch(tmp.filePath(QStringLiteral("devices")), procDevices().toUtf8());
        pad = std::make_unique<FakePad>(tmp.filePath(QStringLiteral("dev/event7")));
        dualsense = std::make_unique<FakePad>(tmp.filePath(QStringLiteral("dev/event8")));   // priključen, ali se ne dira
        touch(tmp.filePath(QStringLiteral("plugin-settings/gamepad.json")),
              QJsonDocument(QJsonObject{{QStringLiteral("devices_file"), proc},
                                        {QStringLiteral("dev_dir"), tmp.filePath(QStringLiteral("dev"))},
                                        {QStringLiteral("only_when_active"), false}})
                  .toJson());
        controller = std::make_unique<PlaybackController>(&engine, nullptr, 20);
        player = std::make_unique<PlaylistPlayer>(controller.get());
        session = std::make_unique<SessionStore>(tmp.filePath(QStringLiteral("session")));
        manager = std::make_unique<PlaylistManager>(
            QList<PlaylistPtr>{Playlist::create(QStringLiteral("My Music")), Playlist::create(QStringLiteral("Radio"))});
        MainWindowServices services;
        services.player = player.get();
        services.icons = &icons;
        services.config = &config;
        services.session = session.get();
        services.manager = manager.get();
        services.bus = BusConnection(QStringLiteral("aw-no-bus"));
        window = std::make_unique<MainWindow>(services);
        plugins = std::make_unique<PluginManager>(
            PluginHost{window.get(), nullptr, tmp.filePath(QStringLiteral("plugin-data")), tmp.filePath(QStringLiteral("plugin-settings"))},
            &config.plugins, QString());
        window->attachPlugins(plugins.get());
        window->show();
        if (!QTest::qWaitForWindowExposed(window.get())) qWarning("window not exposed");
        TrackList tracks;
        for (int i = 0; i < 30; ++i) tracks.append(track(QStringLiteral("/music/%1.flac").arg(i), QStringLiteral("Song %1").arg(i)));
        window->playlist()->addTracks(tracks);
        plugins->start();
        pad->connect();
        dualsense->connect();
    }
    ~Rig() {
        pad->unplug();
        dualsense->unplug();
        plugins.reset();
        window.reset();
        controller->shutdown();
    }
    GamepadPlugin* plugin() const { return dynamic_cast<GamepadPlugin*>(plugins->instance(QStringLiteral("gamepad"))); }
    bool waitFor(const QString& action, int count = 1) {
        return waitUntil([&] { return plugin()->handled.count(action) >= count; }, 2000);
    }
    QStringList deviceNames() const {
        QStringList out;
        for (const InputDevice& d : plugin()->devices()) out.append(d.name);
        return out;
    }

    QTemporaryDir tmp;
    QString proc;
    std::unique_ptr<FakePad> pad;
    std::unique_ptr<FakePad> dualsense;
    FakeAudioEngine engine;
    std::unique_ptr<PlaybackController> controller;
    std::unique_ptr<PlaylistPlayer> player;
    AppConfig config;
    std::unique_ptr<SessionStore> session;
    std::unique_ptr<PlaylistManager> manager;
    IconProvider icons;
    std::unique_ptr<MainWindow> window;
    std::unique_ptr<PluginManager> plugins;
};

}  // namespace

class TestGamepad : public QObject {
    Q_OBJECT

private slots:
    void cleanup() { QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete); }

    void findsGamepads() {
        QTemporaryDir tmp;
        const QString proc = touch(tmp.filePath(QStringLiteral("devices")), procDevices().toUtf8());
        const QList<InputDevice> found = findGamepads(proc, tmp.filePath(QStringLiteral("dev")));
        QCOMPARE(found.size(), 2);
        QCOMPARE(found.at(0).name, QStringLiteral("Xbox Wireless Controller"));
        QCOMPARE(QFileInfo(found.at(0).path).fileName(), QStringLiteral("event7"));
        QCOMPARE(found.at(1).name, QStringLiteral("DualSense Wireless Controller"));
        QCOMPARE(QFileInfo(found.at(1).path).fileName(), QStringLiteral("event8"));
        QVERIFY(findGamepads(tmp.filePath(QStringLiteral("missing"))).isEmpty());
        QVERIFY(keyBits(keyWords({0x130})).count(0x130) == 1);
        QVERIFY(keyBits(QStringLiteral("zz 0")).empty());
        QCOMPARE(eviocgabs(0), 0x80184540UL);   // isto kao EVIOCGABS(ABS_X) iz <linux/input.h>
    }

    void axisNormalization() {
        const AxisRange stick{-32768, 32767, 4000};
        QCOMPARE(stick.normalize(0, true), 0.0);
        QCOMPARE(stick.normalize(3000, true), 0.0);   // mrtva zona
        QVERIFY(std::abs(stick.normalize(32767, true) - 1.0) < 1e-6);
        QCOMPARE(stick.normalize(-32768, true), -1.0);
        const AxisRange neo{0, 65535, 2000};   // xpadneo: bez znaka
        QCOMPARE(neo.normalize(32768, true), 0.0);
        QCOMPARE(neo.normalize(0, true), -1.0);
        const AxisRange trigger{0, 1023, 0};
        QVERIFY(std::abs(trigger.normalize(512, false) - 0.5) < 0.01);
        QCOMPARE(trigger.normalize(-5, false), 0.0);
        QCOMPARE((AxisRange{0, 0, 0}).normalize(5, true), 0.0);
    }

    void mapperDpadSticksTriggersAndRepeat() {
        GamepadMapper mapper;
        QList<std::pair<QString, bool>> events;
        QStringList released;
        connect(&mapper, &GamepadMapper::pressed, this, [&events](const QString& name, bool repeat) { events.append({name, repeat}); });
        connect(&mapper, &GamepadMapper::released, this, [&released](const QString& name) { released.append(name); });
        mapper.setRepeating({QStringLiteral("down")});

        mapper.handle(kEvKey, 0x131, 1);
        mapper.handle(kEvKey, 0x131, 2);   // autorepeat jezgra se ignoriše
        mapper.handle(kEvKey, 0x131, 0);
        QCOMPARE(events, (QList<std::pair<QString, bool>>{{QStringLiteral("b"), false}}));
        QCOMPARE(released, QStringList{QStringLiteral("b")});

        events.clear();
        mapper.handle(kEvAbs, kAbsHat0Y, 1);   // d-pad dole, zadržan → ponavlja
        QVERIFY(waitUntil([&] { return events.size() >= 3; }, 2000));
        QCOMPARE(events.at(0), std::make_pair(QStringLiteral("down"), false));
        QCOMPARE(events.at(1), std::make_pair(QStringLiteral("down"), true));
        QCOMPARE(events.at(2), std::make_pair(QStringLiteral("down"), true));
        mapper.handle(kEvAbs, kAbsY, 30000);   // i palica dole: i dalje jedan „down“
        mapper.handle(kEvAbs, kAbsHat0Y, 0);
        QVERIFY(mapper.held().contains(QStringLiteral("down")));
        mapper.handle(kEvAbs, kAbsY, 20000);   // 0.61 → još iznad praga za puštanje
        QVERIFY(mapper.held().contains(QStringLiteral("down")));
        mapper.handle(kEvAbs, kAbsY, 8000);   // 0.24 → pušteno
        QVERIFY(!mapper.held().contains(QStringLiteral("down")));
        const qsizetype count = events.size();
        QTest::qWait(250);
        QCOMPARE(events.size(), count);   // ponavljanje stalo

        events.clear();
        mapper.handle(kEvAbs, kAbsY, -32768);
        mapper.handle(kEvAbs, kAbsX, 32767);
        mapper.handle(kEvAbs, kAbsRz, 900);
        mapper.handle(kEvAbs, kAbsZ, 100);
        mapper.handle(kEvAbs, kAbsHat0X, -1);
        QStringList names;
        for (const auto& [name, _] : events) names.append(name);
        QCOMPARE(names, (QStringList{QStringLiteral("up"), QStringLiteral("right"), QStringLiteral("rt"), QStringLiteral("left")}));
        mapper.reset();
        QVERIFY(mapper.held().isEmpty());
        for (const char* name : {"up", "right", "rt", "left"}) QVERIFY(released.contains(QString::fromLatin1(name)));
    }

    void samePressFromTwoDevicesCountsOnce() {
        GamepadMapper mapper;
        QStringList events;
        connect(&mapper, &GamepadMapper::pressed, this, [&events](const QString& name, bool) { events.append(name); });
        const AxisRanges neo{{kAbsZ, AxisRange{0, 255, 0}}};   // drugi uređaj, drugi opseg okidača
        mapper.handle(kEvKey, 0x130, 1);   // pravi kontroler
        mapper.handle(kEvKey, 0x130, 1);   // virtuelni (Steam) — isti pritisak
        mapper.handle(kEvKey, 0x130, 0);
        mapper.handle(kEvKey, 0x130, 0);
        mapper.handle(kEvAbs, kAbsZ, 200, &neo);   // 200/255 → pritisnut
        mapper.handle(kEvAbs, kAbsZ, 200);         // 200/1023 → nije
        QCOMPARE(events, (QStringList{QStringLiteral("a"), QStringLiteral("lt")}));
    }

    // ---- plugin u prozoru ----------------------------------------------------------------------
    void controllerDrivesThePlayer() {
        Rig rig;
        QCOMPARE(rig.plugins->record(QStringLiteral("gamepad"))->status, PluginStatus::Active);
        GamepadPlugin* plugin = rig.plugin();
        QCOMPARE(rig.deviceNames(), (QStringList{QStringLiteral("Xbox Wireless Controller"), QStringLiteral("DualSense Wireless Controller")}));
        FakePad& pad = *rig.pad;

        pad.send(kEvAbs, kAbsHat0Y, 1);   // d-pad dole: kursor se pomera
        pad.send(kEvAbs, kAbsHat0Y, 0);
        QVERIFY(rig.waitFor(QStringLiteral("cursor_down")));
        QCOMPARE(rig.window->view()->currentIndex().row(), 0);
        pad.send(kEvAbs, kAbsHat0Y, 1);
        pad.send(kEvAbs, kAbsHat0Y, 0);
        QVERIFY(rig.waitFor(QStringLiteral("cursor_down"), 2));
        QCOMPARE(rig.window->view()->currentIndex().row(), 1);

        pad.press(0x130);   // A: pusti pesmu pod kursorom
        QVERIFY(rig.waitFor(QStringLiteral("play_selected")));
        auto open = rig.engine.lastCall(QStringLiteral("open"));
        QVERIFY(open && open->args.at(0).toString().endsWith(QStringLiteral("/music/1.flac")));
        rig.engine.startTrack(open->args.at(1).toULongLong(), open->args.at(0).toString(), 200'000);
        rig.controller->poll();

        pad.press(0x131);   // B: pauza
        QVERIFY(rig.waitFor(QStringLiteral("play_pause")));
        QVERIFY(rig.engine.lastCall(QStringLiteral("pause")));
        pad.press(0x137);   // RB: sledeća pesma
        QVERIFY(rig.waitFor(QStringLiteral("next")));
        open = rig.engine.lastCall(QStringLiteral("open"));
        QVERIFY(open->args.at(0).toString().endsWith(QStringLiteral("/music/2.flac")));
        rig.engine.startTrack(open->args.at(1).toULongLong(), QStringLiteral("/music/2.flac"), 200'000);
        rig.controller->poll();

        rig.engine.position = 10'000;
        QVERIFY(waitUntil([&] { return rig.controller->position() == 10'000; }, 2000));
        pad.send(kEvAbs, kAbsHat0X, 1);   // d-pad desno: +5 s
        pad.send(kEvAbs, kAbsHat0X, 0);
        QVERIFY(rig.waitFor(QStringLiteral("seek_forward")));
        QCOMPARE(rig.engine.lastCall(QStringLiteral("seek"))->args.at(0).toLongLong(), 15'000LL);

        rig.controller->setVolume(0.5);
        const double volume = rig.controller->volume();
        pad.send(kEvAbs, kAbsRz, 1023);   // RT zadržan: jačina raste više puta
        QVERIFY(waitUntil([&] { return plugin->handled.count(QStringLiteral("volume_up")) >= 3; }, 3000));
        pad.send(kEvAbs, kAbsRz, 0);
        QVERIFY(rig.controller->volume() >= volume + 3 * 0.03 - 1e-6);
        pad.send(kEvAbs, kAbsZ, 1023);   // LT: jednom tiše
        pad.send(kEvAbs, kAbsZ, 0);
        QVERIFY(rig.waitFor(QStringLiteral("volume_down")));

        pad.press(0x13a);   // View: mute
        QVERIFY(rig.waitFor(QStringLiteral("mute")));
        QVERIFY(rig.controller->muted());
        pad.press(0x13b);   // Menu: sledeća plejlista
        QVERIFY(rig.waitFor(QStringLiteral("next_playlist")));
        QCOMPARE(rig.manager->active()->name(), QStringLiteral("Radio"));
        pad.press(0x134);   // Y: nazad na pesmu koja svira
        QVERIFY(rig.waitFor(QStringLiteral("show_playing")));
        QCOMPARE(rig.manager->active()->name(), QStringLiteral("My Music"));
        pad.press(0x13d);
        QVERIFY(rig.waitFor(QStringLiteral("shuffle")));
        QVERIFY(rig.player->queue().shuffle());
        pad.press(0x13e);   // desna palica: Repeat off → playlist
        QVERIFY(rig.waitFor(QStringLiteral("repeat")));
        QCOMPARE(rig.player->queue().repeat(), RepeatMode::Playlist);
        pad.press(0x133);   // X: stop
        QVERIFY(rig.waitFor(QStringLiteral("stop")));
        QVERIFY(rig.engine.lastCall(QStringLiteral("stop")));
    }

    void mappingSettingsWindowFocusAndHotplug() {
        Rig rig;
        GamepadPlugin* plugin = rig.plugin();
        QWidget parent;
        QWidget* widget = plugin->createSettingsWidget(&parent);
        QComboBox* a = plugin->settingsCombos.value(QStringLiteral("a"));
        QCOMPARE(a->currentData().toString(), QStringLiteral("play_selected"));
        a->setCurrentIndex(a->findData(QStringLiteral("stop")));
        plugin::Settings& settings = rig.plugins->record(QStringLiteral("gamepad"))->context->settings();
        QCOMPARE(settings.value(QStringLiteral("mapping")).toObject(), (QJsonObject{{QStringLiteral("a"), QStringLiteral("stop")}}));   // samo izmene
        rig.pad->press(0x130);
        QVERIFY(rig.waitFor(QStringLiteral("stop")));
        a->setCurrentIndex(a->findData(QStringLiteral("none")));
        rig.pad->press(0x130);
        rig.pad->press(0x131);
        QVERIFY(rig.waitFor(QStringLiteral("play_pause")));
        QCOMPARE(plugin->handled.count(QStringLiteral("stop")), 1);

        // samo dok je prozor aktivan (podrazumevano)
        settings.setValue(QStringLiteral("only_when_active"), true);
        bool active = false;
        plugin->windowActive = [&active] { return active; };
        const QStringList before = plugin->handled;
        rig.pad->press(0x131);
        QTest::qWait(150);
        QCOMPARE(plugin->handled, before);
        active = true;
        rig.pad->press(0x131);
        QVERIFY(waitUntil([&] { return plugin->handled.size() == before.size() + 1; }, 2000));

        // izvučen kontroler, pa ponovo priključen
        rig.pad->unplug();
        QVERIFY(waitUntil([&] { return plugin->devices().size() == 1; }, 2000));
        QCOMPARE(plugin->devices().at(0).name, QStringLiteral("DualSense Wireless Controller"));
        QCOMPARE(plugin->statusText(), QStringLiteral("Connected: DualSense Wireless Controller"));
        auto* status = widget->findChild<QLabel*>(QStringLiteral("gamepadStatus"));
        QCOMPARE(status->text(), plugin->statusText());   // podešavanja prate stanje
        touch(rig.proc, procDevices(QStringLiteral("event10")).toUtf8());
        FakePad pad2(rig.tmp.filePath(QStringLiteral("dev/event10")));
        plugin->rescan();
        pad2.connect();
        QStringList paths;
        for (const InputDevice& d : plugin->devices()) paths.append(QFileInfo(d.path).fileName());
        QCOMPARE(paths, (QStringList{QStringLiteral("event8"), QStringLiteral("event10")}));
        pad2.press(0x131);
        QVERIFY(waitUntil([&] { return plugin->handled.size() == before.size() + 2; }, 2000));
        pad2.unplug();

        // reset rasporeda
        QPushButton* reset = nullptr;
        for (QPushButton* b : widget->findChildren<QPushButton*>()) {
            if (b->text() == u"Reset to Defaults") reset = b;
        }
        reset->click();
        QCOMPARE(settings.value(QStringLiteral("mapping")).toObject(), QJsonObject());
        QCOMPARE(a->currentData().toString(), QStringLiteral("play_selected"));
    }

    void permissionProblemIsExplained() {
        Rig rig;
        GamepadPlugin* plugin = rig.plugin();
        plugin->openDevice = [](const QString& path) {
            if (path.endsWith(QStringLiteral("event11"))) {
                errno = EACCES;
                return -1;
            }
            return openInputDevice(path);
        };
        touch(rig.proc, procDevices(QStringLiteral("event7"),
                                    QStringLiteral("\nI: Bus=0003\nN: Name=\"8BitDo Pro 2\"\nH: Handlers=event11 js1\n"))
                            .toUtf8());
        FakePad blocked(rig.tmp.filePath(QStringLiteral("dev/event11")));
        plugin->rescan();
        bool explained = false;
        for (const QString& text : plugin->problems()) explained = explained || (text.contains(QStringLiteral("input")) && text.contains(QStringLiteral("event11")));
        QVERIFY(explained);
        const QString status = plugin->statusText();
        QVERIFY(status.contains(QStringLiteral("Connected: Xbox Wireless Controller")) && status.contains(QStringLiteral("No permission")));
        rig.plugins->setEnabled(QStringLiteral("gamepad"), false);
        QCOMPARE(rig.plugins->record(QStringLiteral("gamepad"))->status, PluginStatus::Disabled);
    }
};

QTEST_MAIN(TestGamepad)
#include "test_gamepad.moc"
