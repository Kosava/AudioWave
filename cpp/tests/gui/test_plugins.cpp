// cpp/tests/gui/test_plugins.cpp
// Pluginovi: plugin.json, pronalaženje, uključivanje i isključivanje uživo, izolacija grešaka,
// reload deljene biblioteke, podešavanja, API plejera i plejlista, Plugin Manager, Sleep Timer i
// primer iz README-a. Prevod tests/test_plugins.py (korisnički pluginovi su ovde prave .so biblioteke).
#include <QAction>
#include <QComboBox>
#include <QDockWidget>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QPushButton>
#include <QPluginLoader>
#include <QSignalSpy>
#include <QSpinBox>
#include <QStatusBar>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

#include "dialogs/plugin_manager_dialog.h"
#include "gui_support.h"
#include "main_window.h"
#include "plugins/plugin_manager.h"
#include "sleep-timer/sleep_timer.h"
#include "test_support.h"

using namespace aw;
using namespace aw::test;

namespace {

// Plugin definisan u testu (ugrađuje se kao „ugrađeni“, bez .so): ponašanje zadaje test.
struct Probe : plugin::Plugin {
    std::function<void(plugin::Context&, Probe&)> onActivate;
    plugin::Context* ctx = nullptr;
    QStringList fired;
    QPointer<QAction> action;
    QPointer<QDockWidget> dock;
    QPointer<QTimer> timer;

    void activate(plugin::Context& context) override {
        ctx = &context;
        if (onActivate) onActivate(context, *this);
    }
};

BuiltinPlugin probe(const QString& id, std::function<void(plugin::Context&, Probe&)> onActivate = {}) {
    QJsonObject manifest{{QStringLiteral("id"), id},
                         {QStringLiteral("name"), id.at(0).toUpper() + id.mid(1)},
                         {QStringLiteral("version"), QStringLiteral("1.0")},
                         {QStringLiteral("api"), plugin::kApiVersion},
                         {QStringLiteral("entry"), QStringLiteral("builtin")},
                         {QStringLiteral("permissions"), QJsonArray{QStringLiteral("playback")}}};
    return {QStringLiteral(":/test/") + id, manifest, [onActivate] {
                auto p = std::make_unique<Probe>();
                p->onActivate = onActivate;
                return p;
            }};
}

// Korisnički plugin: folder sa plugin.json i kopijom biblioteke.
QString writePlugin(const QString& root, const QString& id, const QString& library, QJsonObject extra = {}) {
    const QString directory = root + u'/' + id;
    QDir().mkpath(directory);
    QJsonObject document{{QStringLiteral("schema"), 1},
                         {QStringLiteral("id"), id},
                         {QStringLiteral("name"), id.at(0).toUpper() + id.mid(1)},
                         {QStringLiteral("version"), QStringLiteral("1.0")},
                         {QStringLiteral("api"), plugin::kApiVersion},
                         {QStringLiteral("entry"), id + QStringLiteral(".so")},
                         {QStringLiteral("permissions"), QJsonArray{QStringLiteral("playback")}}};
    for (auto it = extra.begin(); it != extra.end(); ++it) document.insert(it.key(), it.value());
    touch(directory + QStringLiteral("/plugin.json"), QJsonDocument(document).toJson());
    if (!library.isEmpty()) {
        QFile::remove(directory + u'/' + id + QStringLiteral(".so"));
        QFile::copy(library, directory + u'/' + id + QStringLiteral(".so"));
    }
    return directory;
}

struct Rig {
    explicit Rig(QList<BuiltinPlugin> extra = {}) {
        controller = std::make_unique<PlaybackController>(&engine, nullptr, 10'000);
        player = std::make_unique<PlaylistPlayer>(controller.get());
        session = std::make_unique<SessionStore>(tmp.filePath(QStringLiteral("session")));
        manager = std::make_unique<PlaylistManager>(QList<PlaylistPtr>{Playlist::create(QStringLiteral("Playlist"))});
        MainWindowServices services;
        services.player = player.get();
        services.icons = &icons;
        services.config = &config;
        services.session = session.get();
        services.manager = manager.get();
        services.bus = BusConnection(QStringLiteral("aw-no-bus"));   // bez D-Bus-a (MPRIS ne može da radi)
        window = std::make_unique<MainWindow>(services);
        userDir = tmp.filePath(QStringLiteral("plugins"));
        QDir().mkpath(userDir);
        isolatePluginsFromHost(tmp.filePath(QStringLiteral("plugin-settings")));
        builtins = builtinPlugins() + extra;
        plugins = makeManager();
        window->attachPlugins(plugins.get());
        window->show();
        if (!QTest::qWaitForWindowExposed(window.get())) qWarning("window not exposed");
    }
    ~Rig() {
        plugins.reset();
        window.reset();
        controller->shutdown();
    }
    std::unique_ptr<PluginManager> makeManager() {
        return std::make_unique<PluginManager>(PluginHost{window.get(), nullptr, tmp.filePath(QStringLiteral("plugin-data")),
                                                          tmp.filePath(QStringLiteral("plugin-settings"))},
                                               &config.plugins, userDir, builtins);
    }
    QStringList menuTexts() const {
        QStringList texts;
        for (const QAction* a : window->pluginsMenu->actions()) {
            if (!a->isSeparator()) texts.append(a->text());
        }
        return texts;
    }
    QAction* menuAction(const QString& text) const {
        for (QAction* a : window->pluginsMenu->actions()) {
            if (a->text() == text) return a;
        }
        return nullptr;
    }
    QString status() const { return window->statusBar()->currentMessage(); }
    void setState(PlaybackState state) {
        engine.setState(state);
        controller->poll();
    }
    template <typename T>
    T* instance(const QString& key) const { return dynamic_cast<T*>(plugins->instance(key)); }

    QTemporaryDir tmp;
    FakeAudioEngine engine;
    std::unique_ptr<PlaybackController> controller;
    std::unique_ptr<PlaylistPlayer> player;
    AppConfig config;
    std::unique_ptr<SessionStore> session;
    std::unique_ptr<PlaylistManager> manager;
    IconProvider icons;
    std::unique_ptr<MainWindow> window;
    QString userDir;
    QList<BuiltinPlugin> builtins;
    std::unique_ptr<PluginManager> plugins;
};

QJsonObject baseManifest() {
    return {{QStringLiteral("id"), QStringLiteral("hello")},       {QStringLiteral("name"), QStringLiteral("Hello")},
            {QStringLiteral("version"), QStringLiteral("1")},      {QStringLiteral("api"), 2},
            {QStringLiteral("entry"), QStringLiteral("hello.so")}};
}

}  // namespace

class TestPlugins : public QObject {
    Q_OBJECT

private slots:
    void cleanup() { QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete); }

