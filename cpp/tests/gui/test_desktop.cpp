// cpp/tests/gui/test_desktop.cpp
// Tray ikona (Qt-ova i sopstvena StatusNotifierItem naspram lažnog panela na pravoj,
// privremenoj D-Bus magistrali), MPRIS naspram pravog `gdbus` klijenta, obaveštenja, ekvilajzer,
// Preferences i prečice. Prevod tests/test_sni_tray.py, test_tray.py, test_mpris.py,
// test_equalizer.py, test_preferences.py, test_shortcuts.py i testova obaveštenja iz test_plugins.py.
#include <algorithm>
#include <cmath>

#include <QApplication>
#include <QDBusArgument>
#include <QDBusMetaType>
#include <QHeaderView>
#include <QSignalSpy>
#include <QStyle>
#include <QSystemTrayIcon>
#include <QTemporaryDir>
#include <QTest>

#include "dbus_support.h"
#include "dialogs/preferences_dialog.h"
#include "dialogs/shortcuts_dialog.h"
#include "equalizer.h"
#include "gui_support.h"
#include "main_window.h"
#include "tray/sni_tray.h"
#include "desktop/desktop_plugins.h"
#include "dialogs/plugin_manager_dialog.h"
#include "integration/mpris.h"
#include "integration/notifications.h"
#include "plugins/plugin_manager.h"

using namespace aw;
using namespace aw::test;

namespace {

const QString kProps = QStringLiteral("org.freedesktop.DBus.Properties");

bool approx(double a, double b) { return std::abs(a - b) < 1e-6; }

// Prozor sa lažnim engine-om; `bus` = privremena magistrala (nullopt = bez D-Bus-a).
struct Rig {
    explicit Rig(std::optional<QDBusConnection> bus = std::nullopt, ThemeManager* themes = nullptr, int tracks = 0,
                 AppConfig startConfig = {}) {
        config = std::move(startConfig);
        tmp = std::make_unique<QTemporaryDir>();
        controller = std::make_unique<PlaybackController>(&engine, nullptr, 10'000);
        player = std::make_unique<PlaylistPlayer>(controller.get());
        session = std::make_unique<SessionStore>(tmp->filePath(QStringLiteral("s")));
        playlist = Playlist::create(QStringLiteral("P"));
        if (tracks == 0) {
            TrackPtr a = track(QStringLiteral("/music/a.flac"), QStringLiteral("Song A"));
            a->artist = QStringLiteral("Band");
            playlist->addTracks({a, track(QStringLiteral("http://radio.example.com/live"), QStringLiteral("Example FM"))});
        } else {
            TrackList list;
            for (int i = 0; i < tracks; ++i) {
                TrackPtr t = track(QStringLiteral("/music/%1.flac").arg(i, 2, 10, QChar(u'0')), QStringLiteral("Song %1").arg(i));
                t->artist = QStringLiteral("Band %1").arg(i);
                list.append(t);
            }
            playlist->addTracks(list);
        }
        manager = std::make_unique<PlaylistManager>(QList<PlaylistPtr>{playlist});
        MainWindowServices services;
        services.player = player.get();
        services.icons = &icons;
        services.config = &config;
        services.session = session.get();
        services.manager = manager.get();
        services.themes = themes;
        services.bus = bus.value_or(BusConnection(QStringLiteral("aw-no-bus")));
        window = std::make_unique<MainWindow>(services);
        isolatePluginsFromHost(tmp->filePath(QStringLiteral("plugin-settings")));
        plugins = std::make_unique<PluginManager>(
            PluginHost{window.get(), themes, tmp->filePath(QStringLiteral("plugin-data")),
                       tmp->filePath(QStringLiteral("plugin-settings"))},
            &config.plugins, tmp->filePath(QStringLiteral("plugins")));
        window->attachPlugins(plugins.get());
        plugins->start();
        window->resize(900, 500);
        window->show();
        if (!QTest::qWaitForWindowExposed(window.get())) qWarning("window not exposed");
    }
    ~Rig() {
        closeWindow();
        controller->shutdown();
    }
    void closeWindow() {
        plugins.reset();   // pluginovi pre prozora (kao u aplikaciji)
        window.reset();
    }
    builtin::MprisPlugin* mpris() const { return dynamic_cast<builtin::MprisPlugin*>(plugins->instance(QStringLiteral("mpris"))); }
    builtin::NotificationsPlugin* notifications() const {
        return dynamic_cast<builtin::NotificationsPlugin*>(plugins->instance(QStringLiteral("notifications")));
    }
    plugin::Settings& settingsOf(const QString& key) const { return plugins->record(key)->context->settings(); }

    // Lažni engine: „otvori“ poslednji traženi fajl i javi da svira.
    void started(qint64 duration = 200'000, const QString& title = {}, const QString& artist = {}) {
        const auto call = engine.lastCall(QStringLiteral("open"));
        engine.startTrack(call->args.at(1).toULongLong(), call->args.at(0).toString(), duration, true, title, artist);
        controller->poll();
    }
    void play(int index, const QString& title = {}, const QString& artist = {}) {
        player->playEntry(playlist, playlist->at(index).entryId);
        started(200'000, title, artist);
    }

    std::unique_ptr<QTemporaryDir> tmp;
    FakeAudioEngine engine;
    std::unique_ptr<PlaybackController> controller;
    std::unique_ptr<PlaylistPlayer> player;
    AppConfig config;
    std::unique_ptr<SessionStore> session;
    PlaylistPtr playlist;
    std::unique_ptr<PlaylistManager> manager;
    IconProvider icons;
    std::unique_ptr<MainWindow> window;
    std::unique_ptr<PluginManager> plugins;
};

// Panel: svaki poziv ide sa nove veze (kao kod Python testa), pa ikona svaki put pita ko je poslao točkić.
struct Panel {
    explicit Panel(PrivateBus& bus) : bus_(bus) {}
    QDBusMessage call(const QString& service, const QString& path, const QString& iface, const QString& member,
                      const QVariantList& args = {}) {
        return callAndWait(bus_.connect(), method(service, path, iface, member, args));
    }
    bool hasOwner(const QString& name) {
        const QDBusMessage reply = call(QStringLiteral("org.freedesktop.DBus"), QStringLiteral("/org/freedesktop/DBus"),
                                        QStringLiteral("org.freedesktop.DBus"), QStringLiteral("NameHasOwner"), {name});
        return reply.arguments().value(0).toBool();
    }
    PrivateBus& bus_;
};

QVariantMap itemProps(Panel& panel, SniTray* tray) {
    const QDBusMessage reply = panel.call(tray->service(), kSniItemPath, kProps, QStringLiteral("GetAll"), {kSniItemIface});
    return qdbus_cast<QVariantMap>(reply.arguments().value(0).value<QDBusArgument>());
}

SniToolTip toolTipOf(const QVariantMap& props) {
    return qdbus_cast<SniToolTip>(props.value(QStringLiteral("ToolTip")).value<QDBusArgument>());
}

}  // namespace

// Prijem signala LayoutUpdated (kao `panel.listen` u Python testu).
class LayoutListener : public QObject {
    Q_OBJECT
public:
    int count = 0;
public slots:
    void onLayout(uint, int) { ++count; }
};

class TestDesktop : public QObject {
    Q_OBJECT

    std::unique_ptr<PrivateBus> bus_;
    std::unique_ptr<FakeDesktop> desktop_;

    // Privremena magistrala sa lažnim panelom; vraća false (QSKIP) ako dbus-daemon ne postoji.
    bool startBus(bool watcher = true, bool hostRegistered = true) {
        bus_ = std::make_unique<PrivateBus>();
        if (!bus_->ok()) return false;
        desktop_ = std::make_unique<FakeDesktop>(bus_->address, hostRegistered, true, watcher);
        return true;
    }

    SniTray* sniTray(Rig& rig) {
        auto* tray = qobject_cast<SniTray*>(rig.window->tray);
        if (tray != nullptr) waitUntil([tray] { return tray->registered(); }, 3000);
        return tray;
    }

