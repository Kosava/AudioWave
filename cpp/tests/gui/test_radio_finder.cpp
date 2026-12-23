// cpp/tests/gui/test_radio_finder.cpp
// Internet Radio Finder: obrada podataka Radio Browser-a, omiljene, i ceo plugin u prozoru naspram
// lažnog Radio Browser servera (pretraga, filteri, stranice, puštanje, greške mreže, prevlačenje).
// Prevod tests/test_radio_finder.py i tests/fake_radio_browser.py.
#include <QAction>
#include <QBuffer>
#include <QComboBox>
#include <QDropEvent>
#include <QHeaderView>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMimeData>
#include <QPushButton>
#include <QStandardItemModel>
#include <QStatusBar>
#include <QTabBar>
#include <QTemporaryDir>
#include <QTest>
#include <QToolButton>

#include "gui_support.h"
#include "http_support.h"
#include "main_window.h"
#include "playlist/playlist_mime.h"
#include "playlist/playlist_model.h"
#include "playlist/playlist_tab_bar.h"
#include "playlist/playlist_view.h"
#include "plugins/plugin_manager.h"
#include "radio-finder/radio_finder_plugin.h"
#include "test_support.h"

using namespace aw;
using namespace aw::builtin;
using namespace aw::test;

namespace {

const std::pair<const char*, const char*> kCountries[] = {
    {"RS", "Serbia"}, {"DE", "Germany"}, {"US", "The United States Of America"}, {"JP", "Japan"}};
const char* kCodecs[] = {"MP3", "AAC", "OGG"};

QList<QJsonObject> makeStations(int count = 130) {
    QList<QJsonObject> stations;
    for (int i = 0; i < count; ++i) {
        const auto [code, country] = kCountries[i % 4];
        const QString n = QStringLiteral("%1").arg(i, 3, 10, QLatin1Char('0'));
        stations.append({{QStringLiteral("changeuuid"), QStringLiteral("c-%1").arg(i)},
                         {QStringLiteral("stationuuid"), QStringLiteral("uuid-") + n},
                         {QStringLiteral("name"), (i % 2 == 0 ? QStringLiteral("Jazz Station ") : QStringLiteral("Rock Radio ")) + n},
                         {QStringLiteral("url"), QStringLiteral("http://stream.example.com/%1.pls").arg(i)},
                         {QStringLiteral("url_resolved"), QStringLiteral("http://stream.example.com/%1").arg(i)},
                         {QStringLiteral("homepage"), QStringLiteral("https://example.com/%1").arg(i)},
                         {QStringLiteral("favicon"), QString()},
                         {QStringLiteral("tags"), i % 2 == 0 ? QStringLiteral("jazz,smooth jazz") : QStringLiteral("rock,classic rock")},
                         {QStringLiteral("country"), QString::fromLatin1(country)},
                         {QStringLiteral("countrycode"), QString::fromLatin1(code)},
                         {QStringLiteral("language"), QStringLiteral("english")},
                         {QStringLiteral("votes"), 1000 - i},
                         {QStringLiteral("codec"), QString::fromLatin1(kCodecs[i % 3])},
                         {QStringLiteral("bitrate"), i % 3 != 0 ? 128 : 320},
                         {QStringLiteral("hls"), 0},
                         {QStringLiteral("lastcheckok"), i == 7 ? 0 : 1},
                         {QStringLiteral("clickcount"), i * 3}});
    }
    return stations;
}

QByteArray pngBytes() {
    QImage image(32, 32, QImage::Format_ARGB32);
    image.fill(QColor(QStringLiteral("#e05030")));
    QByteArray data;
    QBuffer buffer(&data);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return data;
}

// Lažni Radio Browser (isti JSON format kao api.radio-browser.info).
struct FakeRadioBrowser {
    explicit FakeRadioBrowser(QList<QJsonObject> list = makeStations(), QByteArray favicon = {})
        : stations(std::move(list)), faviconPng(std::move(favicon)), http([this](const HttpRequest& r) { return respond(r); }) {}

    QList<QHash<QString, QString>> searches() const {
        QList<QHash<QString, QString>> out;
        for (const HttpRequest& r : http.requests) {
            if (r.path == u"/json/stations/search") out.append(r.query);
        }
        return out;
    }

    HttpResponse respond(const HttpRequest& request) {
        auto json = [](const QJsonValue& value) {
            return HttpResponse{200,
                                value.isArray() ? QJsonDocument(value.toArray()).toJson(QJsonDocument::Compact)
                                                : QJsonDocument(value.toObject()).toJson(QJsonDocument::Compact),
                                "application/json",
                                {}};
        };
        const QString& path = request.path;
        if (path == u"/json/stations/search") return json(search(request.query));
        if (path == u"/json/countries") {
            QMap<QString, int> counts;
            for (const QJsonObject& s : stations) counts[s.value(u"countrycode").toString()] += 1;
            QJsonArray data;
            for (auto it = counts.cbegin(); it != counts.cend(); ++it) {
                QString name = it.key();
                for (const auto& [code, country] : kCountries) {
                    if (it.key() == QLatin1StringView(code)) name = QString::fromLatin1(country);
                }
                data.append(QJsonObject{{QStringLiteral("name"), name},
                                        {QStringLiteral("iso_3166_1"), it.key()},
                                        {QStringLiteral("stationcount"), it.value()}});
            }
            data.append(QJsonObject{{QStringLiteral("name"), QStringLiteral("Nowhere")},
                                    {QStringLiteral("iso_3166_1"), QString()},
                                    {QStringLiteral("stationcount"), 5}});   // neispravno, preskače se
            return json(data);
        }
        if (path == u"/json/tags") {
            QMap<QString, int> counts;
            for (const QJsonObject& s : stations) {
                for (const QString& tag : s.value(u"tags").toString().split(u',')) counts[tag] += 1;
            }
            QList<std::pair<QString, int>> sorted(counts.keyValueBegin(), counts.keyValueEnd());
            std::stable_sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
            QJsonArray data;
            const int limit = request.query.value(QStringLiteral("limit"), QStringLiteral("100")).toInt();
            for (int i = 0; i < std::min<int>(limit, static_cast<int>(sorted.size())); ++i) {
                data.append(QJsonObject{{QStringLiteral("name"), sorted.at(i).first},
                                        {QStringLiteral("stationcount"), sorted.at(i).second}});
            }
            return json(data);
        }
        if (path.startsWith(QStringLiteral("/json/url/"))) {
            const QString uuid = path.section(u'/', -1);
            clicks.append(uuid);
            return json(QJsonObject{{QStringLiteral("ok"), true}, {QStringLiteral("stationuuid"), uuid}});
        }
        if (path.startsWith(QStringLiteral("/favicon/")) && !faviconPng.isEmpty()) return {200, faviconPng, "image/png", {}};
        return {404, "not found", "text/plain", {}};
    }