    // ---- plugin.json ---------------------------------------------------------------------
    void manifestIsParsed() {
        QTemporaryDir tmp;
        const QString directory = writePlugin(tmp.path(), QStringLiteral("hello"), {},
                                              {{QStringLiteral("description"), QStringLiteral("Says hi")},
                                               {QStringLiteral("author"), QStringLiteral("Alen")},
                                               {QStringLiteral("permissions"),
                                                QJsonArray{QStringLiteral("playback"), QStringLiteral("network"),
                                                           QStringLiteral("playback")}}});
        const PluginManifest manifest = loadManifest(directory);
        QCOMPARE(manifest.id, QStringLiteral("hello"));
        QCOMPARE(manifest.name, QStringLiteral("Hello"));
        QCOMPARE(manifest.version, QStringLiteral("1.0"));
        QCOMPARE(manifest.api, 2);
        QCOMPARE(manifest.entry, QStringLiteral("hello.so"));
        QCOMPARE(manifest.permissions, (QStringList{QStringLiteral("playback"), QStringLiteral("network")}));
        QCOMPARE(manifest.description, QStringLiteral("Says hi"));
        QVERIFY(!manifest.enabledByDefault);
    }

    void invalidManifest_data() {
        QTest::addColumn<QString>("key");
        QTest::addColumn<QJsonValue>("value");
        QTest::addColumn<QString>("message");
        QTest::newRow("id") << "id" << QJsonValue(QStringLiteral("Hello World")) << "must be 2–48 characters";
        QTest::newRow("entry") << "entry" << QJsonValue(QStringLiteral("plugin/hello.so")) << "like 'my-plugin.so'";
        QTest::newRow("api") << "api" << QJsonValue(QStringLiteral("1")) << "'api' must be a positive whole number";
        QTest::newRow("name") << "name" << QJsonValue(QString()) << "'name' is required";
        QTest::newRow("permissions") << "permissions" << QJsonValue(QJsonArray{QStringLiteral("root")}) << "unknown permission";
        QTest::newRow("schema") << "schema" << QJsonValue(7) << "unsupported schema 7";
        QTest::newRow("default") << "enabled_by_default" << QJsonValue(QStringLiteral("yes")) << "true or false";
    }
    void invalidManifest() {
        QFETCH(QString, key);
        QFETCH(QJsonValue, value);
        QFETCH(QString, message);
        QJsonObject document = baseManifest();
        document.insert(key, value);
        try {
            parseManifest(document, QStringLiteral("/tmp"));
            QFAIL("ManifestError expected");
        } catch (const ManifestError& error) {
            QVERIFY2(error.message().contains(message), qUtf8Printable(error.message()));
        }
    }

    void brokenManifestJsonReportsLine() {
        QTemporaryDir tmp;
        touch(tmp.filePath(QStringLiteral("plugin.json")), "{\n\"id\": \"x\",\n}");
        try {
            loadManifest(tmp.path());
            QFAIL("ManifestError expected");
        } catch (const ManifestError& error) {
            QVERIFY2(error.message().startsWith(QStringLiteral("invalid JSON at line 3")), qUtf8Printable(error.message()));
        }
    }

    // ---- pronalaženje i uključivanje -----------------------------------------------------------
    void builtinPluginsFollowTheirDefaults() {
        Rig rig;
        rig.plugins->start();
        const PluginRecord* sleep = rig.plugins->record(QStringLiteral("sleep-timer"));
        QVERIFY(sleep->builtin && sleep->active());
#ifdef AW_HAVE_DBUS
        const PluginRecord* notify = rig.plugins->record(QStringLiteral("notifications"));
        QVERIFY(notify->builtin && notify->status == PluginStatus::Disabled);
#endif
        QVERIFY(rig.menuTexts().contains(QStringLiteral("Sleep Timer")));
        QCOMPARE(rig.menuTexts().first(), QStringLiteral("&Plugin Manager…"));
        QVERIFY(rig.window->pluginsMenu->menuAction()->isVisible());
#ifdef AW_HAVE_DBUS
        // Bez D-Bus-a MPRIS ne radi, ali to se vidi samo u Plugin Manager-u.
        QCOMPARE(rig.plugins->record(QStringLiteral("mpris"))->status, PluginStatus::Failed);
#else
        // Program bez D-Bus-a (Windows) nema MPRIS ni obaveštenja preko D-Bus-a.
        QVERIFY(rig.plugins->record(QStringLiteral("mpris")) == nullptr);
#endif
    }

