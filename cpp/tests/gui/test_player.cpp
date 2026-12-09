// cpp/tests/gui/test_player.cpp
// Delovi plejera i dijalozi: progress bar, jačina zvuka, tekstovi pesme, omot, Track Info, prečice
// (prevod tests/test_gui.py, tests/test_track_info.py i GUI delova tests/test_metadata.py).
#include <atomic>

#include <QApplication>
#include <QThread>
#include <QBuffer>
#include <QMenuBar>
#include <QLabel>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QWheelEvent>

#include "dialogs/playlist_dialogs.h"
#include "dialogs/shortcuts_dialog.h"
#include "dialogs/track_info_dialog.h"
#include "gui_support.h"
#include "icons.h"
#include "player/cover_art.h"
#include "player/seek_slider.h"
#include "util/time_format.h"
#include "player/track_text.h"
#include "player/volume_control.h"
#include "playlist/playlist_mime.h"
#include "test_support.h"
#include "tray/win_tray_wheel.h"

using namespace aw;
using namespace aw::test;

namespace {

void click(QWidget* widget, double fraction) {
    QTest::mouseClick(widget, Qt::LeftButton, Qt::NoModifier,
                      QPoint(static_cast<int>(widget->width() * fraction), widget->height() / 2));
}

EngineTrackInfo info(const QString& uri, const QString& title = {}, const QString& artist = {}, const QString& album = {}) {
    return EngineTrackInfo{1, uri, 1000, true, StreamFormat{}, TrackTags{title, artist, album, {}}, {}, {}, {}};
}

QByteArray pngBytes(const QColor& color) {
    QImage image(400, 300, QImage::Format_RGB32);
    image.fill(color);
    QByteArray data;
    QBuffer buffer(&data);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return data;
}

QHash<QPair<QString, QString>, QString> rowsDict(const QList<InfoRow>& rows) {
    QHash<QPair<QString, QString>, QString> out;
    for (const InfoRow& r : rows) out.insert({r.section, r.label}, r.value);
    return out;
}

QPair<QString, QString> key(const char* section, const char* label) {
    return {QString::fromUtf8(section), QString::fromUtf8(label)};
}

}  // namespace