    QJsonArray search(const QHash<QString, QString>& q) const {
        QList<QJsonObject> result = stations;
        auto keep = [&result](const std::function<bool(const QJsonObject&)>& predicate) {
            QList<QJsonObject> kept;
            for (const QJsonObject& s : result) {
                if (predicate(s)) kept.append(s);
            }
            result = kept;
        };
        if (!q.value(QStringLiteral("name")).isEmpty()) {
            keep([&](const QJsonObject& s) { return s.value(u"name").toString().toLower().contains(q.value(QStringLiteral("name")).toLower()); });
        }
        if (!q.value(QStringLiteral("tag")).isEmpty()) {
            keep([&](const QJsonObject& s) { return s.value(u"tags").toString().toLower().contains(q.value(QStringLiteral("tag")).toLower()); });
        }
        if (!q.value(QStringLiteral("countrycode")).isEmpty()) {
            keep([&](const QJsonObject& s) { return s.value(u"countrycode").toString() == q.value(QStringLiteral("countrycode")).toUpper(); });
        }
        if (!q.value(QStringLiteral("codec")).isEmpty()) {
            keep([&](const QJsonObject& s) { return s.value(u"codec").toString().toLower() == q.value(QStringLiteral("codec")).toLower(); });
        }
        if (q.value(QStringLiteral("hidebroken")) == u"true") keep([](const QJsonObject& s) { return s.value(u"lastcheckok").toInt() == 1; });
        const QString order = q.value(QStringLiteral("order"), QStringLiteral("name"));
        const bool reverse = q.value(QStringLiteral("reverse")) == u"true";
        std::stable_sort(result.begin(), result.end(), [&](const QJsonObject& a, const QJsonObject& b) {
            if (order == u"name") {
                const QString x = a.value(u"name").toString().toLower(), y = b.value(u"name").toString().toLower();
                return reverse ? y < x : x < y;
            }
            const double x = a.value(order).toDouble(), y = b.value(order).toDouble();
            return reverse ? y < x : x < y;
        });
        const int offset = q.value(QStringLiteral("offset"), QStringLiteral("0")).toInt();
        const int limit = q.value(QStringLiteral("limit"), QStringLiteral("100000")).toInt();
        QJsonArray out;
        for (int i = offset; i < std::min<int>(offset + limit, static_cast<int>(result.size())); ++i) out.append(result.at(i));
        return out;
    }

    QList<QJsonObject> stations;
    QByteArray faviconPng;
    QStringList clicks;
    FakeHttpServer http;
};

struct ViewAccess : PlaylistView {
    using PlaylistView::dropEvent;
};
struct TabAccess : PlaylistTabBar {
    using PlaylistTabBar::dropEvent;
};

struct Rig {
    Rig(const QString& serverUrl, bool visible = false) {
        touch(tmp.filePath(QStringLiteral("plugin-settings/radio-finder.json")),
              QJsonDocument(QJsonObject{{QStringLiteral("server"), serverUrl}, {QStringLiteral("panel_visible"), visible}}).toJson());
        controller = std::make_unique<PlaybackController>(&engine, nullptr, 20);
        player = std::make_unique<PlaylistPlayer>(controller.get());
        session = std::make_unique<SessionStore>(tmp.filePath(QStringLiteral("session")));
        manager = std::make_unique<PlaylistManager>(QList<PlaylistPtr>{Playlist::create(QStringLiteral("My Music"))});
        MainWindowServices services;
        services.player = player.get();
        services.icons = &icons;
        services.config = &config;
        services.session = session.get();
        services.manager = manager.get();
        services.bus = BusConnection(QStringLiteral("aw-no-bus"));
        window = std::make_unique<MainWindow>(services);
        isolatePluginsFromHost(tmp.filePath(QStringLiteral("plugin-settings")));
        plugins = std::make_unique<PluginManager>(
            PluginHost{window.get(), nullptr, tmp.filePath(QStringLiteral("plugin-data")), tmp.filePath(QStringLiteral("plugin-settings"))},
            &config.plugins, QString());
        window->attachPlugins(plugins.get());
        window->show();
        if (!QTest::qWaitForWindowExposed(window.get())) qWarning("window not exposed");
        plugins->start();
    }
    ~Rig() {
        plugins.reset();
        window.reset();
        controller->shutdown();
    }
    RadioFinderPlugin* plugin() const { return dynamic_cast<RadioFinderPlugin*>(plugins->instance(QStringLiteral("radio-finder"))); }
    RadioFinderPanel* panel() const { return plugin()->panel(); }
    QAction* menuAction() const {
        for (QAction* a : window->pluginsMenu->actions()) {
            if (a->text() == u"Radio Finder") return a;
        }
        return nullptr;
    }
    void showPanel() {
        QAction* action = menuAction();
        QVERIFY(action != nullptr);
        QCOMPARE(action->shortcut().toString(), QStringLiteral("Ctrl+Shift+R"));
        action->trigger();
        QVERIFY(waitUntil([this] { return panel()->model->rowCount() > 0; }, 5000));
    }
    PlaylistPtr playlistNamed(const QString& name) const {
        for (const PlaylistPtr& p : manager->playlists()) {
            if (p->name() == name) return p;
        }
        return nullptr;
    }