    void userPluginIsOffUntilEnabledThenWorksLive() {
        Rig rig;
        writePlugin(rig.userDir, QStringLiteral("hello"), QStringLiteral(AW_HELLO_ONE));
        rig.plugins->start();
        PluginRecord* record = rig.plugins->record(QStringLiteral("hello"));
        QVERIFY(!record->builtin && record->status == PluginStatus::Disabled);
        QVERIFY(!rig.menuTexts().contains(QStringLiteral("Say Hello")));

        QVERIFY2(rig.plugins->setEnabled(QStringLiteral("hello"), true), qUtf8Printable(record->error));
        QVERIFY(record->active() && record->loadMs.has_value());
        QCOMPARE(rig.config.plugins.enabled, QStringList{QStringLiteral("hello")});
        QAction* action = rig.menuAction(QStringLiteral("Say Hello"));
        QVERIFY(action != nullptr);
        QCOMPARE(action->shortcut().toString(), QStringLiteral("Ctrl+Alt+H"));
        action->trigger();
        QCOMPARE(rig.status(), QStringLiteral("Hello one (1)"));
        rig.setState(PlaybackState::Playing);
        QCOMPARE(rig.status(), QStringLiteral("state playing"));

        QVERIFY(rig.plugins->setEnabled(QStringLiteral("hello"), false));
        QVERIFY(record->status == PluginStatus::Disabled && !record->instance && !record->loader);
        QVERIFY(!rig.menuTexts().contains(QStringLiteral("Say Hello")));
        for (const QAction* a : rig.window->actions()) QVERIFY(a->text() != u"Say Hello");   // ni prečica
        rig.window->statusBar()->clearMessage();
        rig.setState(PlaybackState::Paused);
        QCOMPARE(rig.status(), QString());   // odjavljen sa događaja
        QCOMPARE(rig.config.plugins.disabled, QStringList{QStringLiteral("hello")});
        QVERIFY(rig.config.plugins.enabled.isEmpty());
    }

    void choicesAreRememberedAcrossRestart() {
        Rig rig;
        writePlugin(rig.userDir, QStringLiteral("hello"), QStringLiteral(AW_HELLO_ONE));
        rig.plugins->start();
        rig.plugins->setEnabled(QStringLiteral("hello"), true);
        rig.plugins->setEnabled(QStringLiteral("sleep-timer"), false);
        rig.plugins->shutdown();
        rig.plugins = rig.makeManager();
        rig.window->attachPlugins(rig.plugins.get());
        rig.plugins->start();
        QVERIFY(rig.plugins->record(QStringLiteral("hello"))->active());
        QCOMPARE(rig.plugins->record(QStringLiteral("sleep-timer"))->status, PluginStatus::Disabled);
        QCOMPARE(rig.menuTexts().count(QStringLiteral("&Plugin Manager…")), 1);
    }

    // ---- greške --------------------------------------------------------------------------------
    void failingActivationIsIsolatedAndCleanedUp() {
        Rig rig;
        writePlugin(rig.userDir, QStringLiteral("broken"), QStringLiteral(AW_BROKEN));
        rig.plugins->start();
        QVERIFY(!rig.plugins->setEnabled(QStringLiteral("broken"), true));
        PluginRecord* record = rig.plugins->record(QStringLiteral("broken"));
        QCOMPARE(record->status, PluginStatus::Failed);
        QCOMPARE(record->error, QStringLiteral("Missing API key"));
        QVERIFY(!rig.menuTexts().contains(QStringLiteral("Half Done")));
        QVERIFY(rig.plugins->setEnabled(QStringLiteral("broken"), false));
        QVERIFY(record->status == PluginStatus::Disabled && record->error.isEmpty());
    }

    void unloadableLibrariesAreReported() {
        Rig rig;
        writePlugin(rig.userDir, QStringLiteral("plain"), QStringLiteral(AW_NOTPLUGIN));
        writePlugin(rig.userDir, QStringLiteral("missing"), {});
        writePlugin(rig.userDir, QStringLiteral("garbage"), {});
        touch(rig.userDir + QStringLiteral("/garbage/garbage.so"), "not an ELF file");
        rig.plugins->start();
        rig.plugins->setEnabled(QStringLiteral("plain"), true);
        rig.plugins->setEnabled(QStringLiteral("missing"), true);
        rig.plugins->setEnabled(QStringLiteral("garbage"), true);
        const PluginRecord* plain = rig.plugins->record(QStringLiteral("plain"));
        QCOMPARE(plain->status, PluginStatus::Failed);
        QVERIFY2(plain->error.contains(QStringLiteral("cannot load plain.so")) ||
                     plain->error.contains(QStringLiteral("not an AudioWave plugin")),
                 qUtf8Printable(plain->error));
        QCOMPARE(rig.plugins->record(QStringLiteral("missing"))->error, QStringLiteral("missing.so not found in the plugin folder"));
        QVERIFY(rig.plugins->record(QStringLiteral("garbage"))->error.startsWith(QStringLiteral("cannot load garbage.so")));
    }

    void errorInCallbackKeepsAppAndPluginRunning() {
        Rig rig;
        writePlugin(rig.userDir, QStringLiteral("hello"), QStringLiteral(AW_HELLO_ONE));
        rig.plugins->start();
        rig.plugins->setEnabled(QStringLiteral("hello"), true);
        QSignalSpy changed(rig.plugins.get(), &PluginManager::changed);
        rig.menuAction(QStringLiteral("Crash"))->trigger();
        const PluginRecord* record = rig.plugins->record(QStringLiteral("hello"));
        QVERIFY(record->active());
        QCOMPARE(record->lastError, QStringLiteral("division by zero"));
        QCOMPARE(changed.count(), 1);
        rig.menuAction(QStringLiteral("Say Hello"))->trigger();   // radi dalje
        QCOMPARE(rig.status(), QStringLiteral("Hello one (1)"));
    }