    void wheel(Panel& panel, SniTray* tray, int delta, const QString& orientation = QStringLiteral("vertical")) {
        const qsizetype before = tray->scrollEvents.size();
        panel.call(tray->service(), kSniItemPath, kSniItemIface, QStringLiteral("Scroll"), {delta, orientation});
        QVERIFY(waitUntil([&] { return tray->scrollEvents.size() > before; }, 2000));
    }

private slots:
    void initTestCase() {
        // Promenljive kojima korisnik podešava ikonu u traci ne smeju da utiču na testove
        // (i kad se test pokrene direktno, bez ctest-a).
        qunsetenv("AUDIOWAVE_TRAY");
        qunsetenv("AUDIOWAVE_TRAY_SCROLL");
    }

    void init() {
        registerTrayDBusTypes();
        qunsetenv("AUDIOWAVE_TRAY");
    }
    void cleanup() {
        desktop_.reset();
        bus_.reset();
        qApp->setStyleSheet({});
        qApp->setPalette(qApp->style()->standardPalette());
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    }

    // ---- StatusNotifierItem -----------------------------------------------------------------
    void helpers() {
        QCOMPARE(menuLabel(QStringLiteral("&Stop")), QStringLiteral("_Stop"));
        QCOMPARE(menuLabel(QStringLiteral("Rock && Roll")), QStringLiteral("Rock & Roll"));
        QCOMPARE(menuLabel(QStringLiteral("snake_case")), QStringLiteral("snake__case"));
        QCOMPARE(menuLabel(QStringLiteral("Pre&vious")), QStringLiteral("Pre_vious"));
        QPixmap pixmap(16, 16);
        pixmap.fill(QColor(255, 0, 0, 128));
        const SniPixmaps pixmaps = iconPixmaps(QIcon(pixmap));
        QVERIFY(!pixmaps.isEmpty());
        QCOMPARE(pixmaps.first().width, 16);
        QCOMPARE(pixmaps.first().height, 16);
        QCOMPARE(pixmaps.first().data.size(), 16 * 16 * 4);
        QCOMPARE(pixmaps.first().data.left(4), QByteArray::fromHex("80ff0000"));   // A, R, G, B (mrežni redosled)
    }

    void panelNames() {
        QCOMPARE(classifyHost({QStringLiteral("waybar")}), kHostGtk);
        QCOMPARE(classifyHost({QStringLiteral("plasmashell")}), kHostQt);
        QCOMPARE(classifyHost({QStringLiteral("cutefish-status")}), kHostQt);   // comm je skraćen na 15 znakova
        QCOMPARE(classifyHost({QStringLiteral("python3"), QStringLiteral("something")}), QString());
        QTemporaryDir tmp;
        touch(tmp.filePath(QStringLiteral("proc/42/comm")), "python3\n");
        touch(tmp.filePath(QStringLiteral("proc/42/cmdline")),
              QByteArray("/usr/bin/python3.13\0-u\0/usr/bin/nwg-panel.py\0--x\0", 46));
        QCOMPARE(processNames(42, tmp.filePath(QStringLiteral("proc"))),
                 (QStringList{QStringLiteral("python3"), QStringLiteral("python3.13"), QStringLiteral("nwg-panel")}));
        QCOMPARE(processNames(43, tmp.filePath(QStringLiteral("proc"))), QStringList());   // proces više ne postoji
    }