    QTemporaryDir tmp;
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

std::unique_ptr<FakeRadioBrowser> serverWithFavicon() {
    auto server = std::make_unique<FakeRadioBrowser>(makeStations(), pngBytes());
    server->stations[0].insert(QStringLiteral("favicon"), server->http.url() + QStringLiteral("/favicon/0.png"));
    return server;
}

QStringList sortedCaseless(QStringList list, bool reverse = false) {
    std::stable_sort(list.begin(), list.end(), [reverse](const QString& a, const QString& b) {
        const int c = QString::compare(a, b, Qt::CaseInsensitive);
        return reverse ? c > 0 : c < 0;
    });
    return list;
}

}  // namespace

class TestRadioFinder : public QObject {
    Q_OBJECT

private slots:
    void cleanup() { QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete); }

    // ---- podaci --------------------------------------------------------------------------------
    void stationParsingIsDefensive() {
        const QJsonObject raw = makeStations(1).first();
        const Station station = *parseStation(raw);
        QCOMPARE(station.uuid, QStringLiteral("uuid-000"));
        QCOMPARE(station.name, QStringLiteral("Jazz Station 000"));
        QCOMPARE(station.url, QStringLiteral("http://stream.example.com/0"));   // url_resolved ima prednost
        QCOMPARE(station.tags, (QStringList{QStringLiteral("jazz"), QStringLiteral("smooth jazz")}));
        QCOMPARE(station.countrycode, QStringLiteral("RS"));
        QCOMPARE(station.formatText(), QStringLiteral("MP3 320k"));
        QVERIFY(station.ok);

        auto with = [&raw](std::initializer_list<std::pair<QString, QJsonValue>> changes) {
            QJsonObject copy = raw;
            for (const auto& [key, value] : changes) copy.insert(key, value);
            return copy;
        };
        QCOMPARE(parseStation(with({{QStringLiteral("url_resolved"), QString()}}))->url, QStringLiteral("http://stream.example.com/0.pls"));
        QVERIFY(!parseStation(with({{QStringLiteral("url_resolved"), QStringLiteral("javascript:alert(1)")},
                                    {QStringLiteral("url"), QStringLiteral("file:///etc/passwd")}})));
        QVERIFY(!parseStation(with({{QStringLiteral("name"), QStringLiteral("   ")}})));
        const Station odd = *parseStation(with({{QStringLiteral("name"), QStringLiteral("  Radio\n  Two ")},
                                                {QStringLiteral("bitrate"), QStringLiteral("96")},
                                                {QStringLiteral("votes"), -5},
                                                {QStringLiteral("codec"), QStringLiteral("unknown")},
                                                {QStringLiteral("tags"), QJsonArray{QStringLiteral("Pop"), QStringLiteral("pop"), QString(), 3}},
                                                {QStringLiteral("lastcheckok"), QStringLiteral("0")},
                                                {QStringLiteral("homepage"), QStringLiteral("ftp://x")}}));
        QCOMPARE(odd.name, QStringLiteral("Radio Two"));
        QCOMPARE(odd.bitrate, 96);
        QCOMPARE(odd.votes, 0);
        QCOMPARE(odd.formatText(), QStringLiteral("96k"));
        QCOMPARE(odd.tags, QStringList{QStringLiteral("pop")});
        QVERIFY(!odd.ok && odd.homepage.isEmpty());
        QCOMPARE(parseStations(QJsonArray{raw, raw, QStringLiteral("junk"), QJsonValue::Null}).size(), 1);
        QVERIFY(parseStations(QJsonObject{{QStringLiteral("not"), QStringLiteral("a list")}}).isEmpty());
        QCOMPARE(groupThousands(1234567), QStringLiteral("1 234 567"));
    }