    void incompatibleInvalidAndDuplicatePlugins() {
        Rig rig;
        writePlugin(rig.userDir, QStringLiteral("future"), QStringLiteral(AW_HELLO_ONE), {{QStringLiteral("api"), 3}});
        writePlugin(rig.userDir, QStringLiteral("sleep-timer"), QStringLiteral(AW_HELLO_ONE));   // id ugrađenog plugina
        QDir().mkpath(rig.userDir + QStringLiteral("/junk"));
        touch(rig.userDir + QStringLiteral("/junk/plugin.json"), "{nope");
        QDir().mkpath(rig.userDir + QStringLiteral("/no-manifest"));   // folder bez plugin.json se ne prikazuje
        rig.plugins->start();
        const PluginRecord* future = rig.plugins->record(QStringLiteral("future"));
        QCOMPARE(future->status, PluginStatus::Incompatible);
        QVERIFY2(future->error.contains(QStringLiteral("needs plugin API 3")), qUtf8Printable(future->error));
        QVERIFY(!rig.plugins->setEnabled(QStringLiteral("future"), true));
        const PluginRecord* junk = rig.plugins->record(QStringLiteral("junk"));
        QCOMPARE(junk->status, PluginStatus::Invalid);
        QVERIFY(junk->error.contains(QStringLiteral("invalid JSON")));
        const PluginRecord* duplicate = nullptr;
        for (const PluginRecord* r : rig.plugins->records()) {
            if (r->status == PluginStatus::Invalid && r->error.contains(QStringLiteral("already used"))) duplicate = r;
        }
        QVERIFY(duplicate != nullptr && !duplicate->builtin);
        QVERIFY(rig.plugins->record(QStringLiteral("sleep-timer"))->builtin);
        QVERIFY(rig.plugins->record(QStringLiteral("sleep-timer"))->active());
        QVERIFY(rig.plugins->record(QStringLiteral("no-manifest")) == nullptr);
    }

    void pythonPluginsAreExplained() {
        Rig rig;
        const QString directory = rig.userDir + QStringLiteral("/old-python");
        QDir().mkpath(directory);
        touch(directory + QStringLiteral("/plugin.json"),
              R"({"schema": 1, "id": "old-python", "name": "Old", "version": "1", "api": 1, "entry": "plugin:Old"})");
        touch(directory + QStringLiteral("/plugin.py"), "class Old: pass\n");
        rig.plugins->start();
        const PluginRecord* record = rig.plugins->record(QStringLiteral("old-python"));
        QCOMPARE(record->status, PluginStatus::Incompatible);
        QVERIFY2(record->error.contains(QStringLiteral("Python version")), qUtf8Printable(record->error));
    }

    void reloadLoadsChangedLibrary() {
        Rig rig;
        writePlugin(rig.userDir, QStringLiteral("hello"), QStringLiteral(AW_HELLO_ONE));
        rig.plugins->start();
        rig.plugins->setEnabled(QStringLiteral("hello"), true);
        rig.menuAction(QStringLiteral("Say Hello"))->trigger();
        QCOMPARE(rig.status(), QStringLiteral("Hello one (1)"));
        const QString path = rig.userDir + QStringLiteral("/hello/hello.so");
        const QString firstLoad = rig.plugins->record(QStringLiteral("hello"))->loadedFrom;
        QVERIFY(!firstLoad.isEmpty() && firstLoad != path);
        QVERIFY(!QFileInfo::exists(firstLoad));   // privremena kopija je obrisana odmah posle učitavanja
        // Stara biblioteka ostaje u memoriji (kao kad je dlclose ne izbaci zbog GNU „unique“
        // simbola, ili je Qt drži po imenu fajla): Reload ipak mora da dobije novi kod.
        QPluginLoader pinned(path);
        QVERIFY(pinned.load());
        // Nova verzija biblioteke (zamena fajla, kao `install`).
        QFile::copy(QStringLiteral(AW_HELLO_TWO), path + QStringLiteral(".new"));
        QVERIFY(std::rename(qPrintable(path + QStringLiteral(".new")), qPrintable(path)) == 0);
        QVERIFY(rig.plugins->reload(QStringLiteral("hello")));
        QVERIFY(rig.plugins->record(QStringLiteral("hello"))->active());
        QVERIFY(rig.plugins->record(QStringLiteral("hello"))->loadedFrom != firstLoad);
        QCOMPARE(rig.menuTexts().count(QStringLiteral("Say Hello")), 1);
        rig.menuAction(QStringLiteral("Say Hello"))->trigger();
        QCOMPARE(rig.status(), QStringLiteral("Hello two (1)"));
        // U folderu plugina nisu ostale kopije.
        QCOMPARE(QDir(rig.userDir + QStringLiteral("/hello")).entryList(QDir::Files | QDir::Hidden).size(), 2);
        pinned.unload();
    }

    void removedPluginFolderStopsPluginOnRescan() {
        Rig rig;
        const QString directory = writePlugin(rig.userDir, QStringLiteral("hello"), QStringLiteral(AW_HELLO_ONE));
        rig.plugins->start();
        rig.plugins->setEnabled(QStringLiteral("hello"), true);
        QDir(directory).removeRecursively();
        rig.plugins->discover();
        QVERIFY(rig.plugins->record(QStringLiteral("hello")) == nullptr);
        QVERIFY(!rig.menuTexts().contains(QStringLiteral("Say Hello")));
    }