class TestPlayer : public QObject {
    Q_OBJECT

private slots:
    // ---- SeekSlider -----------------------------------------------------------------
    void clickOnSeekSliderSeeksToThatPosition() {
        SeekSlider slider;
        slider.resize(400, 24);
        slider.show();
        QVERIFY(QTest::qWaitForWindowExposed(&slider));
        slider.setDuration(100'000, true);
        for (double fraction : {0.25, 0.75}) {
            QSignalSpy spy(&slider, &SeekSlider::seekRequested);
            click(&slider, fraction);
            QCOMPARE(spy.count(), 1);
            QVERIFY(std::abs(spy.at(0).at(0).toLongLong() - fraction * 100'000) < 3'000);
        }
    }

    // Vreme ispod miša: deo prozora (ne poseban prozor kao QToolTip), iznad trake, miš prolazi kroz
    // njega, pa prati miš jednako glatko sleva nadesno i zdesna nalevo.
    void seekTimeBubbleFollowsTheMouseBothWays() {
        QWidget host;
        host.resize(600, 200);
        auto* slider = new SeekSlider(&host);
        slider->setGeometry(50, 120, 500, SeekSlider::kClassicHeight);
        host.show();
        QVERIFY(QTest::qWaitForWindowExposed(&host));
        slider->setDuration(200'000, true);
        QVERIFY(slider->timeBubble() == nullptr);
        const auto check = [&](int x) {
            QTest::mouseMove(slider, QPoint(x, 10));
            QLabel* bubble = slider->timeBubble();
            QVERIFY(bubble != nullptr && bubble->isVisible());
            QCOMPARE(bubble->parentWidget(), &host);
            QVERIFY(!bubble->isWindow());
            QVERIFY(bubble->testAttribute(Qt::WA_TransparentForMouseEvents));
            QCOMPARE(bubble->text(), formatMs(slider->valueAt(x)));
            const QRect box = bubble->geometry();
            const QPoint cursor = slider->mapTo(&host, QPoint(x, 10));
            QVERIFY2(!box.contains(cursor), qPrintable(QStringLiteral("x=%1").arg(x)));   // miš nikad nije na oblačiću
            QVERIFY(box.bottom() < slider->y());                                       // iznad trake
            QVERIFY(box.left() >= 0 && box.right() < host.width());
            if (x > 40 && x < 460) QVERIFY(std::abs(box.center().x() - cursor.x()) <= 2);   // centriran na mišu
        };
        for (int x = 5; x <= 495; x += 35) check(x);    // sleva nadesno
        for (int x = 495; x >= 5; x -= 35) check(x);    // zdesna nalevo
        QEvent leave(QEvent::Leave);
        QApplication::sendEvent(slider, &leave);
        QVERIFY(!slider->timeBubble()->isVisible());
        check(250);
        slider->setDuration(-1, false);   // pesma stala: nema vremena
        QVERIFY(!slider->timeBubble()->isVisible());
    }

    void seekSliderDisabledForUnseekableSource() {
        SeekSlider slider;
        slider.resize(400, 24);
        slider.show();
        QVERIFY(QTest::qWaitForWindowExposed(&slider));
        slider.setDuration(-1, false);
        QVERIFY(!slider.isEnabled());
        QSignalSpy spy(&slider, &SeekSlider::seekRequested);
        click(&slider, 0.5);
        QCOMPARE(spy.count(), 0);
    }

    void positionUpdatesIgnoredWhileDragging() {
        SeekSlider slider;
        slider.resize(400, 24);
        slider.show();
        QVERIFY(QTest::qWaitForWindowExposed(&slider));
        slider.setDuration(100'000, true);
        QTest::mousePress(&slider, Qt::LeftButton, Qt::NoModifier, QPoint(200, 12));
        const int pressed = slider.value();
        slider.setPosition(5);
        QCOMPARE(slider.value(), pressed);
        QTest::mouseRelease(&slider, Qt::LeftButton, Qt::NoModifier, QPoint(200, 12));
        slider.setPosition(5);
        QCOMPARE(slider.value(), 5);
    }

    // Klasičan izgled: traka sa gradijentom i ručicom koja pulsira dok muzika svira.
    void seekKnobPulsesOnlyWhilePlaying() {
        SeekSlider slider;
        slider.resize(400, SeekSlider::kClassicHeight);
        slider.show();
        QVERIFY(QTest::qWaitForWindowExposed(&slider));
        slider.setDuration(100'000, true);
        slider.setPosition(50'000);
        QVERIFY(!slider.glowing());
        slider.setPlaying(true);
        QVERIFY(slider.glowing());
        QVERIFY(slider.glow() >= 0.0 && slider.glow() <= 1.0);
        slider.setPlaying(false);
        QVERIFY(!slider.glowing());   // pauza: nema animacije
        slider.setPlaying(true);
        slider.hide();
        QVERIFY(!slider.glowing());   // skriven prozor ne troši procesor
        slider.show();
        QVERIFY(slider.glowing());
        slider.setLive(true);
        QVERIFY(!slider.glowing());   // radio nema poziciju
    }

    void seekBarUsesThemeColors() {
        SeekSlider slider;
        slider.resize(400, SeekSlider::kClassicHeight);
        slider.show();
        QVERIFY(QTest::qWaitForWindowExposed(&slider));
        slider.setDuration(100'000, true);
        slider.setPosition(80'000);
        const QColor fill(QStringLiteral("#ff2050"));
        slider.setColors(SeekColors{fill, fill, QColor(QStringLiteral("#203040")), Qt::white, Qt::red, Qt::blue, fill});
        QCOMPARE(slider.colors().fillTo, fill);
        const QImage image = slider.grab().toImage();
        const int y = image.height() / 2;
        const auto near = [](const QColor& a, const QColor& b) {
            return std::abs(a.red() - b.red()) + std::abs(a.green() - b.green()) + std::abs(a.blue() - b.blue()) < 40;
        };
        QVERIFY(near(image.pixelColor(image.width() / 4, y), fill));                       // odsvirano
        QVERIFY(near(image.pixelColor(image.width() * 95 / 100, y), QColor(QStringLiteral("#203040"))));   // ostatak
        // Klik pretvara x u poziciju linearno po traci (ručica ne izlazi iz widgeta).
        QVERIFY(std::abs(slider.valueAt(slider.width() / 2.0) - 50'000) < 1'000);
        QCOMPARE(slider.valueAt(0), 0);
        QCOMPARE(slider.valueAt(slider.width()), 100'000);
        slider.setColors(std::nullopt);   // bez boja teme: boje iz palete
        QCOMPARE(slider.colors().fillTo, slider.palette().color(QPalette::Link));
    }

    void volumeBarShowsPercentAndFollowsTheMouse() {
        VolumeControl volume([](const QString&) { return QIcon(); });
        volume.show();
        QVERIFY(QTest::qWaitForWindowExposed(&volume));
        QSignalSpy spy(&volume, &VolumeControl::volumeChanged);
        volume.setVolume(0.7);
        QCOMPARE(volume.percentLabel->text(), QStringLiteral("70%"));
        QCOMPARE(spy.count(), 0);   // setVolume ne emituje
        click(volume.slider, 0.25);
        QVERIFY(std::abs(volume.slider->value() - 25) <= 1);
        QCOMPARE(spy.count(), 1);
        QCOMPARE(volume.percentLabel->text(), QStringLiteral("%1%").arg(volume.slider->value()));
        volume.setMuted(true);
        QCOMPARE(volume.percentLabel->text(), QStringLiteral("Mute"));
        QVERIFY(!volume.slider->breathing());
        volume.setPlaying(true);
        QVERIFY(volume.slider->breathing());   // gradijent „diše“ dok muzika svira
        volume.setPlaying(false);
        QVERIFY(!volume.slider->breathing());
    }

    void wheelDoesNotSeek() {
        SeekSlider slider;
        slider.resize(400, 24);
        slider.setDuration(100'000, true);
        slider.setPosition(50'000);
        QWheelEvent wheel(QPointF(200, 12), QPointF(200, 12), {}, QPoint(0, 120), Qt::NoButton, Qt::NoModifier,
                          Qt::NoScrollPhase, false);
        QApplication::sendEvent(&slider, &wheel);
        QCOMPARE(slider.value(), 50'000);
    }

    // ---- jačina zvuka ------------------------------------------------------------------
    void volumeControlWheelAndMute() {
        QStringList icons;
        VolumeControl control([&icons](const QString& name) {
            icons.append(name);
            return QIcon();
        });
        QSignalSpy volume(&control, &VolumeControl::volumeChanged);
        control.setVolume(0.5);
        QCOMPARE(control.slider->value(), 50);
        QCOMPARE(volume.count(), 0);   // postavljanje spolja ne emituje
        QCOMPARE(icons.last(), QStringLiteral("volume"));
        auto wheel = [&control](int delta) {
            QWheelEvent event(QPointF(5, 5), QPointF(5, 5), {}, QPoint(0, delta), Qt::NoButton, Qt::NoModifier,
                              Qt::NoScrollPhase, false);
            QApplication::sendEvent(&control, &event);
        };
        wheel(120);
        QCOMPARE(control.slider->value(), 55);
        QCOMPARE(volume.last().at(0).toDouble(), 0.55);
        wheel(-60);   // pola zuba (touchpad): još ništa
        QCOMPARE(control.slider->value(), 55);
        wheel(-60);
        QCOMPARE(control.slider->value(), 50);
        wheel(-60);
        wheel(60);    // gore i dole se poništavaju
        QCOMPARE(control.slider->value(), 50);
        control.slider->setValue(10);
        QCOMPARE(icons.last(), QStringLiteral("volume-low"));
        QSignalSpy mute(&control, &VolumeControl::muteToggled);
        control.muteButton->click();
        QCOMPARE(mute.count(), 1);
        QCOMPARE(icons.last(), QStringLiteral("volume-mute"));
        QCOMPARE(control.muteButton->toolTip(), QStringLiteral("Unmute (M)"));
    }

    // ---- tekstovi --------------------------------------------------------------------
    void displayTextsFallBackToFileName() {
        const EngineTrackInfo file = info(QStringLiteral("/music/Artist/Album/01 Intro.flac"));
        QCOMPARE(displayTitle(file), QStringLiteral("01 Intro"));
        QCOMPARE(displaySubtitle(file), QStringLiteral("Album"));
        const EngineTrackInfo tagged = info(QStringLiteral("/x.mp3"), QStringLiteral("Song"), QStringLiteral("Artist"),
                                            QStringLiteral("Album"));
        QCOMPARE(displayTitle(tagged), QStringLiteral("Song"));
        QCOMPARE(displaySubtitle(tagged), QStringLiteral("Artist — Album"));
        const EngineTrackInfo stream = info(QStringLiteral("http://radio.example:8000/live"));
        QCOMPARE(displayTitle(stream), QStringLiteral("radio.example:8000"));
        QCOMPARE(displaySubtitle(stream), QString());
        QCOMPARE(displayTitle(info(QStringLiteral("file:///music/A%20B.flac"))), QStringLiteral("A B"));
    }

    void radioTextsShowSongAndStation() {
        EngineTrackInfo stream = info(QStringLiteral("http://radio.example:8000/live"));
        stream.durationMs = -1;
        stream.seekable = false;
        stream.tags.station = QStringLiteral("Example FM");
        QCOMPARE(displayTitle(stream), QStringLiteral("Example FM"));
        QCOMPARE(displaySubtitle(stream), QStringLiteral("radio.example:8000"));
        QCOMPARE(displayTitle(stream, {}, QStringLiteral("Example FM Jazz")), QStringLiteral("Example FM Jazz"));
        const QString song = QStringLiteral("Miles Davis - So What");
        QCOMPARE(displayTitle(stream, song, QStringLiteral("Example FM Jazz")), song);
        QCOMPARE(displaySubtitle(stream, song, QStringLiteral("Example FM Jazz")), QStringLiteral("Example FM Jazz"));
        QCOMPARE(displaySubtitle(stream, song), QStringLiteral("Example FM"));
    }

    void describeFormatTexts() {
        QCOMPARE(describeFormat({QStringLiteral("flac"), 44100, 2, 912'345, 16}),
                 QStringLiteral("FLAC · 44.1 kHz · 16-bit · Stereo · 912 kbps"));
        QCOMPARE(describeFormat({QStringLiteral("pcm_s24le"), 96000, 1, 0, 24}), QStringLiteral("PCM · 96 kHz · 24-bit · Mono"));
        QCOMPARE(describeFormat({QStringLiteral("mp3float"), 48000, 2, 320'000, 0}),
                 QStringLiteral("MP3 · 48 kHz · Stereo · 320 kbps"));
        QCOMPARE(describeFormat({QStringLiteral("vorbis"), 44100, 2, 0, 0}), QStringLiteral("Vorbis · 44.1 kHz · Stereo"));
        QCOMPARE(describeFormat({QStringLiteral("dts"), 48000, 6, 0, 0}), QStringLiteral("DTS · 48 kHz · 6 ch"));
        QCOMPARE(describeFormat(StreamFormat{}), QString());
    }

    void urlToSourceSchemes() {
        QCOMPARE(urlToSource(QUrl::fromLocalFile(QStringLiteral("/tmp/a b.mp3"))), QStringLiteral("/tmp/a b.mp3"));
        QCOMPARE(urlToSource(QUrl(QStringLiteral("https://example.com/s.mp3"))), QStringLiteral("https://example.com/s.mp3"));
        QCOMPARE(urlToSource(QUrl(QStringLiteral("ftp://example.com/s.mp3"))), QString());
    }

    void iconsLoad() {
        IconProvider provider;
        for (const char* name : {"play", "pause", "stop", "previous", "next", "now-playing", "volume", "volume-low",
                                 "volume-mute", "folder-open", "folder-add", "file-add", "save", "link", "plus",
                                 "queue-list", "shuffle", "repeat", "repeat-one"}) {
            QVERIFY2(!provider.icon(QString::fromLatin1(name), QColor(QStringLiteral("#336699"))).isNull(), name);
        }
        QVERIFY(provider.icon(QStringLiteral("does-not-exist"), QColor(QStringLiteral("#000"))).isNull());
    }

    // ---- omot ------------------------------------------------------------------------
    void folderImageLookup() {
        QTemporaryDir tmp;
        touch(tmp.filePath(QStringLiteral("Folder.JPG")), "x");
        touch(tmp.filePath(QStringLiteral("back.jpg")), "x");
        QCOMPARE(QFileInfo(findFolderImage(tmp.path())).fileName(), QStringLiteral("Folder.JPG"));
        touch(tmp.filePath(QStringLiteral("cover.png")), "x");
        QCOMPARE(QFileInfo(findFolderImage(tmp.path())).fileName(), QStringLiteral("cover.png"));
        QCOMPARE(findFolderImage(tmp.filePath(QStringLiteral("missing"))), QString());
    }

    void loadCoverPrefersEmbeddedAndScales() {
        QTemporaryDir tmp;
        const QString song = touch(tmp.filePath(QStringLiteral("a.flac")));
        touch(tmp.filePath(QStringLiteral("cover.png")), pngBytes(QColor(QStringLiteral("#00ff00"))));
        const QImage embedded = loadCoverImage(song, [](const QString&) { return pngBytes(QColor(QStringLiteral("#ff0000"))); }, 100);
        QCOMPARE(embedded.width(), 100);
        QCOMPARE(embedded.pixelColor(10, 10), QColor(QStringLiteral("#ff0000")));
        const QImage folder = loadCoverImage(song, [](const QString&) { return std::optional<QByteArray>(); }, 500);
        QCOMPARE(folder.pixelColor(10, 10), QColor(QStringLiteral("#00ff00")));
        QFile::remove(tmp.filePath(QStringLiteral("cover.png")));
        QVERIFY(loadCoverImage(song, [](const QString&) { return QByteArray("garbage"); }, 100).isNull());
    }

    void coverLoaderAsyncAndCached() {
        std::atomic<int> calls{0};
        CoverLoader loader(
            [&calls](const QString&) {
                ++calls;
                return pngBytes(QColor(QStringLiteral("#123456")));
            },
            64);
        QSignalSpy spy(&loader, &CoverLoader::coverReady);
        loader.request(QStringLiteral("/m/a.flac"));
        QVERIFY(spy.wait(5000));
        QCOMPARE(spy.at(0).at(0).toString(), QStringLiteral("/m/a.flac"));
        QCOMPARE(spy.at(0).at(1).value<QImage>().width(), 64);
        loader.request(QStringLiteral("/m/a.flac"));   // iz keša, odmah
        QCOMPARE(spy.count(), 2);
        QCOMPARE(calls.load(), 1);
        loader.wait();
    }

    void coverLoaderCanBeDestroyedWhileLoading() {
        auto loader = std::make_unique<CoverLoader>([](const QString&) {
            QThread::msleep(50);
            return pngBytes(Qt::red);
        });
        loader->request(QStringLiteral("/m/slow.flac"));
        loader.reset();   // čeka zadatak; odgovor obrisanom objektu se odbacuje
        QTest::qWait(20);
    }

    // ---- Track Info --------------------------------------------------------------------
    void fileRows() {
        QTemporaryDir tmp;
        const QString path = touch(tmp.filePath(QStringLiteral("Album/01 Song.flac")), QByteArray(2048, 'x'));
        Track t;
        t.uri = path;
        t.title = QStringLiteral("Song");
        t.artist = QStringLiteral("Band");
        t.album = QStringLiteral("LP");
        t.genre = QStringLiteral("Rock");
        t.year = 1999;
        t.trackNo = 1;
        t.discNo = 2;
        t.durationMs = 125'000;
        t.codec = QStringLiteral("flac");
        t.sampleRate = 44100;
        t.channels = 2;
        t.bitrate = 900;
        const auto rows = rowsDict(trackInfoRows(t));
        QCOMPARE(rows.value(key("Tags", "Title")), QStringLiteral("Song"));
        QCOMPARE(rows.value(key("Tags", "Track")), QStringLiteral("1 (disc 2)"));
        QCOMPARE(rows.value(key("Audio", "Duration")), QStringLiteral("2:05"));
        QCOMPARE(rows.value(key("Audio", "Format")), QStringLiteral("FLAC"));
        QCOMPARE(rows.value(key("Audio", "Sample rate")), QStringLiteral("44.1 kHz"));
        QCOMPARE(rows.value(key("Audio", "Bitrate")), QStringLiteral("900 kbps"));
        QCOMPARE(rows.value(key("Audio", "Channels")), QStringLiteral("Stereo"));
        QCOMPARE(rows.value(key("File", "Size")), QStringLiteral("2.0 KB"));
        QCOMPARE(rows.value(key("File", "Folder")), QFileInfo(path).path());
        const auto missing = rowsDict(trackInfoRows(*Track::fromUri(QStringLiteral("/nope/x.mp3"))));
        QCOMPARE(missing.value(key("File", "Status")), QStringLiteral("File not found"));
        QCOMPARE(missing.value(key("Tags", "Title")), QStringLiteral("x (from the file name)"));
    }

    void streamRowsWithLiveData() {
        TrackPtr t = track(QStringLiteral("http://radio.example.com:8000/live"), QStringLiteral("Example FM Jazz"));
        EngineTrackInfo live{1, t->uri, -1, false, StreamFormat{QStringLiteral("mp3"), 44100, 2, 128'000, 0},
                             TrackTags{{}, {}, {}, QStringLiteral("Example FM")}, {}, {}, {}};
        const auto rows = rowsDict(trackInfoRows(*t, live, QStringLiteral("Miles Davis - So What")));
        QCOMPARE(rows.value(key("Station", "Name")), QStringLiteral("Example FM Jazz"));
        QCOMPARE(rows.value(key("Station", "Station says")), QStringLiteral("Example FM"));
        QCOMPARE(rows.value(key("Station", "Now playing")), QStringLiteral("Miles Davis - So What"));
        QCOMPARE(rows.value(key("Stream", "Server")), QStringLiteral("radio.example.com:8000"));
        QCOMPARE(rows.value(key("Stream", "Protocol")), QStringLiteral("HTTP"));
        QCOMPARE(rows.value(key("Playing now", "Decoded as")), QStringLiteral("MP3 · 44.1 kHz · Stereo · 128 kbps"));
        QVERIFY(!rows.contains(key("Playing now", "Volume adjusted")));   // ReplayGain isključen
    }

    void replayGainRows() {
        TrackPtr t = track(QStringLiteral("/music/a.flac"), QStringLiteral("A"));
        EngineTrackInfo live;
        live.requestId = 1;
        live.uri = t->uri;
        live.durationMs = 1000;
        live.replayGainTags.track_gain_db = -7.5f;
        live.replayGainTags.album_gain_db = -6.25f;
        live.replayGain = AppliedReplayGain{-6.25, QStringLiteral("album")};
        auto rows = rowsDict(trackInfoRows(*t, live));
        QCOMPARE(rows.value(key("Playing now", "ReplayGain in file")), QStringLiteral("track -7.50 dB, album -6.25 dB"));
        QCOMPARE(rows.value(key("Playing now", "Volume adjusted")), QStringLiteral("-6.25 dB (album gain)"));
        live.replayGainTags = {};
        live.replayGain = AppliedReplayGain{0.0, QStringLiteral("untagged")};
        rows = rowsDict(trackInfoRows(*t, live));
        QVERIFY(!rows.contains(key("Playing now", "ReplayGain in file")));
        QCOMPARE(rows.value(key("Playing now", "Volume adjusted")), QStringLiteral("+0.00 dB (no ReplayGain in the file)"));
    }

    void humanSizes() {
        QCOMPARE(humanSize(512), QStringLiteral("512 B"));
        QCOMPARE(humanSize(1536), QStringLiteral("1.5 KB"));
        QCOMPARE(humanSize(5LL * 1024 * 1024 * 1024), QStringLiteral("5.0 GB"));
        QCOMPARE(humanSize(3LL * 1024 * 1024 * 1024 * 1024), QStringLiteral("3072.0 GB"));
    }

    void dialogShowsCover() {
        QTemporaryDir tmp;
        QStringList covers;
        QImage image(32, 32, QImage::Format_RGB32);
        image.fill(0x336699);
        TrackInfoDialog dialog(track(tmp.filePath(QStringLiteral("a.flac")), QStringLiteral("A")), std::nullopt, {},
                               [&](const QString& uri, std::function<void(const QImage&)> deliver) {
                                   covers.append(uri);
                                   deliver(image);
                               });
        QCOMPARE(covers, QStringList{tmp.filePath(QStringLiteral("a.flac"))});
        QVERIFY(!dialog.cover->isHidden());
        QCOMPARE(dialog.windowTitle(), QStringLiteral("Track Info"));
        TrackInfoDialog station(track(QStringLiteral("http://radio/x"), QStringLiteral("FM")));
        QCOMPARE(station.windowTitle(), QStringLiteral("Station Info"));
    }

    // ---- dijalozi plejlista i prečice ------------------------------------------------------
    void saveTargetGetsExtension() {
        QCOMPARE(resolveSaveTarget(QStringLiteral("/tmp/mix"), QStringLiteral("PLS playlist (*.pls)")),
                 std::make_pair(QStringLiteral("/tmp/mix.pls"), PlaylistFormat::PLS));
        QCOMPARE(resolveSaveTarget(QStringLiteral("/tmp/mix.m3u"), QStringLiteral("PLS playlist (*.pls)")),
                 std::make_pair(QStringLiteral("/tmp/mix.m3u"), PlaylistFormat::M3U));
        QCOMPARE(resolveSaveTarget(QStringLiteral("/tmp/mix"), QString()),
                 std::make_pair(QStringLiteral("/tmp/mix.m3u8"), PlaylistFormat::M3U8));
        QVERIFY(audioFilter().contains(QStringLiteral("*.flac")));
    }

    void shortcutsAreCollectedFromMenus() {
        QMenuBar bar;
        QMenu* file = bar.addMenu(QStringLiteral("&File"));
        file->addAction(QStringLiteral("&Open…"))->setShortcut(QKeySequence(QStringLiteral("Ctrl+O")));
        file->addAction(QStringLiteral("No shortcut"));
        QMenu* sub = file->addMenu(QStringLiteral("More"));
        sub->addAction(QStringLiteral("Rock && Roll"))->setShortcut(QKeySequence(QStringLiteral("F5")));
        const QList<ShortcutRow> rows = collectShortcuts(&bar);
        QCOMPARE(rows.size(), 2);
        QCOMPARE(rows.at(0).menu, QStringLiteral("File"));
        QCOMPARE(rows.at(0).action, QStringLiteral("Open"));
        QCOMPARE(rows.at(1).action, QStringLiteral("Rock & Roll"));
        ShortcutsDialog dialog(rows, extraShortcuts());
        QCOMPARE(dialog.visibleRows().size(), 2 + extraShortcuts().size());
        dialog.filter->setText(QStringLiteral("rock"));
        QCOMPARE(dialog.visibleRows().size(), 1);
    }

    // ---- Windows: točkić iznad tray ikone ----------------------------------------------------
    void windowsTrayWheelCountsWholeNotches() {
        WinTrayWheel wheel(nullptr);
        QSignalSpy steps(&wheel, &WinTrayWheel::scrolled);
        wheel.wheel(120, false);           // jedan zub gore: glasnije
        wheel.wheel(-240, false);          // dva zuba dole: tiše
        wheel.wheel(40, false);            // touchpad: sabira se do punog zuba
        wheel.wheel(40, false);
        QCOMPARE(steps.count(), 2);
        wheel.wheel(40, false);
        QCOMPARE(steps.count(), 3);
        QCOMPARE(steps.at(0).at(0).toInt(), 1);
        QCOMPARE(steps.at(1).at(0).toInt(), -2);
        QCOMPARE(steps.at(2).at(0).toInt(), 1);
        wheel.wheel(120, true);            // bez ikone: ništa (kursor nije iznad nje)
        QCOMPARE(steps.count(), 3);
#ifndef _WIN32
        QVERIFY(!wheel.hooked());          // hook postoji samo na Windowsu
#endif
    }
};

QTEST_MAIN(TestPlayer)
#include "test_player.moc"