    void searchQueryParameters() {
        auto asHash = [](const QueryParams& params) {
            QHash<QString, QString> hash;
            for (const auto& [k, v] : params) hash.insert(k, v);
            return hash;
        };
        QCOMPARE(asHash(builtin::SearchQuery{}.params()), (QHash<QString, QString>{{QStringLiteral("order"), QStringLiteral("votes")},
                                                                          {QStringLiteral("reverse"), QStringLiteral("true")},
                                                                          {QStringLiteral("limit"), QStringLiteral("100")},
                                                                          {QStringLiteral("offset"), QStringLiteral("0")},
                                                                          {QStringLiteral("hidebroken"), QStringLiteral("true")}}));
        builtin::SearchQuery query;
        query.name = QStringLiteral(" jazz ");
        query.tag = QStringLiteral("smooth");
        query.countrycode = QStringLiteral("RS");
        query.codec = QStringLiteral("MP3");
        query.order = QStringLiteral("name");
        query.offset = 100;
        query.hideBroken = false;
        const auto params = asHash(query.params());
        QCOMPARE(params.value(QStringLiteral("name")), QStringLiteral("jazz"));
        QCOMPARE(params.value(QStringLiteral("tag")), QStringLiteral("smooth"));
        QCOMPARE(params.value(QStringLiteral("countrycode")), QStringLiteral("RS"));
        QCOMPARE(params.value(QStringLiteral("order")), QStringLiteral("name"));
        QCOMPARE(params.value(QStringLiteral("reverse")), QStringLiteral("false"));
        QCOMPARE(params.value(QStringLiteral("offset")), QStringLiteral("100"));
        QCOMPARE(params.value(QStringLiteral("hidebroken")), QStringLiteral("false"));
        builtin::SearchQuery clicks;
        clicks.order = QStringLiteral("clicks");
        QCOMPARE(asHash(clicks.params()).value(QStringLiteral("order")), QStringLiteral("clickcount"));
        QCOMPARE(encodeQuery({{QStringLiteral("name"), QStringLiteral("rock & roll+")}}), QStringLiteral("name=rock+%26+roll%2B"));
    }

    void countryAndTagLists() {
        const QList<Country> countries = parseCountries(QJsonArray{
            QJsonObject{{QStringLiteral("name"), QStringLiteral("Serbia")}, {QStringLiteral("iso_3166_1"), QStringLiteral("rs")}, {QStringLiteral("stationcount"), 3}},
            QJsonObject{{QStringLiteral("name"), QStringLiteral("Germany")}, {QStringLiteral("iso_3166_1"), QStringLiteral("DE")}, {QStringLiteral("stationcount"), 10}},
            QJsonObject{{QStringLiteral("name"), QStringLiteral("Broken")}, {QStringLiteral("iso_3166_1"), QString()}, {QStringLiteral("stationcount"), 1}},
            QJsonObject{{QStringLiteral("name"), QStringLiteral("Empty")}, {QStringLiteral("iso_3166_1"), QStringLiteral("XX")}, {QStringLiteral("stationcount"), 0}},
        });
        QCOMPARE(countries.size(), 2);
        QCOMPARE(countries.at(0).code, QStringLiteral("DE"));
        QCOMPARE(countries.at(0).stations, 10);
        QCOMPARE(countries.at(1).name, QStringLiteral("Serbia"));
        const QList<Tag> tags = parseTags(QJsonArray{QJsonObject{{QStringLiteral("name"), QStringLiteral("Jazz")}, {QStringLiteral("stationcount"), 5}},
                                                     QJsonObject{{QStringLiteral("name"), QString(50, u'x')}, {QStringLiteral("stationcount"), 1}},
                                                     QStringLiteral("junk")});
        QCOMPARE(tags.size(), 1);
        QCOMPARE(tags.at(0).name, QStringLiteral("jazz"));
        QCOMPARE(tags.at(0).stations, 5);
    }

    void favoritesSurviveRestartAndBrokenFile() {
        QTemporaryDir tmp;
        const Station station = *parseStation(makeStations(1).first());
        const QString path = tmp.filePath(QStringLiteral("favorites.json"));
        Favorites favorites(path);
        favorites.add(station);
        const auto copy = tmp.filePath(QStringLiteral("export.json"));
        favorites.exportFile(copy);
        Favorites imported(tmp.filePath(QStringLiteral("import.json")));
        QCOMPARE(imported.importFile(copy), 1);
        QCOMPARE(imported.importFile(copy), 0);
        QCOMPARE(imported.stations(), favorites.stations());
        touch(copy, "broken");
        QVERIFY_EXCEPTION_THROWN(imported.importFile(copy), std::runtime_error);
        QCOMPARE(imported.size(), 1);
        Favorites again(path);
        QCOMPARE(again.stations(), QList<Station>{station});
        QVERIFY(again.contains(station));
        again.remove(station);
        QCOMPARE(Favorites(path).size(), 0);
        touch(path, "{broken");
        QCOMPARE(Favorites(path).size(), 0);
        QVERIFY(QFileInfo::exists(tmp.filePath(QStringLiteral("favorites.broken.json"))));
        // Fajl koji je napisala Python verzija (asdict ključevi).
        touch(path,
              "{\"schema\": 1, \"stations\": [{\"uuid\": \"u-1\", \"name\": \"Py FM\", \"url\": \"http://py.example/live\", "
              "\"homepage\": \"\", \"favicon\": \"\", \"tags\": [\"jazz\"], \"country\": \"\", \"countrycode\": \"RS\", "
              "\"language\": \"\", \"codec\": \"MP3\", \"bitrate\": 128, \"votes\": 3, \"clicks\": 9, \"ok\": true}]}");
        const QList<Station> fromPython = Favorites(path).stations();
        QCOMPARE(fromPython.size(), 1);
        QCOMPARE(fromPython.at(0).uuid, QStringLiteral("u-1"));
        QCOMPARE(fromPython.at(0).clicks, 9);
        QVERIFY(fromPython.at(0).ok);
    }