    // ---- kontekst ------------------------------------------------------------------------------
    void panelTimersSettingsAndDataDir() {
        Rig rig({probe(QStringLiteral("panel"), [](plugin::Context& ctx, Probe& p) {
            plugin::PanelOptions options;
            options.icon = QStringLiteral("lyrics");
            p.dock = ctx.addPanel(QStringLiteral("My Panel"), new QLabel(QStringLiteral("hi")), options);
            p.timer = new QTimer(ctx.qobject());
            p.timer->start(1000);
            ctx.settings().setValue(QStringLiteral("runs"), ctx.settings().intValue(QStringLiteral("runs"), 0) + 1);
            QFile file(ctx.dataDir() + QStringLiteral("/cache.txt"));
            if (!file.open(QIODevice::WriteOnly)) throw plugin::PluginError(QStringLiteral("cannot write"));
            file.write("ok");
        })});
        rig.plugins->start();
        QVERIFY(rig.plugins->setEnabled(QStringLiteral("panel"), true));
        Probe* p = rig.instance<Probe>(QStringLiteral("panel"));
        QVERIFY(p->dock && p->dock->isVisible());
        QCOMPARE(rig.window->dockWidgetArea(p->dock), Qt::RightDockWidgetArea);
        QVERIFY(rig.menuTexts().contains(QStringLiteral("My Panel")));   // stavka za prikaz/sakrivanje
        QPointer<QTimer> timer = p->timer;
        QPointer<QDockWidget> dock = p->dock;
        rig.plugins->setEnabled(QStringLiteral("panel"), false);
        QVERIFY(timer.isNull() || !timer->isActive());
        QVERIFY(dock.isNull());
        QVERIFY(!rig.menuTexts().contains(QStringLiteral("My Panel")));
        QCOMPARE(readText(rig.tmp.filePath(QStringLiteral("plugin-settings/panel.json"))).simplified(),
                 QStringLiteral("{ \"runs\": 1 }"));
        QCOMPARE(readText(rig.tmp.filePath(QStringLiteral("plugin-data/panel/cache.txt"))), QStringLiteral("ok"));
        rig.plugins->setEnabled(QStringLiteral("panel"), true);
        QCOMPARE(rig.plugins->record(QStringLiteral("panel"))->context->settings().intValue(QStringLiteral("runs"), 0), 2);
    }

    void shortcutConflictIsNotTaken() {
        Rig rig({probe(QStringLiteral("greedy"), [](plugin::Context& ctx, Probe& p) {
            plugin::ActionOptions options;
            options.shortcut = QStringLiteral("Ctrl+O");
            p.action = ctx.addAction(QStringLiteral("Steal"), [] {}, options);
        })});
        rig.plugins->start();
        rig.plugins->setEnabled(QStringLiteral("greedy"), true);
        QVERIFY(rig.instance<Probe>(QStringLiteral("greedy"))->action->shortcut().isEmpty());
        QCOMPARE(rig.window->actAddFiles->shortcut().toString(), QStringLiteral("Ctrl+O"));
    }

    void playerAndPlaylistsApi() {
        Rig rig({probe(QStringLiteral("api"))});
        rig.plugins->start();
        rig.plugins->setEnabled(QStringLiteral("api"), true);
        plugin::Context& ctx = *rig.instance<Probe>(QStringLiteral("api"))->ctx;
        QCOMPARE(ctx.player().state(), QStringLiteral("stopped"));
        QVERIFY(!ctx.player().current());
        QVERIFY(!ctx.player().format());
        const int added = ctx.playlists().add({plugin::Track{QStringLiteral("http://radio.example.com/live"),
                                                             QStringLiteral("Example FM"), {}, {}, {}},
                                               plugin::Track{QStringLiteral("/music/x.flac"), {}, {}, {}, {}}},
                                              QStringLiteral("Radio"), true);
        QCOMPARE(added, 2);
        PlaylistPtr radio;
        for (const PlaylistPtr& p : rig.manager->playlists()) {
            if (p->name() == u"Radio") radio = p;
        }
        QVERIFY(radio);
        QVERIFY(rig.manager->active() != radio);   // nova plejlista ne krade prikaz
        QCOMPARE(radio->at(0).track->displayTitle(), QStringLiteral("Example FM"));
        QCOMPARE(radio->at(1).track->displayTitle(), QStringLiteral("x"));
        QCOMPARE(rig.engine.lastCall(QStringLiteral("open"))->args.at(0).toString(), QStringLiteral("http://radio.example.com/live"));
        QCOMPARE(ctx.player().current()->title, QStringLiteral("Example FM"));
        QVERIFY(ctx.player().current()->isStream());
        QCOMPARE(ctx.playlists().add({plugin::Track{QStringLiteral("/music/y.flac"), {}, {}, {}, {}}}), 1);
        QCOMPARE(rig.window->playlist()->at(0).track->uri, QStringLiteral("/music/y.flac"));
        rig.window->playlist()->undo();   // dodavanje iz plugina se poništava
        QCOMPARE(rig.window->playlist()->size(), 0);
        ctx.player().setVolume(4);
        QCOMPARE(ctx.player().volume(), 1.0);
        ctx.player().setStopAfterCurrent(true);
        QVERIFY(rig.player->stopAfterCurrent() && rig.window->actStopAfter->isChecked());
        try {
            ctx.player().setRepeat(QStringLiteral("sometimes"));
            QFAIL("invalid_argument expected");
        } catch (const std::invalid_argument&) {
        }
        QCOMPARE(ctx.playlists().names(), (QStringList{QStringLiteral("Playlist"), QStringLiteral("Radio")}));
        QCOMPARE(ctx.playlists().activeName(), QStringLiteral("Playlist"));
        const auto call = rig.engine.lastCall(QStringLiteral("open"));
        rig.engine.startTrack(call->args.at(1).toULongLong(), call->args.at(0).toString());
        rig.controller->poll();
        QCOMPARE(ctx.player().format()->codec, QStringLiteral("flac"));
        QCOMPARE(ctx.player().format()->bitrateKbps, 900);
        QVERIFY(!ctx.themes().available());
        try {
            ctx.themes().list();
            ctx.themes().document(QStringLiteral("nord"));
            QFAIL("PluginError expected");
        } catch (const plugin::PluginError& error) {
            QCOMPARE(error.message(), QStringLiteral("Themes are not available"));
        }
    }