    void registersWithIconAndTooltip() {
        if (!startBus()) QSKIP("dbus-daemon is needed");
        Rig rig(bus_->connect());
        SniTray* tray = sniTray(rig);
        QVERIFY2(tray != nullptr, "StatusNotifierItem tray expected");
        QVERIFY(tray->registered());
        QCOMPARE(desktop_->items(), QStringList{tray->service()});
        QCOMPARE(tray->backend(), QStringLiteral("sni"));
        Panel panel(*bus_);
        QVariantMap props = itemProps(panel, tray);
        QCOMPARE(props.value(QStringLiteral("Id")).toString(), QStringLiteral("audiowave"));
        QCOMPARE(props.value(QStringLiteral("Status")).toString(), QStringLiteral("Active"));
        QCOMPARE(props.value(QStringLiteral("Menu")).value<QDBusObjectPath>().path(), QStringLiteral("/MenuBar"));
        QCOMPARE(props.value(QStringLiteral("ItemIsMenu")).toBool(), false);
        const SniPixmaps pixmaps = qdbus_cast<SniPixmaps>(props.value(QStringLiteral("IconPixmap")).value<QDBusArgument>());
        QVERIFY(pixmaps.size() >= 2);
        QCOMPARE(pixmaps.at(0).width, 16);
        QCOMPARE(pixmaps.at(1).width, 22);
        SniToolTip tip = toolTipOf(props);
        QCOMPARE(tip.title, QStringLiteral("AudioWave"));
        QCOMPARE(tip.body, QStringLiteral("Stopped"));

        rig.player->playEntry(rig.playlist, rig.playlist->at(0).entryId);
        rig.started(200'000, QStringLiteral("Song <A>"), QStringLiteral("Band & Co"));
        tip = toolTipOf(itemProps(panel, tray));
        QCOMPARE(tip.title, QStringLiteral("Song <A>"));
        QCOMPARE(tip.body, QStringLiteral("Band &amp; Co<br/>Playing"));   // telo je HTML
        const QDBusMessage xml = panel.call(tray->service(), kSniItemPath, QStringLiteral("org.freedesktop.DBus.Introspectable"),
                                            QStringLiteral("Introspect"));
        const QString text = xml.arguments().value(0).toString();
        QVERIFY2(text.contains(QStringLiteral("<method name=\"Scroll\">")), qUtf8Printable(text));
        QVERIFY(text.contains(QStringLiteral("name=\"com.canonical.dbusmenu\"")));
    }

    void clicksAndMouseWheel() {
        if (!startBus()) QSKIP("dbus-daemon is needed");
        Rig rig(bus_->connect());
        SniTray* tray = sniTray(rig);
        QVERIFY(tray != nullptr);
        tray->lookupProcessNames = [](qint64) { return QStringList{QStringLiteral("unknown-panel")}; };
        Panel panel(*bus_);
        MainWindow* window = rig.window.get();
        PlaybackController* c = rig.controller.get();
        panel.call(tray->service(), kSniItemPath, kSniItemIface, QStringLiteral("Activate"), {10, 10});
        QVERIFY(waitUntil([window] { return !window->isVisible(); }, 2000));
        panel.call(tray->service(), kSniItemPath, kSniItemIface, QStringLiteral("Activate"), {10, 10});
        QVERIFY(waitUntil([window] { return window->isVisible(); }, 2000));
        panel.call(tray->service(), kSniItemPath, kSniItemIface, QStringLiteral("SecondaryActivate"), {0, 0});
        QVERIFY(waitUntil([&] { return rig.engine.lastCall(QStringLiteral("open")).has_value(); }, 2000));

        c->setVolume(0.5);
        wheel(panel, tray, 120);                                  // jedan zub gore
        QVERIFY(approx(c->volume(), 0.55));
        wheel(panel, tray, -240, QStringLiteral("Vertical"));     // dva zuba dole (Plasma piše velikim)
        QVERIFY(approx(c->volume(), 0.45));
        wheel(panel, tray, 60);                                   // touchpad: pola koraka…
        QVERIFY(approx(c->volume(), 0.45));
        wheel(panel, tray, 60);                                   // … pa još pola
        QVERIFY(approx(c->volume(), 0.50));
        wheel(panel, tray, -1);                                   // ±1 po zubu = GTK panel: -1 je gore
        QVERIFY(approx(c->volume(), 0.55));
        wheel(panel, tray, 120, QStringLiteral("horizontal"));    // vodoravno se ne dira jačina
        QVERIFY(approx(c->volume(), 0.55));
        QVERIFY(toolTipOf(itemProps(panel, tray)).body.endsWith(QStringLiteral("Volume 55 %")));
        for (int i = 0; i < 12; ++i) wheel(panel, tray, 120);
        QVERIFY(approx(c->volume(), 1.0));                        // ne preko 100 %
        c->toggleMute();
        wheel(panel, tray, -120);
        QVERIFY(c->muted());                                      // stišavanje ne uključuje zvuk
        wheel(panel, tray, 120);
        QVERIFY(!c->muted());                                     // pojačavanje uključuje
    }

    void wheelDirectionFollowsThePanel() {
        if (!startBus()) QSKIP("dbus-daemon is needed");
        Rig rig(bus_->connect());
        SniTray* tray = sniTray(rig);
        QVERIFY(tray != nullptr);
        Panel panel(*bus_);
        PlaybackController* c = rig.controller.get();
        c->setVolume(0.5);
        tray->lookupProcessNames = [](qint64) { return QStringList{QStringLiteral("waybar")}; };
        wheel(panel, tray, 1);   // Waybar: zub dole
        QVERIFY(approx(c->volume(), 0.45));
        wheel(panel, tray, -1);  // zub gore
        QVERIFY(approx(c->volume(), 0.50));
        wheel(panel, tray, 3);   // brz touchpad: i dalje jedan korak
        QVERIFY(approx(c->volume(), 0.45));
        QVERIFY(tray->scrollHosts.values().contains(kHostGtk));

        tray->lookupProcessNames = [](qint64) { return QStringList{QStringLiteral("plasmashell")}; };
        wheel(panel, tray, 40, QStringLiteral("Vertical"));   // touchpad na Plasmi: trećina zuba
        QVERIFY(approx(c->volume(), 0.45));
        wheel(panel, tray, 40, QStringLiteral("Vertical"));
        wheel(panel, tray, 40, QStringLiteral("Vertical"));
        QVERIFY(approx(c->volume(), 0.50));                    // 3 × 40 = jedan zub gore
        QVERIFY(tray->scrollHosts.values().contains(kHostQt));

        tray->lookupProcessNames = [](qint64) { return QStringList{QStringLiteral("waybar")}; };
        tray->scrollMode = QStringLiteral("invert");           // AUDIOWAVE_TRAY_SCROLL=invert
        wheel(panel, tray, 1);                                 // Waybar, obrnuto: gore
        QVERIFY(approx(c->volume(), 0.55));
    }

    void menuOverDbusmenu() {
        if (!startBus()) QSKIP("dbus-daemon is needed");
        Rig rig(bus_->connect());
        SniTray* tray = sniTray(rig);
        QVERIFY(tray != nullptr);
        Panel panel(*bus_);
        const QDBusMessage layoutReply =
            panel.call(tray->service(), kSniMenuPath, kDBusMenuIface, QStringLiteral("GetLayout"), {0, -1, QStringList()});
        QCOMPARE(layoutReply.type(), QDBusMessage::ReplyMessage);
        const DBusMenuLayout root = qdbus_cast<DBusMenuLayout>(layoutReply.arguments().value(1).value<QDBusArgument>());
        QCOMPARE(root.id, 0);
        QCOMPARE(root.properties.value(QStringLiteral("children-display")).toString(), QStringLiteral("submenu"));
        QStringList labels;
        int stopAfterId = -1;
        for (const DBusMenuLayout& item : root.children) {
            const QString label = item.properties.contains(QStringLiteral("label"))
                                      ? item.properties.value(QStringLiteral("label")).toString()
                                      : item.properties.value(QStringLiteral("type")).toString();
            labels.append(label);
            if (label == u"Stop _After Current") {
                stopAfterId = item.id;
                QCOMPARE(item.properties.value(QStringLiteral("toggle-type")).toString(), QStringLiteral("checkmark"));
                QCOMPARE(item.properties.value(QStringLiteral("toggle-state")).toInt(), 0);
            }
        }
        QCOMPARE(labels.at(0), QStringLiteral("Nothing is playing"));
        QCOMPARE(root.children.at(0).properties.value(QStringLiteral("enabled")).toBool(), false);
        QCOMPARE(labels.at(1), QStringLiteral("separator"));
        QVERIFY(labels.contains(QStringLiteral("_Stop")) && labels.contains(QStringLiteral("Pre_vious")));
        QCOMPARE(labels.mid(labels.size() - 2), (QStringList{QStringLiteral("Hide Window"), QStringLiteral("Quit")}));
        QVERIFY(stopAfterId > 0);

        LayoutListener listener;
        QDBusConnection listen = bus_->connect();
        QVERIFY(listen.connect(QString(), kSniMenuPath, kDBusMenuIface, QStringLiteral("LayoutUpdated"), &listener,
                               SLOT(onLayout(uint, int))));
        panel.call(tray->service(), kSniMenuPath, kDBusMenuIface, QStringLiteral("Event"),
                   {stopAfterId, QStringLiteral("clicked"), QVariant::fromValue(QDBusVariant(0)), 0u});
        QVERIFY(waitUntil([&] { return rig.player->stopAfterCurrent(); }, 2000));
        QVERIFY(waitUntil([&] { return listener.count >= 1; }, 2000));   // stavka se promenila → panel osvežava meni

        const QDBusMessage group = panel.call(tray->service(), kSniMenuPath, kDBusMenuIface, QStringLiteral("GetGroupProperties"),
                                              {QVariant::fromValue(QList<int>{stopAfterId}), QStringList{QStringLiteral("toggle-state")}});
        const DBusMenuItems items = qdbus_cast<DBusMenuItems>(group.arguments().value(0).value<QDBusArgument>());
        QCOMPARE(items.size(), 1);
        QCOMPARE(items.at(0).id, stopAfterId);
        QCOMPARE(items.at(0).properties.keys(), QStringList{QStringLiteral("toggle-state")});
        QCOMPARE(items.at(0).properties.value(QStringLiteral("toggle-state")).toInt(), 1);
        const QDBusMessage version =
            panel.call(tray->service(), kSniMenuPath, kProps, QStringLiteral("Get"), {kDBusMenuIface, QStringLiteral("Version")});
        QCOMPARE(version.arguments().value(0).value<QDBusVariant>().variant().toUInt(), 3u);

        rig.window->hide();
        const QDBusMessage about = panel.call(tray->service(), kSniMenuPath, kDBusMenuIface, QStringLiteral("AboutToShow"), {0});
        QCOMPARE(about.arguments().value(0).toBool(), true);
        QCOMPARE(tray->toggleAction->text(), QStringLiteral("Show Window"));
        rig.window->show();

        QSignalSpy closed(rig.window.get(), &MainWindow::closed);
        const int quitId = root.children.last().id;
        panel.call(tray->service(), kSniMenuPath, kDBusMenuIface, QStringLiteral("Event"),
                   {quitId, QStringLiteral("clicked"), QVariant::fromValue(QDBusVariant(0)), 0u});
        QVERIFY(waitUntil([&] { return closed.count() == 1; }, 2000));
    }

    void hideShowAndPanelRestart() {
        if (!startBus()) QSKIP("dbus-daemon is needed");
        Rig rig(bus_->connect());
        SniTray* tray = sniTray(rig);
        QVERIFY(tray != nullptr);
        Panel panel(*bus_);
        const QString service = tray->service();
        rig.window->actTray->setChecked(false);
        QVERIFY(waitUntil([&] { return !panel.hasOwner(service); }, 3000));
        QVERIFY(!tray->isVisible());
        rig.window->actTray->setChecked(true);
        QVERIFY(waitUntil([&] { return desktop_->items().count(service) == 2; }, 3000));

        desktop_.reset();   // panel (watcher) se restartuje
        desktop_ = std::make_unique<FakeDesktop>(bus_->address);
        QVERIFY(waitUntil([&] { return desktop_->items() == QStringList{service}; }, 3000));
        QVERIFY(waitUntil([&] { return tray->registered(); }, 2000));

        rig.window->actCloseToTray->setChecked(true);
        rig.window->close();
        QVERIFY(!rig.window->isVisible());
        QVERIFY(waitUntil([&] { return desktop_->notes().size() == 1; }, 3000));   // „Still playing in the tray“
        QCOMPARE(desktop_->notes().at(0).summary, QStringLiteral("AudioWave"));
    }

    void fallsBackToQtIcon() {
        if (!startBus(false)) QSKIP("dbus-daemon is needed");
        {
            Rig rig(bus_->connect());   // nema watcher-a na magistrali
            QCOMPARE(rig.window->tray->backend(), QStringLiteral("qt"));
        }
        desktop_.reset();
        desktop_ = std::make_unique<FakeDesktop>(bus_->address, false);   // watcher bez panela koji crta ikone
        {
            Rig rig(bus_->connect());
            QCOMPARE(rig.window->tray->backend(), QStringLiteral("qt"));
        }
        desktop_->hostRegistered = true;
        qputenv("AUDIOWAVE_TRAY", "qt");
        {
            Rig rig(bus_->connect());
            QCOMPARE(rig.window->tray->backend(), QStringLiteral("qt"));
        }
        qunsetenv("AUDIOWAVE_TRAY");
        {
            Rig rig(bus_->connect());
            QCOMPARE(rig.window->tray->backend(), QStringLiteral("sni"));
        }
    }

    // ---- Qt-ova ikona (tests/test_tray.py) ---------------------------------------------------
    void trayFollowsPlayback() {
        Rig rig;
        auto* tray = qobject_cast<QtTrayIcon*>(rig.window->tray);
        QVERIFY(tray != nullptr);
        QCOMPARE(tray->nowPlaying->text(), QStringLiteral("Nothing is playing"));
        rig.play(0);
        QCOMPARE(tray->nowPlaying->text(), QStringLiteral("a — music"));   // bez tagova iz engine-a: ime fajla i folder
        rig.play(1);
        rig.engine.push(EventType::StreamTitle, rig.engine.lastCall(QStringLiteral("open"))->args.at(1).toULongLong(), 0,
                        QStringLiteral("Miles Davis - So What"));
        rig.controller->poll();
        QCOMPARE(tray->nowPlaying->text(), QStringLiteral("Miles Davis - So What — Example FM"));
        QCOMPARE(tray->systemTrayIcon()->toolTip(), QStringLiteral("Miles Davis - So What\nExample FM\nPlaying"));
        QStringList menu;
        for (QAction* a : tray->menu->actions()) {
            if (!a->isSeparator()) menu.append(a->text());
        }
        QCOMPARE(menu.mid(1), (QStringList{QStringLiteral("Pause"), QStringLiteral("&Stop"), QStringLiteral("Pre&vious"),
                                           QStringLiteral("&Next"), QStringLiteral("Stop &After Current"),
                                           QStringLiteral("Hide Window"), QStringLiteral("Quit")}));
    }

    void trayClicks() {
        Rig rig;
        auto* tray = qobject_cast<QtTrayIcon*>(rig.window->tray);
        tray->activate(QSystemTrayIcon::Trigger);
        QVERIFY(!rig.window->isVisible());
        tray->activate(QSystemTrayIcon::Trigger);
        QVERIFY(rig.window->isVisible());
        tray->activate(QSystemTrayIcon::MiddleClick);
        QCOMPARE(rig.engine.lastCall(QStringLiteral("open"))->args.at(0).toString(), QStringLiteral("/music/a.flac"));
    }

    void closeToTrayAndQuit() {
        Rig rig;
        MainWindow* window = rig.window.get();
        QSignalSpy closed(window, &MainWindow::closed);
        // QSystemTrayIcon bez panela (offscreen) nije vidljiv; za ovaj test se ponaša kao da jeste.
        if (!rig.window->tray->isVisible()) QSKIP("no system tray in this environment");
        window->close();   // podrazumevano: zatvaranje = izlaz
        QCOMPARE(closed.count(), 1);
    }

    void hidingTrayIconBringsWindowBack() {
        Rig rig;
        MainWindow* window = rig.window.get();
        window->actCloseToTray->setChecked(true);
        QVERIFY(rig.config.window.closeToTray);
        window->hide();
        window->actTray->setChecked(false);
        QVERIFY(window->isVisible());
        QVERIFY(!window->tray->isVisible());
        QVERIFY(!window->actCloseToTray->isEnabled());
        QCOMPARE(rig.config.window.trayIcon, false);
    }

    void closeToTrayWithSniAndQuit() {
        if (!startBus()) QSKIP("dbus-daemon is needed");
        Rig rig(bus_->connect());
        QVERIFY(sniTray(rig) != nullptr);
        MainWindow* window = rig.window.get();
        QSignalSpy closed(window, &MainWindow::closed);
        window->close();   // podrazumevano: zatvaranje = izlaz
        QCOMPARE(closed.count(), 1);
        window->show();
        window->actCloseToTray->setChecked(true);
        QVERIFY(rig.config.window.closeToTray);
        window->close();
        QVERIFY(!window->isVisible());   // samo sakriven, muzika ide dalje
        QCOMPARE(closed.count(), 1);
        window->tray->quitAction->trigger();
        QCOMPARE(closed.count(), 2);
    }

    // ---- MPRIS (tests/test_mpris.py, naspram pravog gdbus-a) --------------------------------------
    void mprisOverGdbus() {
        if (QStandardPaths::findExecutable(QStringLiteral("gdbus")).isEmpty()) QSKIP("gdbus is needed");
        if (!startBus()) QSKIP("dbus-daemon is needed");
        QTemporaryDir tmp;
        const QString album = tmp.filePath(QStringLiteral("Album"));
        touch(album + QStringLiteral("/cover.jpg"), "\xff\xd8\xff");
        Rig rig(bus_->connect());
        TrackPtr a = track(album + QStringLiteral("/01 a.flac"), QStringLiteral("Harbor Lights"));
        a->artist = QStringLiteral("The Night Shift");
        a->album = QStringLiteral("Nocturne");
        a->durationMs = 200'000;
        TrackPtr b = track(album + QStringLiteral("/02 b.flac"), QStringLiteral("Neon Rain"));
        b->artist = QStringLiteral("The Night Shift");
        b->album = QStringLiteral("Nocturne");
        b->durationMs = 150'000;
        rig.playlist->replaceTracks({a, b, track(QStringLiteral("http://radio.example.com/live"), QStringLiteral("Example FM"))});
        QVERIFY(rig.mpris() != nullptr && rig.mpris()->service()->active());   // ugrađeni plugin „mpris“
        QCOMPARE(rig.mpris()->service()->service(), kMprisService);

        const QStringList dest{QStringLiteral("--address"), bus_->address, QStringLiteral("--dest"), kMprisService,
                               QStringLiteral("--object-path"), kMprisPath};
        auto gdbus = [&dest](QStringList args) { return runTool(QStringLiteral("gdbus"), QStringList{QStringLiteral("call")} + dest + args); };
        QProcess monitor;
        monitor.start(QStringLiteral("gdbus"), {QStringLiteral("monitor"), QStringLiteral("--address"), bus_->address,
                                                QStringLiteral("--dest"), kMprisService});
        QTest::qWait(300);

        const QString root = gdbus({QStringLiteral("--method"), QStringLiteral("org.freedesktop.DBus.Properties.GetAll"),
                                    QStringLiteral("org.mpris.MediaPlayer2")});
        QVERIFY2(root.contains(QStringLiteral("'Identity': <'AudioWave'>")), qUtf8Printable(root));
        QVERIFY(root.contains(QStringLiteral("'DesktopEntry': <'audiowave'>")));
        QVERIFY(root.contains(QStringLiteral("'CanRaise': <true>")) && root.contains(QStringLiteral("'audio/flac'")));

        gdbus({QStringLiteral("--method"), QStringLiteral("org.mpris.MediaPlayer2.Player.PlayPause")});
        QCOMPARE(rig.player->current()->second.track->title, QStringLiteral("Harbor Lights"));   // Play bez izbora: prva pesma
        rig.started();
        QTest::qWait(80);
        const QString meta = gdbus({QStringLiteral("--method"), QStringLiteral("org.freedesktop.DBus.Properties.Get"),
                                    kMprisPlayerIface, QStringLiteral("Metadata")});
        QVERIFY2(meta.contains(QStringLiteral("'mpris:trackid': <objectpath '/org/audiowave/track/1'>")), qUtf8Printable(meta));
        QVERIFY(meta.contains(QStringLiteral("'mpris:length': <int64 200000000>")));   // mikrosekunde, int64
        QVERIFY(meta.contains(QStringLiteral("'xesam:artist': <['The Night Shift']>")));   // niz stringova ("as")
        QVERIFY(meta.contains(QStringLiteral("'xesam:title': <'Harbor Lights'>")) &&
                meta.contains(QStringLiteral("'xesam:album': <'Nocturne'>")));
        QVERIFY(meta.contains(QStringLiteral("'mpris:artUrl': <'file://")) && meta.contains(QStringLiteral("cover.jpg'>")));
        QVERIFY(meta.contains(QStringLiteral("01%20a.flac")));

        gdbus({QStringLiteral("--method"), QStringLiteral("org.mpris.MediaPlayer2.Player.Next")});
        QCOMPARE(rig.player->current()->second.track->title, QStringLiteral("Neon Rain"));
        rig.started();
        gdbus({QStringLiteral("--method"), QStringLiteral("org.mpris.MediaPlayer2.Player.Seek"), QStringLiteral("30000000")});
        QCOMPARE(rig.engine.lastCall(QStringLiteral("seek"))->args.at(0).toLongLong(), 30'000LL);
        const quint64 request = rig.engine.lastCall(QStringLiteral("open"))->args.at(1).toULongLong();
        rig.engine.position = 30'000;
        rig.engine.push(EventType::Seeked, request, 30'000);
        rig.controller->poll();

        gdbus({QStringLiteral("--method"), QStringLiteral("org.freedesktop.DBus.Properties.Set"), kMprisPlayerIface,
               QStringLiteral("Volume"), QStringLiteral("<0.25>")});
        QVERIFY(approx(rig.controller->volume(), 0.25));
        gdbus({QStringLiteral("--method"), QStringLiteral("org.freedesktop.DBus.Properties.Set"), kMprisPlayerIface,
               QStringLiteral("Shuffle"), QStringLiteral("<true>")});
        QVERIFY(rig.player->queue().shuffle());
        QVERIFY(rig.config.playback.shuffle);   // pamti se i kad dođe sa desktopa
        gdbus({QStringLiteral("--method"), QStringLiteral("org.freedesktop.DBus.Properties.Set"), kMprisPlayerIface,
               QStringLiteral("LoopStatus"), QStringLiteral("<'Track'>")});
        QCOMPARE(rig.player->queue().repeat(), RepeatMode::Track);
        gdbus({QStringLiteral("--method"), QStringLiteral("org.mpris.MediaPlayer2.Player.Pause")});
        rig.engine.setState(PlaybackState::Paused);
        rig.controller->poll();
        QCOMPARE(gdbus({QStringLiteral("--method"), QStringLiteral("org.freedesktop.DBus.Properties.Get"), kMprisPlayerIface,
                        QStringLiteral("PlaybackStatus")}),
                 QStringLiteral("(<'Paused'>,)"));

        rig.player->playEntry(rig.playlist, rig.playlist->at(2).entryId);
        rig.started(-1);
        rig.engine.push(EventType::StreamTitle, rig.engine.lastCall(QStringLiteral("open"))->args.at(1).toULongLong(), 0,
                        QStringLiteral("Miles Davis - So What"));
        rig.controller->poll();
        const QString radio = gdbus({QStringLiteral("--method"), QStringLiteral("org.freedesktop.DBus.Properties.Get"),
                                     kMprisPlayerIface, QStringLiteral("Metadata")});
        QVERIFY2(radio.contains(QStringLiteral("'xesam:title': <'Miles Davis - So What'>")), qUtf8Printable(radio));
        QVERIFY(radio.contains(QStringLiteral("'xesam:album': <'Example FM'>")));

        QVERIFY(rig.plugins->setEnabled(QStringLiteral("mpris"), false));
        QVERIFY(rig.config.plugins.disabled.contains(QStringLiteral("mpris")));
        const QString gone = gdbus({QStringLiteral("--method"), QStringLiteral("org.freedesktop.DBus.Properties.Get"),
                                    kMprisPlayerIface, QStringLiteral("PlaybackStatus")});
        QVERIFY2(gone.contains(QStringLiteral("ServiceUnknown")), qUtf8Printable(gone));   // isključen servis nestaje

        QTest::qWait(200);
        monitor.terminate();
        monitor.waitForFinished(5000);
        const QString signals_ = QString::fromUtf8(monitor.readAll());
        QVERIFY2(signals_.contains(QStringLiteral("PropertiesChanged ('org.mpris.MediaPlayer2.Player'")), qUtf8Printable(signals_));
        QVERIFY(signals_.contains(QStringLiteral("'PlaybackStatus': <'Playing'>")));
        QVERIFY(signals_.contains(QStringLiteral("'PlaybackStatus': <'Paused'>")));
        QVERIFY(signals_.contains(QStringLiteral("'Volume': <0.25>")));
        QVERIFY(signals_.contains(QStringLiteral("'Shuffle': <true>")));
        QVERIFY(signals_.contains(QStringLiteral("'LoopStatus': <'Track'>")));
        QVERIFY(signals_.contains(QStringLiteral("Seeked (int64 30000000,)")));
    }

    void mprisHelpers() {
        QCOMPARE(fileUrl(QStringLiteral("/m/A B/č.flac")), QStringLiteral("file:///m/A%20B/%C4%8D.flac"));
        QCOMPARE(folderCoverUrl(QStringLiteral("http://radio/x")), QString());
    }

    // ---- obaveštenja ------------------------------------------------------------------------------
    void notificationTexts() {
        NowPlaying song{QStringLiteral("/m/a.flac"), QStringLiteral("Harbor Lights"), QStringLiteral("The Night Shift"),
                        QStringLiteral("Nocturne"), 1000};
        QCOMPARE(notificationText(song), std::make_pair(QStringLiteral("Harbor Lights"), QStringLiteral("The Night Shift — Nocturne")));
        NowPlaying radio{QStringLiteral("http://radio.example.com:8000/live"), QStringLiteral("Example FM"), {}, {}, {}};
        QCOMPARE(notificationText(radio), std::make_pair(QStringLiteral("Example FM"), QStringLiteral("radio.example.com:8000")));
        QCOMPARE(notificationText(radio, QStringLiteral("Miles Davis - So What")),
                 std::make_pair(QStringLiteral("Miles Davis - So What"), QStringLiteral("Example FM")));
    }

    void notificationsReachTheDesktopService() {
        if (!startBus()) QSKIP("dbus-daemon is needed");
        AppConfig config;
        config.plugins.enabled = {QStringLiteral("notifications")};
        Rig rig(bus_->connect(), nullptr, 0, config);
        QVERIFY(rig.notifications() != nullptr);
        rig.settingsOf(QStringLiteral("notifications")).setValue(QStringLiteral("only_when_hidden"), false);
        rig.playlist->replaceTracks({[] {
                                         TrackPtr t = track(QStringLiteral("/m/01.flac"), QStringLiteral("Harbor Lights"));
                                         t->artist = QStringLiteral("The Night Shift");
                                         t->album = QStringLiteral("Nocturne");
                                         return t;
                                     }(),
                                     track(QStringLiteral("http://radio.example.com:8000/live"), QStringLiteral("Example FM"))});
        rig.play(0);
        rig.play(1);
        rig.engine.push(EventType::StreamTitle, rig.engine.lastCall(QStringLiteral("open"))->args.at(1).toULongLong(), 0,
                        QStringLiteral("Miles Davis - So What"));
        rig.controller->poll();
        QVERIFY(waitUntil([&] { return desktop_->notes().size() == 3; }, 3000));
        const auto notes = desktop_->notes();
        QCOMPARE(rig.notifications()->service()->sent(), 3);
        QCOMPARE(notes.at(0).summary, QStringLiteral("Harbor Lights"));
        QCOMPARE(notes.at(0).body, QStringLiteral("The Night Shift — Nocturne"));
        QCOMPARE(notes.at(1).summary, QStringLiteral("Example FM"));
        QCOMPARE(notes.at(1).body, QStringLiteral("radio.example.com:8000"));
        QCOMPARE(notes.at(2).summary, QStringLiteral("Miles Davis - So What"));
        QCOMPARE(notes.at(2).body, QStringLiteral("Example FM"));
        QCOMPARE(notes.at(0).app, QStringLiteral("AudioWave"));
        QCOMPARE(notes.at(0).timeout, 5000);
        QCOMPARE(notes.at(0).id, notes.at(1).id);   // svaka zamenjuje prethodnu
        QCOMPARE(notes.at(1).id, notes.at(2).id);
        QVERIFY(notes.at(0).hints.contains(QStringLiteral("desktop-entry")));
        // Prozor ispred i „only when hidden“: nema obaveštenja.
        rig.settingsOf(QStringLiteral("notifications")).setValue(QStringLiteral("only_when_hidden"), true);
        rig.window->activateWindow();
        if (rig.window->isActiveWindow()) {
            rig.play(0);
            QTest::qWait(100);
            QCOMPARE(desktop_->notes().size(), 3);
        }
    }

    void notificationsExplainMissingService() {
        if (!startBus(true)) QSKIP("dbus-daemon is needed");
        desktop_.reset();
        desktop_ = std::make_unique<FakeDesktop>(bus_->address, true, false);
        AppConfig config;
        config.plugins.enabled = {QStringLiteral("notifications")};
        Rig rig(bus_->connect(), nullptr, 0, config);
        const PluginRecord* record = rig.plugins->record(QStringLiteral("notifications"));
        QCOMPARE(record->status, PluginStatus::Failed);
        QVERIFY2(record->error.contains(QStringLiteral("No notification service is running")), qUtf8Printable(record->error));
    }

    void notificationSettingsArePythonCompatible() {
        QTemporaryDir tmp;
        const QString path = tmp.filePath(QStringLiteral("plugins/notifications.json"));
        touch(path, R"({"only_when_hidden": false, "timeout_seconds": 8})");
        PluginSettings settings(path);
        QCOMPARE(settings.boolValue(QStringLiteral("only_when_hidden"), true), false);
        QCOMPARE(settings.intValue(QStringLiteral("timeout_seconds"), 5), 8);
        settings.setValue(QStringLiteral("timeout_seconds"), 0);
        settings.save();
        QCOMPARE(PluginSettings(path).intValue(QStringLiteral("timeout_seconds"), 5), 0);
    }

    // ---- ekvilajzer (tests/test_equalizer.py) ------------------------------------------------------
    void equalizerControllerPushesToEngineAndConfig() {
        FakeAudioEngine engine;
        PlaybackController controller(&engine, nullptr, 10'000);
        EqualizerSettings settings;
        EqualizerController eq(&settings, &controller);
        auto lastEq = [&engine] { return engine.lastCall(QStringLiteral("set_equalizer"))->args; };
        QCOMPARE(lastEq().at(0).toBool(), false);   // stanje pri pokretanju
        QCOMPARE(lastEq().at(1).toDouble(), 0.0);
        QSignalSpy changed(&eq, &EqualizerController::changed);
        eq.setGain(5, 6.0);   // pomeren klizač uključuje ekvilajzer
        QCOMPARE(lastEq().at(0).toBool(), true);
        QCOMPARE(lastEq().at(2).toList().at(5).toDouble(), 6.0);
        QVERIFY(std::abs(lastEq().at(1).toDouble() + 6.0) < 0.05);   // Prevent clipping: preamp spušten za vrh
        QCOMPARE(settings.gainsDb.at(5), 6.0);
        QCOMPARE(settings.preset, QString());
        QVERIFY(changed.count() > 0);
        eq.setPreventClipping(false);
        QCOMPARE(lastEq().at(1).toDouble(), 0.0);
        eq.setPreamp(-3.04);
        QCOMPARE(settings.preampDb, -3.0);
        eq.setPreamp(50);
        QCOMPARE(settings.preampDb, 12.0);

        eq.applyPreset(QStringLiteral("Rock"));
        eq::Gains rock;
        eq::Gains jazz;
        for (const auto& [name, gains] : eq::presets()) {
            if (name == u"Rock") rock = gains;
            if (name == u"Jazz") jazz = gains;
        }
        QCOMPARE(settings.gainsDb, eq::clampGains(rock));
        QCOMPARE(eq.preset(), QStringLiteral("Rock"));
        eq.setGains(jazz);
        QCOMPARE(eq.preset(), QStringLiteral("Jazz"));   // prepoznat preset i kad se ručno podesi
        eq.setEnabled(false);
        QCOMPARE(lastEq().at(0).toBool(), false);

        QVERIFY_THROWS_EXCEPTION(PresetError, eq.savePreset(QStringLiteral("Rock")));   // ugrađeni se ne prepisuju
        QVERIFY_THROWS_EXCEPTION(PresetError, eq.savePreset(QStringLiteral("   ")));
        eq.setGain(0, 4.5);
        eq.savePreset(QStringLiteral("My Room"));
        QCOMPARE(eq.preset(), QStringLiteral("My Room"));
        QVERIFY(eq.isUserPreset(QStringLiteral("My Room")));
        QCOMPARE(eq.presetNames().last(), QStringLiteral("My Room"));
        QCOMPARE(eq.presetNames().first(), QStringLiteral("Flat"));
        eq.reset();
        QCOMPARE(settings.gainsDb, eq::Gains(10, 0.0));
        QCOMPARE(eq.preset(), QStringLiteral("Flat"));
        QCOMPARE(settings.preampDb, 0.0);
        eq.applyPreset(QStringLiteral("My Room"));
        QCOMPARE(settings.gainsDb.at(0), 4.5);
        eq.deletePreset(QStringLiteral("My Room"));
        eq.deletePreset(QStringLiteral("Rock"));   // ugrađeni ostaje
        QVERIFY(!eq.presetNames().contains(QStringLiteral("My Room")));
        QVERIFY(eq.presetNames().contains(QStringLiteral("Rock")));
        QCOMPARE(eq.preset(), QString());
        controller.shutdown();
    }

    void equalizerPanelsStayInSync() {
        FakeAudioEngine engine;
        PlaybackController controller(&engine, nullptr, 10'000);
        EqualizerSettings settings;
        EqualizerController eq(&settings, &controller);
        EqualizerPanel first(&eq);
        EqualizerPanel second(&eq);
        QVERIFY(!first.enabled->isChecked());
        QCOMPARE(first.presets->currentText(), QStringLiteral("Flat"));
        first.sliders[2]->setValue(35);   // 125 Hz na +3.5 dB
        QCOMPARE(settings.gainsDb.at(2), 3.5);
        QCOMPARE(second.sliders[2]->value(), 35);
        QCOMPARE(second.values[2]->text(), QStringLiteral("+3.5"));
        QVERIFY(second.enabled->isChecked());
        QCOMPARE(second.presets->currentText(), kEqCustom);
        QVERIFY(second.curve->points().at(0) != 0.0);
        const int index = second.presets->findText(QStringLiteral("Bass Boost"));
        second.presets->setCurrentIndex(index);
        emit second.presets->activated(index);
        QCOMPARE(first.sliders[0]->value(), 70);
        QCOMPARE(first.presets->currentText(), QStringLiteral("Bass Boost"));
        QVERIFY(first.presets->findText(kEqCustom) < 0);
        QVERIFY(!first.deleteButton->isEnabled());
        first.preamp->setValue(-40);
        QCOMPARE(settings.preampDb, -4.0);
        QCOMPARE(second.preampValue->text(), QStringLiteral("-4.0"));
        QTest::mouseDClick(first.values[0], Qt::LeftButton);   // dvoklik na vrednost = 0 dB
        QCOMPARE(settings.gainsDb.at(0), 0.0);
        first.clipping->setChecked(false);
        QVERIFY(!second.clipping->isChecked());
        QCOMPARE(settings.preventClipping, false);
        first.enabled->setChecked(false);
        QCOMPARE(engine.lastCall(QStringLiteral("set_equalizer"))->args.at(0).toBool(), false);
        first.resetButton->click();
        QCOMPARE(second.presets->currentText(), QStringLiteral("Flat"));
        QCOMPARE(second.sliders[0]->value(), 0);
        controller.shutdown();
    }

    void equalizerWindowFromMenuAppliesAtStartup() {
        AppConfig config;
        config.equalizer.enabled = true;
        config.equalizer.gainsDb = {3.0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
        Rig rig(std::nullopt, nullptr, 0, config);
        const auto first = rig.engine.lastCall(QStringLiteral("set_equalizer"))->args;
        QCOMPARE(first.at(0).toBool(), true);   // primenjen pri pokretanju
        QCOMPARE(first.at(2).toList().at(0).toDouble(), 3.0);
        QCOMPARE(rig.window->actEqualizer->shortcut().toString(), QStringLiteral("Ctrl+E"));
        rig.window->actEqualizer->trigger();
        EqualizerWindow* dialog = rig.window->showEqualizer();
        QVERIFY(dialog->isVisible());
        dialog->panel->sliders[9]->setValue(-60);
        const auto args = rig.engine.lastCall(QStringLiteral("set_equalizer"))->args;
        QVERIFY(args.at(0).toBool());
        QCOMPARE(args.at(2).toList().at(9).toDouble(), -6.0);
        QVERIFY(std::abs(args.at(1).toDouble() + 3.0) < 0.3);
    }

    // ---- Preferences (tests/test_preferences.py) ------------------------------------------------
    void preferencesOpensFromMenuWithAllPages() {
        Rig rig;
        QCOMPARE(rig.window->actPreferences->shortcut().toString(), QStringLiteral("Ctrl+,"));
        rig.window->actPreferences->trigger();
        PreferencesDialog* dialog = rig.window->showPreferences();
        QVERIFY(dialog->isVisible());
        QCOMPARE(rig.window->showPreferences(), dialog);   // isti prozor, ne novi
        QStringList names;
        for (int i = 0; i < dialog->nav->count(); ++i) names.append(dialog->nav->item(i)->text());
        QCOMPARE(names, (QStringList{QStringLiteral("General"), QStringLiteral("Playback"), QStringLiteral("Sound"),
                                     QStringLiteral("Playlist"), QStringLiteral("Library"), QStringLiteral("Equalizer"),
                                     QStringLiteral("Appearance"), QStringLiteral("Plugins")}));
        dialog->showPage(QStringLiteral("equalizer"));
        QCOMPARE(dialog->currentPage(), QStringLiteral("equalizer"));
        QCOMPARE(dialog->stack->currentIndex(), 5);
        bool inEdit = false;
        for (QAction* top : rig.window->menuBar()->actions()) {
            if (top->text() == u"&Edit") inEdit = top->menu()->actions().contains(rig.window->actPreferences);
        }
        QVERIFY(inEdit);
    }

    void preferencesGeneralFollowsViewMenu() {
        Rig rig;
        PreferencesDialog* dialog = rig.window->showPreferences();
        dialog->closeToTray->setChecked(true);
        QVERIFY(rig.window->actCloseToTray->isChecked());
        QVERIFY(rig.config.window.closeToTray);
        rig.window->actTray->setChecked(false);   // iz menija View
        QVERIFY(!dialog->trayIcon->isChecked());
        QVERIFY(!dialog->closeToTray->isEnabled());
        dialog->trayIcon->setChecked(true);
        QVERIFY(rig.config.window.trayIcon);
        QVERIFY(rig.window->actCloseToTray->isEnabled());
    }

    void preferencesPlaybackStepsAndDevice() {
        Rig rig;
        PreferencesDialog* dialog = rig.window->showPreferences();
        PlaybackController* c = rig.controller.get();
        c->setVolume(0.5);
        dialog->volumeStep->setValue(10);
        rig.window->actVolUp->trigger();
        QVERIFY(approx(c->volume(), 0.6));
        QCOMPARE(rig.window->actVolUp->text(), QStringLiteral("Volume &Up 10 %"));
        rig.window->scrollVolume(-2);   // točkić nad tray ikonom: isti korak
        QVERIFY(approx(c->volume(), 0.4));
        dialog->seekStep->setValue(15);
        QCOMPARE(rig.window->actForward->text(), QStringLiteral("Seek &Forward 15 s"));
        QCOMPARE(rig.config.playback.seekStep, 15);
        QCOMPARE(rig.window->seekStepMs(), 15'000);
        QCOMPARE(dialog->device->itemText(0), QStringLiteral("System default"));
        QCOMPARE(dialog->device->count(), 1 + c->devices().size());
        rig.config.playback.outputDevice = QStringLiteral("Gone USB DAC");
        dialog->fillDevices();
        QCOMPARE(dialog->device->currentText(), QStringLiteral("Gone USB DAC  (not connected)"));
        dialog->device->setCurrentIndex(0);
        emit dialog->device->activated(0);
        QCOMPARE(rig.config.playback.outputDevice, QString());
        QCOMPARE(rig.engine.lastCall(QStringLiteral("set_device"))->args.at(0).toString(), QString());
    }

    void preferencesPlaylistColumnsPage() {
        Rig rig;
        PreferencesDialog* dialog = rig.window->showPreferences();
        // Kolone se biraju za raspored u kolonama (u jednom redu je lista kolona sakrivena).
        QVERIFY(dialog->oneLine->isChecked());
        QVERIFY(dialog->columns->parentWidget()->isHidden());
        dialog->inColumns->setChecked(true);
        QCOMPARE(rig.config.playlist.layout, QStringLiteral("columns"));
        QVERIFY(!dialog->columns->parentWidget()->isHidden());
        QVERIFY(!rig.window->view()->compact());
        ColumnEditor* editor = dialog->columns;
        QHeaderView* header = rig.window->view()->horizontalHeader();
        auto shown = [header] {
            QList<Column> visible;
            for (Column c : allColumns()) {
                if (!header->isSectionHidden(static_cast<int>(c))) visible.append(c);
            }
            std::sort(visible.begin(), visible.end(), [header](Column a, Column b) {
                return header->visualIndex(static_cast<int>(a)) < header->visualIndex(static_cast<int>(b));
            });
            return visible;
        };
        auto listed = [editor] {
            QStringList out;
            for (int i = 0; i < editor->list->count(); ++i) out.append(editor->list->item(i)->text());
            return out;
        };
        auto find = [editor](const QString& text) { return editor->list->findItems(text, Qt::MatchExactly).value(0); };
        QCOMPARE(shown(), (QList<Column>{Column::Artist, Column::Title, Column::Duration}));
        QCOMPARE(listed().mid(0, 3), (QStringList{QStringLiteral("Artist"), QStringLiteral("Title"), QStringLiteral("Duration")}));
        QCOMPARE(editor->columns(), shown());
        QVERIFY(!(editor->list->item(1)->flags() & Qt::ItemIsUserCheckable));   // naslov se ne isključuje
        find(QStringLiteral("Album"))->setCheckState(Qt::Checked);
        QVERIFY(shown().contains(Column::Album));
        QCOMPARE(rig.config.playlist.columns.last(), QStringLiteral("album"));
        editor->list->item(0)->setCheckState(Qt::Unchecked);   // Artist isključen
        QVERIFY(!shown().contains(Column::Artist));
        editor->list->setCurrentRow(editor->list->row(find(QStringLiteral("Album"))));
        editor->move(-1);
        editor->move(-1);
        QCOMPARE(shown().first(), Column::Album);
        QCOMPARE(rig.config.playlist.columns.first(), QStringLiteral("album"));
        rig.window->view()->setColumnVisible(Column::Year, true);   // iz menija zaglavlja
        QVERIFY(listed().contains(QStringLiteral("Year")));
        QCOMPARE(find(QStringLiteral("Year"))->checkState(), Qt::Checked);
        editor->reset->click();
        QCOMPARE(shown(), (QList<Column>{Column::Artist, Column::Title, Column::Duration}));
        QCOMPARE(rig.config.playlist.columns,
                 (QStringList{QStringLiteral("artist"), QStringLiteral("title"), QStringLiteral("duration")}));
        dialog->close();
        rig.window->actChooseColumns->trigger();   // „Choose Columns…“ u meniju zaglavlja
        QVERIFY(dialog->isVisible());
        QCOMPARE(dialog->currentPage(), QStringLiteral("playlist"));
    }

    void preferencesFollowPlayingTrack() {
        Rig rig(std::nullopt, nullptr, 80);
        PreferencesDialog* dialog = rig.window->showPreferences();
        PlaylistView* view = rig.window->view();
        view->scrollToTop();
        rig.player->playEntry(rig.playlist, rig.playlist->at(70).entryId);
        QVERIFY(view->rowAt(view->viewport()->height() / 2) < 40);   // bez praćenja lista stoji
        dialog->follow->setChecked(true);
        QVERIFY(rig.config.playlist.followPlaying);
        const QList<int> selected = view->selectedEntryIds();
        rig.player->playEntry(rig.playlist, rig.playlist->at(75).entryId);
        const QRect rect = view->visualRect(view->model()->index(75, static_cast<int>(Column::Title)));
        QCOMPARE(view->rowAt(rect.center().y()), 75);
        QCOMPARE(view->selectedEntryIds(), selected);   // selekcija korisnika ostaje
    }

    void preferencesEqualizerPageIsTheSameEqualizer() {
        Rig rig;
        PreferencesDialog* dialog = rig.window->showPreferences();
        dialog->equalizer->sliders[4]->setValue(50);
        QCOMPARE(rig.config.equalizer.gainsDb.at(4), 5.0);
        QVERIFY(rig.config.equalizer.enabled);
        EqualizerWindow* window = rig.window->showEqualizer();
        QCOMPARE(window->panel->sliders[4]->value(), 50);
        window->panel->enabled->setChecked(false);
        QVERIFY(!dialog->equalizer->enabled->isChecked());
        QCOMPARE(rig.engine.lastCall(QStringLiteral("set_equalizer"))->args.at(0).toBool(), false);
    }

    void preferencesAppearanceThemeAndTextSize() {
        QTemporaryDir tmp;
        ThemeManager themes(tmp.filePath(QStringLiteral("assets")), tmp.filePath(QStringLiteral("themes")));
        themes.apply(QStringLiteral("midnight"));
        Rig rig(std::nullopt, &themes);
        PreferencesDialog* dialog = rig.window->showPreferences();
        const int index = dialog->theme->findData(QStringLiteral("nord"));
        dialog->theme->setCurrentIndex(index);
        emit dialog->theme->activated(index);
        QCOMPARE(themes.current()->id, QStringLiteral("nord"));
        QCOMPARE(rig.config.appearance.theme, QStringLiteral("nord"));
        rig.window->setTheme(QStringLiteral("dracula"));   // iz menija View → Theme
        QCOMPARE(dialog->theme->currentData().toString(), QStringLiteral("dracula"));
        QVERIFY(dialog->themeCreator->isEnabled());
        const int height = rig.window->view()->verticalHeader()->defaultSectionSize();
        dialog->fontSize->setValue(16);
        QCOMPARE(rig.config.playlist.fontSize, 16);
        QCOMPARE(rig.window->view()->font().pointSize(), 16);
        QVERIFY(rig.window->view()->verticalHeader()->defaultSectionSize() > height);
        dialog->fontSize->setValue(6);   // „System“
        QCOMPARE(rig.config.playlist.fontSize, 0);
        QCOMPARE(rig.window->view()->verticalHeader()->defaultSectionSize(), height);
        rig.closeWindow();
    }

    void preferencesPluginsPageShowsActivePlugins() {
        if (!startBus()) QSKIP("dbus-daemon is needed");
        Rig rig(bus_->connect());
        PreferencesDialog* dialog = rig.window->showPreferences(QStringLiteral("plugins"));
        QVERIFY(dialog->pluginManager->isEnabled());
        QVERIFY2(dialog->pluginSummary->text().contains(QStringLiteral("Desktop Media Controls (MPRIS)")),
                 qUtf8Printable(dialog->pluginSummary->text()));   // MPRIS je uključen podrazumevano
        QVERIFY(!dialog->pluginSummary->text().contains(QStringLiteral("Desktop Notifications")));   // obaveštenja nisu
        QVERIFY(rig.plugins->setEnabled(QStringLiteral("notifications"), true));
        QVERIFY(dialog->pluginSummary->text().contains(QStringLiteral("Desktop Notifications")));
        QVERIFY(rig.config.plugins.enabled.contains(QStringLiteral("notifications")));
        QVERIFY(rig.plugins->setEnabled(QStringLiteral("mpris"), false));
        QVERIFY(!dialog->pluginSummary->text().contains(QStringLiteral("MPRIS")));
        QVERIFY(rig.config.plugins.disabled.contains(QStringLiteral("mpris")));
        bool opened = false;
        rig.window->dialogs().exec = [&opened](QDialog* d) { opened = qobject_cast<PluginManagerDialog*>(d) != nullptr; };
        dialog->pluginManager->click();
        QVERIFY(opened);
        // Podešavanja obaveštenja (isti fajl kao u Python verziji) se čuvaju pri isključivanju plugina.
        rig.settingsOf(QStringLiteral("notifications")).setValue(QStringLiteral("timeout_seconds"), 9);
        const QString settingsPath = rig.tmp->filePath(QStringLiteral("plugin-settings/notifications.json"));
        QVERIFY(rig.plugins->setEnabled(QStringLiteral("notifications"), false));
        QCOMPARE(PluginSettings(settingsPath).intValue(QStringLiteral("timeout_seconds"), 5), 9);
    }

    void preferencesApplyAtStartup() {
        AppConfig config;
        config.playlist.columns = {QStringLiteral("title"), QStringLiteral("album"), QStringLiteral("year")};
        config.playlist.columnWidths = {{QStringLiteral("title"), 260}};
        config.playlist.fontSize = 14;
        config.playlist.layout = QStringLiteral("columns");
        config.playback.seekStep = 10;
        Rig rig(std::nullopt, nullptr, 0, config);
        QHeaderView* header = rig.window->view()->horizontalHeader();
        QCOMPARE(rig.window->view()->columnLayout().first, (QList<Column>{Column::Title, Column::Album, Column::Year}));
        QCOMPARE(header->sectionSize(static_cast<int>(Column::Title)), 260);
        QCOMPARE(rig.window->view()->font().pointSize(), 14);
        QCOMPARE(rig.window->actBack->text(), QStringLiteral("Seek &Back 10 s"));
    }

    // ---- snimak ekrana (za ručnu proveru izgleda: AW_SCREENSHOT_DIR=/putanja) ---------------------
    void screenshots() {
        const QString dir = qEnvironmentVariable("AW_SCREENSHOT_DIR");
        if (dir.isEmpty()) QSKIP("AW_SCREENSHOT_DIR not set");
        QTemporaryDir tmp;
        ThemeManager themes(tmp.filePath(QStringLiteral("assets")), tmp.filePath(QStringLiteral("themes")));
        themes.apply(QStringLiteral("midnight"));
        Rig rig(std::nullopt, &themes);
        rig.window->equalizer()->applyPreset(QStringLiteral("Rock"));
        EqualizerWindow* eq = rig.window->showEqualizer();
        eq->resize(720, 420);
        QTest::qWait(50);
        QVERIFY(eq->grab().save(dir + QStringLiteral("/equalizer.png")));
        PreferencesDialog* prefs = rig.window->showPreferences();
        for (const QString& page : prefs->pageKeys()) {
            prefs->showPage(page);
            QTest::qWait(30);
            QVERIFY(prefs->grab().save(QStringLiteral("%1/preferences-%2.png").arg(dir, page)));
        }
        rig.closeWindow();
    }

    // ---- prečice (tests/test_shortcuts.py) ----------------------------------------------------------
    void shortcutListIsCompleteAndUnique() {
        Rig rig;
        const QList<ShortcutRow> rows = collectShortcuts(rig.window->menuBar());
        QHash<QPair<QString, QString>, QString> byAction;
        for (const ShortcutRow& row : rows) byAction.insert({row.menu, row.action}, row.keys);
        QCOMPARE(byAction.value({QStringLiteral("File"), QStringLiteral("Add Files")}), QStringLiteral("Ctrl+O"));
        QCOMPARE(byAction.value({QStringLiteral("Playback"), QStringLiteral("Stop After Current")}), QStringLiteral("Shift+V"));
        // Standardna prečica za pomoć zavisi od verzije Qt-a: Qt 6.11 pored F1 dodaje i taster „Help“
        // („F1, Help“), pa se proverava da je F1 prva, a ne ceo tekst.
        const QStringList helpKeys =
            byAction.value({QStringLiteral("Help"), QStringLiteral("Keyboard Shortcuts")}).split(u',', Qt::SkipEmptyParts);
        QVERIFY(!helpKeys.isEmpty());
        QCOMPARE(helpKeys.first().trimmed(), QStringLiteral("F1"));
        QCOMPARE(byAction.value({QStringLiteral("View"), QStringLiteral("Equalizer")}), QStringLiteral("Ctrl+E"));
        QHash<QString, int> counts;
        for (const ShortcutRow& row : rows) {
            for (const QString& key : row.keys.split(u',')) ++counts[key.trimmed()];
        }
        QStringList duplicates;
        for (auto it = counts.cbegin(); it != counts.cend(); ++it) {
            if (it.value() > 1) duplicates.append(it.key());
        }
        QCOMPARE(duplicates, QStringList());
        ShortcutsDialog dialog(rows, extraShortcuts(), rig.window.get());
        QCOMPARE(dialog.table->rowCount(), rows.size() + extraShortcuts().size());
        dialog.filter->setText(QStringLiteral("equalizer"));
        QCOMPARE(dialog.visibleRows().size(), 1);
    }
};

QTEST_MAIN(TestDesktop)
#include "test_desktop.moc"