    // ---- plugin u prozoru ----------------------------------------------------------------------
    void noNetworkUntilPanelIsOpened() {
        auto server = serverWithFavicon();
        Rig rig(server->http.url());
        QTest::qWait(300);
        QVERIFY(server->http.requests.isEmpty());
        QVERIFY(!rig.plugin()->dock()->isVisible());
        rig.showPanel();
        QSet<QString> paths;
        for (const HttpRequest& r : server->http.requests) {
            if (r.path.startsWith(QStringLiteral("/json/"))) paths.insert(r.path);
        }
        QCOMPARE(paths, (QSet<QString>{QStringLiteral("/json/countries"), QStringLiteral("/json/tags"), QStringLiteral("/json/stations/search")}));
        for (const HttpRequest& r : server->http.requests) {
            QVERIFY(r.headers.value(QStringLiteral("user-agent")).startsWith(QStringLiteral("AudioWaveNext/")));
        }
        QCOMPARE(rig.panel()->status->text(), QStringLiteral("Top 100 stations"));
        QCOMPARE(rig.panel()->names().mid(0, 2), (QStringList{QStringLiteral("Jazz Station 000"), QStringLiteral("Rock Radio 001")}));
        QVERIFY(!rig.panel()->names().contains(QStringLiteral("Rock Radio 007")));   // stanica koja ne radi je skrivena
        QVERIFY(waitUntil([&] { return rig.panel()->country->count() == 5; }, 3000));   // „All countries“ + 4
        QCOMPARE(rig.panel()->country->itemText(1), QStringLiteral("Germany (33)"));
        QVERIFY(rig.panel()->genre->findText(QStringLiteral("jazz")) >= 0);
        QVERIFY(rig.panel()->search->hasFocus());
    }

    void searchFiltersAndSorting() {
        FakeRadioBrowser server;
        Rig rig(server.http.url());
        rig.showPanel();
        RadioFinderPanel* panel = rig.panel();
        panel->search->setText(QStringLiteral("rock"));
        QVERIFY(waitUntil([&] {
            const QStringList names = panel->names();
            return !names.isEmpty() && std::all_of(names.begin(), names.end(), [](const QString& n) { return n.startsWith(QStringLiteral("Rock")); });
        }, 3000));
        QCOMPARE(server.searches().last().value(QStringLiteral("name")), QStringLiteral("rock"));

        panel->country->setCurrentIndex(panel->country->findData(QStringLiteral("DE")));
        QVERIFY(waitUntil([&] { return server.searches().last().value(QStringLiteral("countrycode")) == u"DE"; }, 3000));
        QVERIFY(waitUntil([&] {
            if (panel->model->rowCount() == 0) return false;
            for (int r = 0; r < panel->model->rowCount(); ++r) {
                if (panel->model->item(r, 1)->text() != u"DE") return false;
            }
            return true;
        }, 3000));
        panel->codec->setCurrentIndex(panel->codec->findData(QStringLiteral("AAC")));
        QVERIFY(waitUntil([&] { return server.searches().last().value(QStringLiteral("codec")) == u"AAC"; }, 3000));
        panel->sort->setCurrentIndex(panel->sort->findData(QStringLiteral("name")));
        QVERIFY(waitUntil([&] { return server.searches().last().value(QStringLiteral("order")) == u"name"; }, 3000));
        QCOMPARE(server.searches().last().value(QStringLiteral("reverse")), QStringLiteral("false"));

        panel->search->setText(QStringLiteral("nothing like this"));
        QVERIFY(waitUntil([&] { return panel->status->text().startsWith(QStringLiteral("No stations found")); }, 3000));
        QCOMPARE(panel->model->rowCount(), 0);
        QVERIFY(!panel->playButton->isEnabled());
    }

    void loadMorePages() {
        FakeRadioBrowser server;
        Rig rig(server.http.url());
        rig.showPanel();
        RadioFinderPanel* panel = rig.panel();
        QCOMPARE(panel->model->rowCount(), 100);
        QVERIFY(panel->moreButton->isVisible());
        panel->moreButton->click();
        QVERIFY(waitUntil([&] { return panel->model->rowCount() == 129; }, 3000));   // 130 − 1 neispravna
        QCOMPARE(server.searches().last().value(QStringLiteral("offset")), QStringLiteral("100"));
        QVERIFY(!panel->moreButton->isVisible());
        const QStringList names = panel->names();
        QCOMPARE(QSet<QString>(names.begin(), names.end()).size(), 129);
    }

    void playStationUsesRadioPlaylistWithoutDuplicates() {
        FakeRadioBrowser server;
        Rig rig(server.http.url());
        rig.showPanel();
        RadioFinderPanel* panel = rig.panel();
        panel->view->setCurrentIndex(panel->model->index(1, 0));
        panel->playButton->click();
        const PlaylistPtr radio = rig.playlistNamed(QStringLiteral("Radio"));
        QVERIFY(radio);
        QCOMPARE(rig.manager->active()->name(), QStringLiteral("My Music"));   // prikaz se ne menja
        QCOMPARE(radio->size(), 1);
        QCOMPARE(radio->at(0).track->displayTitle(), QStringLiteral("Rock Radio 001"));
        QCOMPARE(rig.engine.lastCall(QStringLiteral("open"))->args.at(0).toString(), QStringLiteral("http://stream.example.com/1"));
        QVERIFY(waitUntil([&] { return server.clicks == QStringList{QStringLiteral("uuid-001")}; }, 3000));
        QVERIFY(panel->model->item(1, 0)->font().bold());   // stanica koja svira
        QVERIFY(!panel->model->item(0, 0)->font().bold());
        emit panel->view->stationActivated(panel->stationAt(1));
        QCOMPARE(radio->size(), 1);   // ista stanica: bez duplikata
        QCOMPARE(rig.window->statusBar()->currentMessage(), QStringLiteral("Playing Rock Radio 001"));

        panel->view->setCurrentIndex(panel->model->index(2, 0));
        panel->addButton->click();
        QCOMPARE(rig.window->playlist()->size(), 1);
        QCOMPARE(rig.window->playlist()->at(0).track->displayTitle(), QStringLiteral("Jazz Station 002"));
        QCOMPARE(rig.window->statusBar()->currentMessage(), QStringLiteral("Added Jazz Station 002 to “My Music”"));
        rig.window->playlist()->undo();
        QCOMPARE(rig.window->playlist()->size(), 0);
    }