    void eventsAreUnsubscribedAndGuarded() {
        Rig rig({probe(QStringLiteral("events"), [](plugin::Context& ctx, Probe& p) {
            ctx.onStateChanged([&p](const QString& state) { p.fired.append(state); });
            const plugin::Unsubscribe off = ctx.onVolumeChanged([&p](double) { p.fired.append(QStringLiteral("volume")); });
            off();
            ctx.onModesChanged([&p](bool shuffle, const QString& repeat) {
                p.fired.append(QStringLiteral("modes %1 %2").arg(shuffle).arg(repeat));
            });
            ctx.onTrackChanged([](const std::optional<plugin::Track>&) { throw std::runtime_error("track boom"); });
        })});
        rig.plugins->start();
        rig.plugins->setEnabled(QStringLiteral("events"), true);
        Probe* p = rig.instance<Probe>(QStringLiteral("events"));
        rig.setState(PlaybackState::Playing);
        rig.controller->setVolume(0.3);
        rig.player->setShuffle(true);
        rig.player->setShuffle(true);   // bez promene: bez događaja
        QCOMPARE(p->fired, (QStringList{QStringLiteral("playing"), QStringLiteral("modes 1 off")}));
        rig.window->playlist()->addTracks({track(QStringLiteral("/m/a.flac"), QStringLiteral("A"))});
        rig.player->playEntry(rig.window->playlist(), rig.window->playlist()->at(0).entryId);
        QCOMPARE(rig.plugins->record(QStringLiteral("events"))->lastError, QStringLiteral("track boom"));
    }

    // ---- Plugin Manager ------------------------------------------------------------------------
    void pluginManagerDialog() {
        Rig rig;
        writePlugin(rig.userDir, QStringLiteral("hello"), QStringLiteral(AW_HELLO_ONE));
        rig.plugins->start();
        QStringList asked;
        bool allow = false;
        PluginManagerDialog dialog(rig.plugins.get(), rig.window.get(), [&](QWidget*, const PluginRecord& r) {
            asked.append(r.key);
            return allow;
        });
        auto names = [&dialog] {
            QStringList out;
            for (int i = 0; i < dialog.list->count(); ++i) out.append(dialog.list->item(i)->text());
            return out;
        };
        const QStringList list = names();
        // Bez D-Bus sesije MPRIS plugin javlja grešku, a ostali rade.
#ifdef AW_HAVE_DBUS
        QCOMPARE(list.first(), QStringLiteral("Desktop Media Controls (MPRIS)  (Failed)"));
#endif
        QStringList sortedBuiltins = list.mid(0, list.size() - 1);
        std::sort(sortedBuiltins.begin(), sortedBuiltins.end(),
                  [](const QString& a, const QString& b) { return QString::compare(a, b, Qt::CaseInsensitive) < 0; });
        QCOMPARE(list.mid(0, list.size() - 1), sortedBuiltins);   // ugrađeni po imenu, pa korisnički
        QCOMPARE(list.last(), QStringLiteral("Hello  (user)"));
        for (const char* builtin : {"Internet Radio Finder", "Lyrics", "Sleep Timer"}) QVERIFY(list.contains(QString::fromUtf8(builtin)));
#ifdef AW_HAVE_DBUS
        QVERIFY(list.contains(QStringLiteral("Desktop Notifications")));
#endif
#ifdef AW_HAVE_GAMEPAD
        QVERIFY(list.contains(QStringLiteral("Gamepad Control")));
#endif
        QVERIFY(list.contains(QStringLiteral("Theme Creator  (Failed)")));   // prozor bez tema
        const int timerRow = static_cast<int>(list.indexOf(QStringLiteral("Sleep Timer")));
        const int helloRow = static_cast<int>(list.indexOf(QStringLiteral("Hello  (user)")));

        dialog.list->setCurrentRow(timerRow);
        QCOMPARE(dialog.title->text(), QStringLiteral("Sleep Timer"));
        QVERIFY2(dialog.status->text().startsWith(QStringLiteral("Active · started in")), qUtf8Printable(dialog.status->text()));
        QVERIFY(dialog.settingsButton->isEnabled());
        QCOMPARE(dialog.folder->text(), QStringLiteral("Built into AudioWave"));
        QVERIFY(!dialog.openButton->isEnabled());

        dialog.list->item(helloRow)->setCheckState(Qt::Checked);   // korisnik odbija upozorenje
        QCOMPARE(asked, QStringList{QStringLiteral("hello")});
        QVERIFY(!rig.plugins->record(QStringLiteral("hello"))->active());
        QCOMPARE(dialog.list->item(helloRow)->checkState(), Qt::Unchecked);

        allow = true;
        dialog.list->item(helloRow)->setCheckState(Qt::Checked);
        QVERIFY(rig.plugins->record(QStringLiteral("hello"))->active());
        QCOMPARE(dialog.title->text(), QStringLiteral("Hello"));
        QVERIFY(dialog.permissions->text().contains(QStringLiteral("Uses: Control playback")));
        QVERIFY(dialog.openButton->isEnabled());
        QVERIFY(!dialog.settingsButton->isEnabled());   // nema podešavanja

        dialog.list->item(timerRow)->setCheckState(Qt::Unchecked);   // ugrađeni bez pitanja
        QVERIFY(!rig.plugins->record(QStringLiteral("sleep-timer"))->active());
        QVERIFY(!rig.menuTexts().contains(QStringLiteral("Sleep Timer")));
        QCOMPARE(asked.size(), 2);
    }