    void favoritesTabAndPersistence() {
        FakeRadioBrowser server;
        Rig rig(server.http.url());
        rig.showPanel();
        RadioFinderPanel* panel = rig.panel();
        panel->view->setCurrentIndex(panel->model->index(3, 0));
        panel->favoriteButton->click();
        QVERIFY(panel->favoriteButton->isChecked());
        QCOMPARE(panel->favoriteButton->toolTip(), QStringLiteral("Remove from Favorites"));
        panel->view->setCurrentIndex(panel->model->index(4, 0));
        panel->favoriteButton->click();
        QCOMPARE(panel->tabs->tabText(1), QStringLiteral("Favorites (2)"));
        const QJsonObject saved =
            QJsonDocument::fromJson(readText(rig.tmp.filePath(QStringLiteral("plugin-data/radio-finder/favorites.json"))).toUtf8()).object();
        QStringList savedNames;
        for (const QJsonValue& s : saved.value(u"stations").toArray()) savedNames.append(s.toObject().value(u"name").toString());
        QCOMPARE(savedNames, (QStringList{QStringLiteral("Rock Radio 003"), QStringLiteral("Jazz Station 004")}));

        const qsizetype before = server.http.requests.size();
        panel->tabs->setCurrentIndex(1);
        QCOMPARE(panel->names(), (QStringList{QStringLiteral("Jazz Station 004"), QStringLiteral("Rock Radio 003")}));
        QVERIFY(!panel->filters->isEnabled());
        panel->search->setText(QStringLiteral("rock"));
        QCOMPARE(panel->names(), QStringList{QStringLiteral("Rock Radio 003")});
        QCOMPARE(panel->status->text(), QStringLiteral("1 of 2 favorites"));
        QTest::qWait(600);
        QCOMPARE(server.http.requests.size(), before);   // omiljene ne idu na mrežu

        rig.plugins->setEnabled(QStringLiteral("radio-finder"), false);
        rig.plugins->setEnabled(QStringLiteral("radio-finder"), true);
        QCOMPARE(rig.plugin()->favorites()->size(), 2);
    }

    void serverErrorAndRetry() {
        FakeRadioBrowser server;
        server.http.fail = 3;
        Rig rig(server.http.url());
        rig.menuAction()->trigger();
        RadioFinderPanel* panel = rig.panel();
        QVERIFY(waitUntil([&] { return panel->status->text().startsWith(QStringLiteral("Cannot reach Radio Browser")); }, 5000));
        QVERIFY(panel->retryButton->isVisible());
        panel->retryButton->click();
        QVERIFY(waitUntil([&] { return panel->model->rowCount() == 100; }, 5000));
        QVERIFY(!panel->retryButton->isVisible());
        QVERIFY(waitUntil([&] { return panel->country->count() == 5; }, 3000));   // Retry ponovo traži i liste
    }

    void faviconIsLoaded() {
        auto server = serverWithFavicon();
        Rig rig(server->http.url());
        rig.showPanel();
        QVERIFY(waitUntil([&] {
            return std::any_of(server->http.requests.begin(), server->http.requests.end(),
                               [](const HttpRequest& r) { return r.path == u"/favicon/0.png"; });
        }, 3000));
        FaviconLoader* loader = rig.plugin()->favicons();
        const QString url = server->http.url() + QStringLiteral("/favicon/0.png");
        QVERIFY(waitUntil([&] { return !loader->icon(url).isNull(); }, 3000));
        QCOMPARE(rig.panel()->model->item(0, 0)->icon().cacheKey(), loader->icon(url).cacheKey());

        // Puštena stanica nosi logotip i u plejlistu (radio tab).
        rig.panel()->view->setCurrentIndex(rig.panel()->model->index(0, 0));
        rig.panel()->playButton->click();
        const PlaylistPtr radio = rig.playlistNamed(QStringLiteral("Radio"));
        QVERIFY(radio);
        const QString stream = radio->at(0).track->uri;
        QCOMPARE(rig.window->stationIcons()->iconUrl(stream), url);
        QVERIFY(waitUntil([&] { return !rig.window->stationIcons()->icon(stream).isNull(); }, 3000));
        PlaylistArea* area = rig.window->area;
        PlaylistModel* model = area->modelFor(radio);
        QVERIFY(!model->data(model->index(0, 1), kStationIconRole).value<QIcon>().isNull());
        for (int i = 0; i < area->tabBar->count(); ++i) {
            if (area->tabBar->tabText(i).startsWith(QStringLiteral("Radio"))) QVERIFY(area->tabBar->isRadioTab(i));
        }
    }

    void disablingDuringRequestIsSafe() {
        FakeRadioBrowser server;
        server.http.delayMs = 400;
        Rig rig(server.http.url());
        rig.menuAction()->trigger();
        QTest::qWait(50);
        QVERIFY(rig.plugins->setEnabled(QStringLiteral("radio-finder"), false));
        QTest::qWait(700);   // odgovori stižu posle gašenja
        QCOMPARE(rig.plugins->record(QStringLiteral("radio-finder"))->lastError, QString());
        QVERIFY(rig.menuAction() == nullptr);
    }

    void panelVisibilityIsRemembered() {
        FakeRadioBrowser server;
        Rig rig(server.http.url());
        rig.showPanel();
        rig.plugins->setEnabled(QStringLiteral("radio-finder"), false);
        const QJsonObject saved =
            QJsonDocument::fromJson(readText(rig.tmp.filePath(QStringLiteral("plugin-settings/radio-finder.json"))).toUtf8()).object();
        QCOMPARE(saved.value(u"panel_visible").toBool(), true);
        // Uključen ponovo: panel je odmah otvoren i lista se učitava posle prikaza.
        rig.plugins->setEnabled(QStringLiteral("radio-finder"), true);
        QVERIFY(rig.plugin()->dock()->isVisible());
        QVERIFY(waitUntil([&] { return rig.panel()->model->rowCount() > 0; }, 5000));
    }

    void resultsAdaptToWidth() {
        ResultsView view({});
        QStandardItemModel model(1, 5);
        view.setModel(&model);
        const int unit = view.fontMetrics().averageCharWidth();
        view.resize(35 * unit, 200);
        view.show();
        QTRY_VERIFY(view.isColumnHidden(4));
        QVERIFY(view.isColumnHidden(2));
        QVERIFY(view.isColumnHidden(3));
        QVERIFY(!view.isColumnHidden(0));
        QVERIFY(!view.isColumnHidden(1));
        view.resize(44 * unit + 85, 200);
        QTRY_VERIFY(!view.isColumnHidden(3));
        QVERIFY(view.isColumnHidden(2));
        view.resize(70 * unit + 150, 200);
        QTRY_VERIFY(!view.isColumnHidden(4));
        QVERIFY(!view.isColumnHidden(2));
    }

    void columnsResizeAndHeaderSorting() {
        FakeRadioBrowser server;
        Rig rig(server.http.url());
        rig.showPanel();
        RadioFinderPanel* panel = rig.panel();
        QHeaderView* header = panel->view->header();
        for (int c = 0; c < 5; ++c) QCOMPARE(header->sectionResizeMode(c), QHeaderView::Interactive);
        header->resizeSection(0, 40);
        emit header->sectionHandleDoubleClicked(0);   // dvoklik na ivicu: po sadržaju
        QVERIFY(header->sectionSize(0) > 100);

        const QStringList serverOrder = panel->names();
        emit header->sectionClicked(0);   // Station: A→Z
        QCOMPARE(panel->names(), sortedCaseless(serverOrder));
        QVERIFY(header->isSortIndicatorShown() && header->sortIndicatorOrder() == Qt::AscendingOrder);
        emit header->sectionClicked(0);   // Z→A
        QCOMPARE(panel->names(), sortedCaseless(serverOrder, true));
        emit header->sectionClicked(0);   // nazad na redosled servera
        QCOMPARE(panel->names(), serverOrder);
        QVERIFY(!header->isSortIndicatorShown());

        emit header->sectionClicked(4);   // Votes: najviše prvo
        QList<int> votes;
        for (int r = 0; r < panel->model->rowCount(); ++r) votes.append(panel->stationAt(r).votes);
        QVERIFY(std::is_sorted(votes.begin(), votes.end(), std::greater<>()));
        auto countries = [panel] {
            QStringList out;
            for (int r = 0; r < panel->model->rowCount(); ++r) out.append(panel->model->item(r, 1)->text());
            return out;
        };
        emit header->sectionClicked(1);   // Country
        QStringList list = countries();
        QVERIFY(std::is_sorted(list.begin(), list.end()));
        panel->moreButton->click();   // nove stanice ulaze u isti poredak
        QVERIFY(waitUntil([&] { return panel->model->rowCount() == 129; }, 3000));
        list = countries();
        QVERIFY(std::is_sorted(list.begin(), list.end()));
    }

    void stationInfo() {
        FakeRadioBrowser server;
        Rig rig(server.http.url());
        rig.showPanel();
        RadioFinderPanel* panel = rig.panel();
        const Station station = panel->stationAt(1);
        auto rowsOf = [&rig, &station] {
            QHash<QString, QString> rows;
            const std::unique_ptr<StationInfoDialog> dialog = rig.plugin()->stationInfo(station);
            for (const InfoRow& row : dialog->rows) rows.insert(row.section + u'/' + row.label, row.value);
            return rows;
        };
        QHash<QString, QString> rows = rowsOf();
        QCOMPARE(rows.value(QStringLiteral("Station/Name")), QStringLiteral("Rock Radio 001"));
        QCOMPARE(rows.value(QStringLiteral("Station/Country")), QStringLiteral("Germany (DE)"));
        QCOMPARE(rows.value(QStringLiteral("Station/Genres")), QStringLiteral("rock, classic rock"));
        QCOMPARE(rows.value(QStringLiteral("Stream/URL")), QStringLiteral("http://stream.example.com/1"));
        QCOMPARE(rows.value(QStringLiteral("Stream/Last check")), QStringLiteral("OK"));
        QVERIFY(!rows.contains(QStringLiteral("Playing now/Decoded as")));   // ne svira

        emit panel->playRequested(station);
        const quint64 request = rig.engine.lastCall(QStringLiteral("open"))->args.at(1).toULongLong();
        rig.engine.startTrack(request, station.url, -1);
        rig.controller->poll();
        rig.engine.push(EventType::StreamTitle, request, 0, QStringLiteral("Band - Song"));
        rig.controller->poll();
        rows = rowsOf();
        QCOMPARE(rows.value(QStringLiteral("Playing now/Song")), QStringLiteral("Band - Song"));
        QVERIFY2(rows.value(QStringLiteral("Playing now/Decoded as")).startsWith(QStringLiteral("FLAC")),
                 qUtf8Printable(rows.value(QStringLiteral("Playing now/Decoded as"))));   // lažni engine javlja FLAC
        // Desni klik → Station Info… otvara dijalog (exec zamenjen u testu).
        bool shown = false;
        rig.plugin()->exec = [&shown](QDialog* dialog) { shown = dialog->objectName() == u"stationInfoDialog"; };
        emit panel->infoRequested(station);
        QVERIFY(shown);
    }