    void pluginManagerShowsFailureAndOpensSettings() {
        Rig rig;
        writePlugin(rig.userDir, QStringLiteral("broken"), QStringLiteral(AW_BROKEN));
        rig.config.plugins.enabled.append(QStringLiteral("broken"));
        rig.plugins->start();
        PluginManagerDialog dialog(rig.plugins.get(), rig.window.get());
        int row = -1;
        for (int i = 0; i < dialog.list->count(); ++i) {
            if (dialog.list->item(i)->text().startsWith(QStringLiteral("Broken"))) row = i;
        }
        QCOMPARE(dialog.list->item(row)->text(), QStringLiteral("Broken  (Failed)"));
        QCOMPARE(dialog.list->item(row)->checkState(), Qt::Checked);   // uključen, ali ne radi
        dialog.list->setCurrentRow(row);
        QCOMPARE(dialog.status->text(), QStringLiteral("Failed: Missing API key"));
        QVERIFY(!dialog.settingsButton->isEnabled());

        // Settings… za Sleep Timer: widget plugina u dijalogu, podešavanja se čuvaju posle zatvaranja.
        for (int i = 0; i < dialog.list->count(); ++i) {
            if (dialog.list->item(i)->text() == u"Sleep Timer") dialog.list->setCurrentRow(i);
        }
        bool shown = false;
        dialog.exec = [&shown](QDialog* settings) {
            shown = settings->windowTitle() == u"Sleep Timer Settings";
            settings->findChild<QSpinBox*>(QStringLiteral("fadeSeconds"))->setValue(42);
        };
        dialog.settingsButton->click();
        QVERIFY(shown);
        QCOMPARE(readText(rig.tmp.filePath(QStringLiteral("plugin-settings/sleep-timer.json"))).simplified(),
                 QStringLiteral("{ \"fade_seconds\": 42 }"));
    }

    // ---- Sleep Timer ---------------------------------------------------------------------------
    void sleepTimerMenuAndCancel() {
        Rig rig;
        rig.plugins->start();
        auto* timer = rig.instance<builtin::SleepTimerPlugin>(QStringLiteral("sleep-timer"));
        QStringList titles;
        for (const QAction* a : timer->menu()->actions()) {
            if (!a->isSeparator()) titles.append(a->text());
        }
        QCOMPARE(titles, (QStringList{QStringLiteral("15 Minutes"), QStringLiteral("30 Minutes"), QStringLiteral("45 Minutes"),
                                      QStringLiteral("1 Hour"), QStringLiteral("90 Minutes"), QStringLiteral("Custom…"),
                                      QStringLiteral("Cancel Timer")}));
        QVERIFY(!timer->cancelAction()->isEnabled());
        QVERIFY(!timer->menu()->icon().isNull());
        for (QAction* a : timer->menu()->actions()) {
            if (a->text() == u"30 Minutes") a->trigger();
        }
        QCOMPARE(timer->menu()->title(), QStringLiteral("Sleep Timer (30 min left)"));
        QVERIFY(rig.status().contains(QStringLiteral("stops in 30 min")));
        timer->cancelAction()->trigger();
        QVERIFY(!timer->remaining() && timer->menu()->title() == u"Sleep Timer");
        QCOMPARE(rig.status(), QStringLiteral("Sleep timer cancelled"));
        QCOMPARE(builtin::formatRemaining(59.2), QStringLiteral("1 min"));   // kao Python: zaokruženo naviše
        QCOMPARE(builtin::formatRemaining(12.3), QStringLiteral("13 s"));
        QCOMPARE(builtin::formatRemaining(3725), QStringLiteral("1 h 03 min"));
    }

    void sleepTimerFadesOutStopsAndRestoresVolume() {
        Rig rig;
        rig.plugins->start();
        auto* timer = rig.instance<builtin::SleepTimerPlugin>(QStringLiteral("sleep-timer"));
        rig.plugins->record(QStringLiteral("sleep-timer"))->context->settings().setValue(QStringLiteral("fade_seconds"), 1);
        rig.controller->setVolume(0.8);
        rig.setState(PlaybackState::Playing);
        timer->start(0.05);
        QVERIFY(waitUntil([&] { return timer->fading(); }, 3000));
        QVERIFY(waitUntil([&] { return rig.controller->volume() < 0.5; }, 3000));
        QVERIFY(waitUntil([&] { return rig.engine.lastCall(QStringLiteral("stop")).has_value(); }, 3000));
        QVERIFY(std::abs(rig.controller->volume() - 0.8) < 1e-9);
        QCOMPARE(timer->menu()->title(), QStringLiteral("Sleep Timer"));
    }

    void sleepTimerCanPauseInstead() {
        Rig rig;
        rig.plugins->start();
        auto* timer = rig.instance<builtin::SleepTimerPlugin>(QStringLiteral("sleep-timer"));
        plugin::Settings& settings = rig.plugins->record(QStringLiteral("sleep-timer"))->context->settings();
        settings.setValue(QStringLiteral("fade_seconds"), 0);
        settings.setValue(QStringLiteral("action"), QStringLiteral("pause"));
        rig.setState(PlaybackState::Playing);
        timer->start(0.05);
        QVERIFY(waitUntil([&] { return rig.engine.lastCall(QStringLiteral("pause")).has_value(); }, 3000));
        QVERIFY(!rig.engine.lastCall(QStringLiteral("stop")));
    }