    void dragStationsIntoPlaylistAndTab() {
        FakeRadioBrowser server;
        Rig rig(server.http.url());
        rig.showPanel();
        RadioFinderPanel* panel = rig.panel();
        ResultsView* view = panel->view;
        QVERIFY(view->dragEnabled() && view->selectionMode() == QAbstractItemView::ExtendedSelection);
        view->selectionModel()->clearSelection();
        for (int row : {0, 2}) view->selectionModel()->select(panel->model->index(row, 0), QItemSelectionModel::Select | QItemSelectionModel::Rows);
        const QList<Station> stations = view->selectedStations();
        QCOMPARE(stations.size(), 2);
        QCOMPARE(stations.at(0).name, panel->names().at(0));
        QCOMPARE(stations.at(1).name, panel->names().at(2));
        plugin::Context& ctx = *rig.plugins->record(QStringLiteral("radio-finder"))->context;
        std::unique_ptr<QMimeData> mime(ctx.trackDragData({{stations.at(0).url, stations.at(0).name, {}, {}, {}},
                                                           {stations.at(1).url, stations.at(1).name, {}, {}, {}}}));
        QCOMPARE(mime->text(), stations.at(0).url + u'\n' + stations.at(1).url);   // u polje za unos ide URL
        const std::optional<QList<DraggedTrack>> decoded = decodeTracks(mime.get());
        QVERIFY(decoded && decoded->size() == 2 && decoded->at(1).title == stations.at(1).name);

        PlaylistPtr playlist = rig.window->playlist();
        playlist->addTracks({track(QStringLiteral("/music/a.flac"), QStringLiteral("A")), track(QStringLiteral("/music/b.flac"), QStringLiteral("B"))});
        PlaylistView* target = rig.window->view();
        const QRect rect = target->visualRect(target->model()->index(1, static_cast<int>(Column::Title)));
        QDropEvent event(QPointF(rect.center().x(), rect.top() + 2), Qt::CopyAction, mime.get(), Qt::LeftButton, Qt::NoModifier);
        void (PlaylistView::*viewDrop)(QDropEvent*) = &ViewAccess::dropEvent;
        (target->*viewDrop)(&event);
        QStringList titlesNow;
        for (const PlaylistEntry& e : playlist->entries()) titlesNow.append(e.track->title);
        QCOMPARE(titlesNow, (QStringList{QStringLiteral("A"), stations.at(0).name, stations.at(1).name, QStringLiteral("B")}));
        QCOMPARE(playlist->at(1).track->uri, stations.at(0).url);
        QVERIFY(playlist->at(1).track->isStream());
        const QList<int> selected = target->selectedEntryIds();
        QCOMPARE(QSet<int>(selected.begin(), selected.end()), (QSet<int>{playlist->at(1).entryId, playlist->at(2).entryId}));
        playlist->undo();   // jedan korak za undo
        QCOMPARE(playlist->size(), 2);

        const PlaylistPtr radio = rig.manager->add(Playlist::create(QStringLiteral("Radio")), std::nullopt, false);   // drugi tab
        PlaylistTabBar* bar = rig.window->area->tabBar;
        const int index = static_cast<int>(rig.manager->playlists().indexOf(radio));
        QDropEvent tabEvent(QPointF(bar->tabRect(index).center()), Qt::CopyAction, mime.get(), Qt::LeftButton, Qt::NoModifier);
        void (PlaylistTabBar::*tabDrop)(QDropEvent*) = &TabAccess::dropEvent;
        (bar->*tabDrop)(&tabEvent);
        QCOMPARE(radio->size(), 2);
        QCOMPARE(radio->at(0).track->title, stations.at(0).name);

        QMimeData bad;
        bad.setData(kTracksMime, "[{\"uri\": 5}, \"x\", {\"uri\": \" \"}]");
        QVERIFY(!decodeTracks(&bad));
        bad.setData(kTracksMime, "{not json");
        QVERIFY(!decodeTracks(&bad));
    }

    void settingsWidget() {
        FakeRadioBrowser server;
        Rig rig(server.http.url());
        std::unique_ptr<QWidget> widget(rig.plugin()->createSettingsWidget(nullptr));
        widget->findChild<QLineEdit*>(QStringLiteral("playlist"))->setText(QStringLiteral("  Stations "));
        widget->findChild<QCheckBox*>(QStringLiteral("hideBroken"))->setChecked(false);
        auto* address = widget->findChild<QLineEdit*>(QStringLiteral("server"));
        address->setText(QStringLiteral("radio.example.org"));
        emit address->editingFinished();
        plugin::Settings& settings = rig.plugins->record(QStringLiteral("radio-finder"))->context->settings();
        QCOMPARE(settings.stringValue(QStringLiteral("playlist")), QStringLiteral("Stations"));
        QCOMPARE(settings.boolValue(QStringLiteral("hide_broken"), true), false);
        QCOMPARE(rig.plugin()->client()->server(), QStringLiteral("https://radio.example.org"));
        QCOMPARE(rig.panel()->currentQuery().hideBroken, false);
    }
};

QTEST_MAIN(TestRadioFinder)
#include "test_radio_finder.moc"