    void disablingSleepTimerMidFadeRestoresVolume() {
        Rig rig;
        rig.plugins->start();
        auto* timer = rig.instance<builtin::SleepTimerPlugin>(QStringLiteral("sleep-timer"));
        rig.plugins->record(QStringLiteral("sleep-timer"))->context->settings().setValue(QStringLiteral("fade_seconds"), 5);
        rig.controller->setVolume(0.6);
        rig.setState(PlaybackState::Playing);
        timer->start(0.01);
        QVERIFY(waitUntil([&] { return rig.controller->volume() < 0.55; }, 3000));
        rig.plugins->setEnabled(QStringLiteral("sleep-timer"), false);
        QVERIFY(std::abs(rig.controller->volume() - 0.6) < 1e-9);
        QVERIFY(!rig.engine.lastCall(QStringLiteral("stop")));
    }

    void sleepTimerSettingsWidget() {
        Rig rig;
        rig.plugins->start();
        auto* timer = rig.instance<builtin::SleepTimerPlugin>(QStringLiteral("sleep-timer"));
        std::unique_ptr<QWidget> widget(timer->createSettingsWidget(nullptr));
        widget->findChild<QSpinBox*>()->setValue(30);
        auto* combo = widget->findChild<QComboBox*>();
        combo->setCurrentIndex(combo->findData(QStringLiteral("pause")));
        plugin::Settings& settings = rig.plugins->record(QStringLiteral("sleep-timer"))->context->settings();
        QCOMPARE(settings.intValue(QStringLiteral("fade_seconds"), 0), 30);
        QCOMPARE(settings.stringValue(QStringLiteral("action")), QStringLiteral("pause"));
        bool label = false;
        for (const QLabel* l : widget->findChildren<QLabel*>()) label = label || l->text() == u"Fade out over:";
        QVERIFY(label);
    }

    // ---- prozor i primer -----------------------------------------------------------------------
    void trackFromPluginShowsInWindow() {
        Rig rig;
        rig.plugins->start();
        plugin::Context& ctx = *rig.plugins->record(QStringLiteral("sleep-timer"))->context;
        ctx.playlists().add({plugin::Track{QStringLiteral("/music/a.flac"), {}, {}, {}, {}}});
        QCOMPARE(rig.window->playlist()->size(), 1);
        QCOMPARE(rig.window->view()->model()->rowCount(), 1);
    }

    void examplePluginFromReadme() {
        Rig rig;
        const QString directory = rig.userDir + QStringLiteral("/now-playing-file");
        QDir().mkpath(directory);
        QVERIFY(QFile::copy(QStringLiteral(AW_EXAMPLES "/plugins/now-playing-file/plugin.json"), directory + QStringLiteral("/plugin.json")));
        QVERIFY(QFile::copy(QStringLiteral(AW_NOW_PLAYING_FILE), directory + QStringLiteral("/now-playing-file.so")));
        rig.plugins->start();
        QVERIFY2(rig.plugins->setEnabled(QStringLiteral("now-playing-file"), true),
                 qUtf8Printable(rig.plugins->record(QStringLiteral("now-playing-file"))->error));
        const QString output = rig.tmp.filePath(QStringLiteral("plugin-data/now-playing-file/now-playing.txt"));
        QCOMPARE(readText(output), QString());
        PlaylistPtr playlist = rig.window->playlist();
        TrackPtr song = track(QStringLiteral("/music/a.flac"), QStringLiteral("Harbor Lights"));
        song->artist = QStringLiteral("The Night Shift");
        playlist->addTracks({song});
        rig.player->playEntry(playlist, playlist->at(0).entryId);
        rig.engine.startTrack(rig.engine.lastCall(QStringLiteral("open"))->args.at(1).toULongLong(), QStringLiteral("/music/a.flac"));
        rig.controller->poll();
        QCOMPARE(readText(output), QStringLiteral("The Night Shift — Harbor Lights"));
        rig.setState(PlaybackState::Stopped);
        QCOMPARE(readText(output), QString());
        rig.menuAction(QStringLiteral("Show Now Playing File"))->trigger();
        QVERIFY(rig.status().contains(QStringLiteral("now-playing.txt")));
        QCOMPARE(QDir(directory).entryList(QDir::Files).size(), 2);   // ništa se ne upisuje u folder plugina
    }

    void singleShotAndPlayWithoutDuplicates() {
        Rig rig({probe(QStringLiteral("api2"), [](plugin::Context& ctx, Probe& p) {
            ctx.singleShot(10, [&p] { p.fired.append(QStringLiteral("early")); });
            ctx.singleShot(400, [&p] { p.fired.append(QStringLiteral("late")); });
        })});
        rig.plugins->start();
        rig.plugins->setEnabled(QStringLiteral("api2"), true);
        QStringList* fired = &rig.instance<Probe>(QStringLiteral("api2"))->fired;
        QVERIFY(waitUntil([&] { return *fired == QStringList{QStringLiteral("early")}; }, 2000));
        QStringList copy = *fired;
        rig.plugins->setEnabled(QStringLiteral("api2"), false);   // „late“ se poništava sa pluginom
        QTest::qWait(500);
        QCOMPARE(copy, QStringList{QStringLiteral("early")});

        rig.plugins->setEnabled(QStringLiteral("api2"), true);
        plugin::Context& ctx = *rig.instance<Probe>(QStringLiteral("api2"))->ctx;
        const plugin::Track station{QStringLiteral("http://radio.example.com/a"), {}, {}, {}, {}};
        ctx.playlists().play(station, QStringLiteral("Radio"));
        ctx.playlists().play(station, QStringLiteral("Radio"));
        PlaylistPtr radio;
        for (const PlaylistPtr& p : rig.manager->playlists()) {
            if (p->name() == u"Radio") radio = p;
        }
        QCOMPARE(radio->size(), 1);
        QCOMPARE(rig.engine.uris(QStringLiteral("open")),
                 (QStringList{QStringLiteral("http://radio.example.com/a"), QStringLiteral("http://radio.example.com/a")}));
    }
};

QTEST_MAIN(TestPlugins)
#include "test_plugins.moc"
