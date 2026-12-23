// cpp/tests/core/test_library.cpp
// Sesija, skeniranje foldera, ScanJob, SQLite keš, MetadataService, nativni čitač tagova.
#include <algorithm>
#include <atomic>
#include <mutex>

#ifndef _WIN32
#include <sys/stat.h>
#include <unistd.h>
#endif

#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

#include "library/folder_scan.h"
#include "library/tag_edit.h"
#include "library/library_service.h"
#include <taglib.h>
#include "library/library_database.h"
#include "library/metadata_service.h"
#include "library/scan_job.h"
#include "session/session_store.h"
#include "test_support.h"

using namespace aw;
using namespace aw::test;

namespace {

// Vraća naslov iz imena fajla; beleži koje putanje je stvarno čitao.
class FakeReader : public MetadataReader {
public:
    explicit FakeReader(QSet<QString> fail = {}) : fail_(std::move(fail)) {}

    QList<TagData> readBatch(const QStringList& paths) override {
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            read_.append(paths);
        }
        QList<TagData> out;
        for (const QString& path : paths) {
            const QFileInfo info(path);
            if (fail_.contains(info.fileName())) {
                out.append(TagData{});
                continue;
            }
            TagData d;
            d.ok = true;
            d.title = QStringLiteral("T:") + info.completeBaseName();
            d.artist = QStringLiteral("Band");
            d.durationMs = 61'000;
            bool digits = false;
            const int no = info.completeBaseName().right(2).toInt(&digits);
            if (digits) d.trackNo = no;
            out.append(d);
        }
        return out;
    }
    std::optional<QByteArray> readCover(const QString&) override { return std::nullopt; }
    QStringList read() const {
        const std::lock_guard<std::mutex> lock(mutex_);
        return read_;
    }

private:
    QSet<QString> fail_;
    mutable std::mutex mutex_;
    QStringList read_;
};

QStringList makeFiles(const QString& folder, int count, const QString& prefix = QStringLiteral("song")) {
    QStringList files;
    for (int i = 0; i < count; ++i) {
        files.append(touch(folder + QStringLiteral("/%1%2.flac").arg(prefix).arg(i, 2, 10, QChar(u'0')), QByteArray(i + 1, 'x')));
    }
    return files;
}

TrackList tracksFor(const QStringList& paths) {
    TrackList out;
    for (const QString& p : paths) out.append(Track::fromUri(p));
    return out;
}

QStringList relativeNames(const QStringList& paths, const QString& root) {
    QStringList out;
    for (const QString& p : paths) out.append(p.mid(root.size() + 1));
    return out;
}

TagData okTags(const QString& title) {
    TagData d;
    d.ok = true;
    d.title = title;
    return d;
}

}  // namespace

class TestLibrary : public QObject {
    Q_OBJECT

private slots:
    void tagEditorRoundTrip() {
        const auto ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
        if (ffmpeg.isEmpty()) QSKIP("ffmpeg CLI not installed");
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const auto wav = writeWav(tmp.filePath(QStringLiteral("original.wav")), 1.0);
        for (const auto& suffix : {QStringLiteral("mp3"), QStringLiteral("flac")}) {
            const auto path = tmp.filePath(QStringLiteral("Đorđe.") + suffix);
            QCOMPARE(QProcess::execute(ffmpeg, {QStringLiteral("-loglevel"), QStringLiteral("error"), QStringLiteral("-i"), wav, path}), 0);
            QFile file(path);
            QVERIFY(file.open(QIODevice::ReadOnly));
            const auto original = file.readAll();
            file.close();
            TagPatch patch;
            patch.fields.insert(QStringLiteral("TITLE"), QStringLiteral("Prva pesma"));
            patch.fields.insert(QStringLiteral("ARTIST"), QStringLiteral("Đorđe"));
            patch.fields.insert(QStringLiteral("TRACKNUMBER"), QStringLiteral("2"));
#if TAGLIB_MAJOR_VERSION >= 2
            patch.cover = QByteArray::fromBase64("iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mNk+A8AAQUBAScY42YAAAAASUVORK5CYII=");
            patch.mime = QStringLiteral("image/png");
#endif
            const auto edited = editTags(path, patch);
            QVERIFY2(edited.error.isEmpty(), qPrintable(edited.error));
            QVERIFY(QFile::exists(edited.backup));
            QCOMPARE(edited.tags.artist, QStringLiteral("Đorđe"));
            QCOMPARE(edited.tags.trackNo.value_or(0), 2);
#if TAGLIB_MAJOR_VERSION >= 2
            QCOMPARE(NativeMetadataReader().readCover(path).value_or(QByteArray()), patch.cover);
#endif
            TagPatch album;
            album.fields.insert(QStringLiteral("ALBUM"), QStringLiteral("Album"));
            const auto second = editTags(path, album);
            QVERIFY2(second.error.isEmpty(), qPrintable(second.error));
            QCOMPARE(second.tags.title, QStringLiteral("Prva pesma"));
            QCOMPARE(second.tags.album, QStringLiteral("Album"));
            QVERIFY(editTags(path, {}, true).error.isEmpty());
            QVERIFY(editTags(path, {}, true).error.isEmpty());
            QVERIFY(file.open(QIODevice::ReadOnly));
            QCOMPARE(file.readAll(), original);
            file.close();
            QVERIFY(!editTags(path, {}, true).error.isEmpty());
        }
    }

    void duplicateContentOnly() {
        QTemporaryDir tmp;
        const QString a = touch(tmp.filePath(QStringLiteral("a.mp3")), "same");
        const QString b = touch(tmp.filePath(QStringLiteral("b.mp3")), "same");
        const QString c = touch(tmp.filePath(QStringLiteral("c.mp3")), "diff");
        std::atomic_bool stop{false};
        const auto result = findDuplicates({a, b, c, a}, stop);
        QCOMPARE(result.groups.size(), 1);
        QCOMPARE(result.groups.first(), (QStringList{a, b}));
        stop = true;
        QVERIFY(findDuplicates({a, b}, stop).groups.isEmpty());
    }

    void watchesNestedFolders() {
        QTemporaryDir tmp;
        const QString root = tmp.filePath(QStringLiteral("music"));
        QVERIFY(QDir().mkpath(root + QStringLiteral("/album")));
        FakeReader reader;
        LibraryService service(&reader, tmp.filePath(QStringLiteral("test.db")));
        service.setFolders({root});
        QVERIFY(service.waitForIdle());
        const auto path = touch(root + QStringLiteral("/album/new.mp3"));
        QTRY_COMPARE_WITH_TIMEOUT(service.catalog()->tracks().size(), 1, 7000);
        QVERIFY(QFile::remove(path));
        QTRY_VERIFY_WITH_TIMEOUT(service.catalog()->empty(), 7000);
    }

    void initTestCase() {
        qRegisterMetaType<aw::TrackList>();
        qRegisterMetaType<aw::ScanResult>();
    }

    // ================= sesija =================
    void noSessionReturnsNullopt() {
        QTemporaryDir tmp;
        QVERIFY(!SessionStore(tmp.path() + QStringLiteral("/session")).load());
    }

    void sessionRoundtrip() {
        QTemporaryDir tmp;
        SessionStore store(tmp.path() + QStringLiteral("/session"));
        auto linked = Playlist::create(QStringLiteral("Rock"),
                                       PlaylistOptions{tmp.path() + QStringLiteral("/rock.m3u8"), QStringLiteral("m3u8"), 500, {}, false});
        auto a = track(tmp.path() + QStringLiteral("/a.flac"), QStringLiteral("A"));
        a->album = QStringLiteral("X");
        a->trackNo = 3;
        linked->addTracks({a});
        auto scratch = Playlist::create(QStringLiteral("Scratch"));
        store.save({linked, scratch}, 1, std::make_pair(linked, linked->at(0).entryId));

        const auto state = SessionStore(tmp.path() + QStringLiteral("/session")).load();
        QVERIFY(state);
        QCOMPARE(state->playlists.size(), 2);
        const auto& first = state->playlists[0];
        QCOMPARE(first->name(), QStringLiteral("Rock"));
        QCOMPARE(first->filePath(), tmp.path() + QStringLiteral("/rock.m3u8"));
        QCOMPARE(first->fileFormat(), QStringLiteral("m3u8"));
        QCOMPARE(first->id(), linked->id());
        QVERIFY(first->dirty());   // izmene posle poslednjeg čuvanja u fajl ostaju označene
        QCOMPARE(first->at(0).track->album, QStringLiteral("X"));
        QCOMPARE(first->at(0).track->trackNo, std::optional<int>(3));
        QCOMPARE(first->at(0).track->available, false);   // fajl ne postoji
        QCOMPARE(state->playlists[1]->name(), QStringLiteral("Scratch"));
        QVERIFY(!state->playlists[1]->dirty());
        QCOMPARE(state->activeIndex, 1);
        QCOMPARE(state->current, (std::optional<std::pair<int, int>>({0, 0})));
    }

    void unchangedPlaylistsAreNotRewritten() {
        QTemporaryDir tmp;
        SessionStore store(tmp.path() + QStringLiteral("/s"));
        auto p = Playlist::create(QStringLiteral("P"));
        p->addTracks({track(QStringLiteral("/a"))});
        store.save({p});
        const QString content = tmp.path() + QStringLiteral("/s/") + p->id().toString(QUuid::WithoutBraces) + QStringLiteral(".awpl");
        touch(content, "tampered");
        store.save({p});
        QCOMPARE(readText(content), QStringLiteral("tampered"));
        p->addTracks({track(QStringLiteral("/b"))});
        store.save({p});
        QVERIFY(readText(content) != u"tampered");
    }

    void closedPlaylistsAreRemoved() {
        QTemporaryDir tmp;
        SessionStore store(tmp.path() + QStringLiteral("/s"));
        auto keep = Playlist::create(QStringLiteral("Keep"));
        auto drop = Playlist::create(QStringLiteral("Drop"));
        store.save({keep, drop});
        store.save({keep});
        QCOMPARE(QDir(tmp.path() + QStringLiteral("/s")).entryList({QStringLiteral("*.awpl")}),
                 QStringList{keep->id().toString(QUuid::WithoutBraces) + QStringLiteral(".awpl")});
    }

    void transientPlaylistsAreNotSaved() {
        QTemporaryDir tmp;
        SessionStore store(tmp.path() + QStringLiteral("/s"));
        auto normal = Playlist::create(QStringLiteral("N"));
        auto results = Playlist::create(QStringLiteral("Search"), PlaylistOptions{{}, {}, 500, {}, true});
        store.save({results, normal}, 0);
        const auto state = store.load();
        QCOMPARE(state->playlists.size(), 1);
        QCOMPARE(state->playlists[0]->name(), QStringLiteral("N"));
    }

    void brokenPlaylistFileIsSkipped() {
        QTemporaryDir tmp;
        SessionStore store(tmp.path() + QStringLiteral("/s"));
        auto good = Playlist::create(QStringLiteral("Good"));
        auto bad = Playlist::create(QStringLiteral("Bad"));
        store.save({bad, good}, 1);
        touch(tmp.path() + QStringLiteral("/s/") + bad->id().toString(QUuid::WithoutBraces) + QStringLiteral(".awpl"), "{ broken");
        SessionStore reopened(store.directory());
        const auto state = reopened.load();
        QVERIFY(state);
        QCOMPARE(state->playlists.size(), 1);
        QCOMPARE(state->playlists[0]->name(), QStringLiteral("Good"));
        QCOMPARE(state->activeIndex, 0);
        reopened.save(state->playlists);
        QCOMPARE(readText(QDir(store.directory()).filePath(bad->id().toString(QUuid::WithoutBraces) + QStringLiteral(".awpl"))),
                 QStringLiteral("{ broken"));
    }

    void failedLoadPreservesSessionFiles() {
        for (const QByteArray& index : {QByteArray("{"), QByteArray("{}"), QByteArray(R"({"schema":99})"), QByteArray()}) {
            QTemporaryDir tmp;
            QVERIFY(tmp.isValid());
            auto old = Playlist::create(QStringLiteral("Old"));
            old->addTracks({track(QStringLiteral("/song.mp3"))});
            SessionStore(tmp.path()).save({old});
            const QString path = tmp.filePath(old->id().toString(QUuid::WithoutBraces) + QStringLiteral(".awpl"));
            const QString original = readText(path);
            QVERIFY(!original.isEmpty());
            const QString json = tmp.filePath(QStringLiteral("session.json"));
            if (index.isEmpty()) QVERIFY(QFile::remove(json));
            else touch(json, index);
            SessionStore first(tmp.path());
            const auto recovered = first.load();
            if (index.contains("99")) {
                QVERIFY(!recovered);
                first.save({Playlist::create(QStringLiteral("New"))});
            } else {
                QVERIFY(recovered);
                QCOMPARE(recovered->playlists.size(), 1);
                const auto list = recovered->playlists.first();
                QCOMPARE(list->id(), old->id());
                QCOMPARE(list->name(), QStringLiteral("Old"));
                QCOMPARE(list->size(), 1);
                QVERIFY(list->dirty());
                QVERIFY(list->filePath().isEmpty());
                first.save(recovered->playlists);
            }
            SessionStore second(tmp.path());
            const auto state = second.load();
            QVERIFY(state);
            QCOMPARE(state->playlists.size(), 1);
            if (recovered) QCOMPARE(state->playlists.first()->id(), old->id());
            second.save(state->playlists);
            QCOMPARE(readText(path), original);
            if (!index.isEmpty()) {
                const auto copies = QDir(tmp.path()).entryList({QStringLiteral("session-recovery-*.json")});
                QCOMPARE(copies.size(), 1);
                QCOMPARE(readText(tmp.filePath(copies.first())), QString::fromUtf8(index));
            }
        }
    }

    void corruptSessionFile() {
        QTemporaryDir tmp;
        touch(tmp.path() + QStringLiteral("/s/session.json"), "nope");
        QVERIFY(!SessionStore(tmp.path() + QStringLiteral("/s")).load());
        touch(tmp.path() + QStringLiteral("/s/session.json"), R"({"schema": 99})");
        QVERIFY(!SessionStore(tmp.path() + QStringLiteral("/s")).load());
    }

    void readsSessionWrittenByPythonVersion() {
        // Tačan oblik session.json i .awpl iz Python verzije (json.dumps(indent=1)).
        QTemporaryDir tmp;
        const QString dir = tmp.path() + QStringLiteral("/session");
        const QString id = QStringLiteral("3f2b8c1e-6a4d-4e0f-9b7a-1c2d3e4f5a6b");
        touch(dir + QStringLiteral("/session.json"),
              "{\n \"schema\": 1,\n \"playlists\": [\n  {\n   \"id\": \"3f2b8c1e-6a4d-4e0f-9b7a-1c2d3e4f5a6b\",\n"
              "   \"name\": \"Domaće\",\n   \"linked_path\": null,\n   \"linked_format\": null,\n   \"dirty\": false\n  }\n ],\n"
              " \"active\": 0,\n \"current\": {\n  \"playlist\": 0,\n  \"entry\": 1\n }\n}\n");
        touch(dir + u'/' + id + QStringLiteral(".awpl"),
              QStringLiteral("{\n \"format\": \"audiowave-playlist\",\n \"schema\": 1,\n \"name\": \"Domaće\",\n \"entries\": [\n"
                             "  {\"uri\": \"/m/1.flac\", \"title\": \"Prva\"},\n  {\"uri\": \"/m/2.flac\", \"title\": \"Druga\", \"year\": 1999}\n ]\n}\n")
                  .toUtf8());
        const auto state = SessionStore(dir).load();
        QVERIFY(state);
        QCOMPARE(state->playlists[0]->name(), QStringLiteral("Domaće"));
        QCOMPARE(state->playlists[0]->id(), QUuid::fromString(id));
        QCOMPARE(state->playlists[0]->at(1).track->title, QStringLiteral("Druga"));
        QCOMPARE(state->current, (std::optional<std::pair<int, int>>({0, 1})));
        QVERIFY(!state->playlists[0]->dirty());
    }

    // ================= skeniranje =================
    void scanOrderIsFilesFirstThenNaturalSortedFolders() {
        QTemporaryDir tmp;
        const QString root = tmp.path() + QStringLiteral("/Music");
        for (const char* name : {"10 Ten.mp3", "2 Two.flac", "1 One.ogg", "cover.jpg", "notes.txt", ".hidden.mp3",
                                 "B Album/01.opus", "a Album/02.m4a", "a Album/CD 10/x.wav", "a Album/CD 2/y.wav",
                                 ".git/hidden.flac"}) {
            touch(root + u'/' + QString::fromUtf8(name));
        }
        QCOMPARE(relativeNames(listAudioFiles(root), root),
                 (QStringList{QStringLiteral("1 One.ogg"), QStringLiteral("2 Two.flac"), QStringLiteral("10 Ten.mp3"),
                              QStringLiteral("a Album/02.m4a"), QStringLiteral("a Album/CD 2/y.wav"), QStringLiteral("a Album/CD 10/x.wav"),
                              QStringLiteral("B Album/01.opus")}));
        QCOMPARE(relativeNames(listAudioFiles(root, false), root),
                 (QStringList{QStringLiteral("1 One.ogg"), QStringLiteral("2 Two.flac"), QStringLiteral("10 Ten.mp3")}));
    }

#ifndef _WIN32   // Windows: QFile::link pravi prečicu (.lnk), ne simbolički link
    void symlinkLoopDoesNotHang() {
        QTemporaryDir tmp;
        const QString root = tmp.path() + QStringLiteral("/Music");
        touch(root + QStringLiteral("/a.mp3"));
        QVERIFY(QFile::link(root, root + QStringLiteral("/loop")));
        QCOMPARE(relativeNames(listAudioFiles(root), root), QStringList{QStringLiteral("a.mp3")});
    }
#endif

    void unreadableFolderIsReported() {
        QTemporaryDir tmp;
        ScanStats stats;
        QVERIFY(listAudioFiles(tmp.path() + QStringLiteral("/missing"), true, &stats).isEmpty());
        QCOMPARE(stats.errors.size(), 1);
    }

    void expandSourcesMixesFilesFoldersPlaylistsAndUrls() {
        QTemporaryDir tmp;
        const QString root = tmp.path() + QStringLiteral("/Music");
        touch(root + QStringLiteral("/1 One.ogg"));
        touch(root + QStringLiteral("/2 Two.flac"));
        touch(root + QStringLiteral("/notes.txt"));
        touch(root + QStringLiteral("/B Album/01.opus"));
        const QString list = touch(tmp.path() + QStringLiteral("/list.m3u8"), "#EXTM3U\n#EXTINF:10,Artist - From List\nMusic/1 One.ogg\n");
        ScanStats stats;
        QList<ParsedItem> items;
        expandSources({root + QStringLiteral("/2 Two.flac"), root + QStringLiteral("/B Album"), list, QStringLiteral("http://radio.example/live"),
                       root + QStringLiteral("/notes.txt")},
                      true, nullptr, stats, [&items](const ParsedItem& i) {
                          items.append(i);
                          return true;
                      });
        QStringList uris;
        for (const ParsedItem& i : items) uris.append(i.uri);
        QCOMPARE(uris, (QStringList{root + QStringLiteral("/2 Two.flac"), root + QStringLiteral("/B Album/01.opus"),
                                    root + QStringLiteral("/1 One.ogg"), QStringLiteral("http://radio.example/live")}));
        QCOMPARE(items[2].title, QStringLiteral("From List"));
        QCOMPARE(stats.found, 4);
        QCOMPARE(stats.skipped, 1);
    }

    void cancellationStopsEarly() {
        QTemporaryDir tmp;
        for (int i = 0; i < 5; ++i) touch(tmp.path() + QStringLiteral("/%1.mp3").arg(i));
        std::atomic<bool> cancel{false};
        ScanStats stats;
        QStringList found;
        iterAudioFiles(tmp.path(), true, &cancel, stats, [&](const QString& p) {
            found.append(p);
            cancel = true;
            return true;
        });
        QCOMPARE(found.size(), 1);
    }

    void scanJobDeliversBatchesInOrder() {
        QTemporaryDir tmp;
        const QString root = tmp.path() + QStringLiteral("/Big");
        for (int i = 0; i < 120; ++i) touch(root + QStringLiteral("/%1.mp3").arg(i, 3, 10, QChar(u'0')));
        ScanJob job({root}, true, 25, 10'000);
        QList<int> sizes;
        QStringList uris;
        connect(&job, &ScanJob::batchReady, this, [&](const TrackList& batch) {
            sizes.append(static_cast<int>(batch.size()));
            for (const TrackPtr& t : batch) uris.append(t->uri);
        });
        QSignalSpy finished(&job, &ScanJob::finished);
        job.start();
        QVERIFY(finished.wait(10'000));
        const auto result = finished.at(0).at(0).value<ScanResult>();
        QVERIFY(!result.cancelled);
        QCOMPARE(result.found, 120);
        QCOMPARE(sizes, (QList<int>{25, 25, 25, 25, 20}));
        QStringList expected;
        for (int i = 0; i < 120; ++i) expected.append(root + QStringLiteral("/%1.mp3").arg(i, 3, 10, QChar(u'0')));
        QCOMPARE(uris, expected);
    }

    void scanJobCancel() {
        QTemporaryDir tmp;
        const QString root = tmp.path() + QStringLiteral("/Many");
        for (int i = 0; i < 3000; ++i) touch(root + QStringLiteral("/d%1/%2.mp3").arg(i / 100).arg(i));
        ScanJob job({root}, true, 10, 0);
        int received = 0;
        connect(&job, &ScanJob::batchReady, this, [&](const TrackList& batch) {
            received += static_cast<int>(batch.size());
            job.cancel();
        });
        QSignalSpy finished(&job, &ScanJob::finished);
        job.start();
        QVERIFY(finished.wait(10'000));
        QVERIFY(finished.at(0).at(0).value<ScanResult>().cancelled);
        QVERIFY(received < 3000);
    }

    void destroyingRunningScanJobIsSafe() {
        QTemporaryDir tmp;
        for (int i = 0; i < 2000; ++i) touch(tmp.path() + QStringLiteral("/d%1/%2.mp3").arg(i / 50).arg(i));
        auto job = std::make_unique<ScanJob>(QStringList{tmp.path()}, true, 5, 0);
        job->start();
        QTest::qWait(5);
        job.reset();   // otkazuje i čeka nit; zakazani događaji se odbacuju
        QCoreApplication::processEvents();
    }

    // ================= keš =================
    void databaseRoundtripAndInvalidation() {
        QTemporaryDir tmp;
        LibraryDatabase db(tmp.path() + QStringLiteral("/lib.db"));
        TagData data = okTags(QStringLiteral("A"));
        data.artist = QStringLiteral("B");
        data.year = 1999;
        data.durationMs = 1000;
        db.store({{FileKey{QStringLiteral("/m/a.flac"), 10, 111}, data}, {FileKey{QStringLiteral("/m/b.flac"), 20, 222}, TagData{}}});
        QCOMPARE(db.size(), 2);
        const auto found = db.lookup({FileKey{QStringLiteral("/m/a.flac"), 10, 111}, FileKey{QStringLiteral("/m/b.flac"), 20, 222},
                                      FileKey{QStringLiteral("/m/c.flac"), 1, 1}});
        QCOMPARE(found.value(QStringLiteral("/m/a.flac")), data);
        QCOMPARE(found.value(QStringLiteral("/m/b.flac")).ok, false);   // i neuspeh se pamti, da se ne čita ponovo
        QVERIFY(!found.contains(QStringLiteral("/m/c.flac")));
        QVERIFY(db.lookup({FileKey{QStringLiteral("/m/a.flac"), 10, 999}}).isEmpty());   // fajl izmenjen → keš ne važi
        db.forget({QStringLiteral("/m/a.flac")});
        QCOMPARE(db.size(), 1);
    }

    void databaseHandlesManyKeys() {
        LibraryDatabase db(QStringLiteral(":memory:"));
        QList<std::pair<FileKey, TagData>> rows;
        QList<FileKey> keys;
        for (int i = 0; i < 1500; ++i) {
            const FileKey key{QStringLiteral("/m/%1.mp3").arg(i), i, i};
            rows.append({key, okTags(QString::number(i))});
            keys.append(key);
        }
        db.store(rows);
        const auto found = db.lookup(keys);
        QCOMPARE(found.size(), 1500);
        QCOMPARE(found.value(QStringLiteral("/m/1499.mp3")).title, QStringLiteral("1499"));
    }

    void corruptDatabaseIsReplaced() {
        QTemporaryDir tmp;
        const QString path = touch(tmp.path() + QStringLiteral("/lib.db"), QByteArray("this is not sqlite").repeated(100));
        LibraryDatabase db(path);
        QCOMPARE(db.size(), 0);
        QVERIFY(!QDir(tmp.path()).entryList({QStringLiteral("lib.db.broken-*")}).isEmpty());
    }

    void databaseIsCompatibleWithPythonSchema() {
        // Ista šema i isti mtime u ns kao os.stat(): keš koji je napravila Python verzija važi i ovde.
        QTemporaryDir tmp;
        const QString file = touch(tmp.path() + QStringLiteral("/song.flac"), "abc");
        FileKey key;
        QVERIFY(fileKey(file, key));
        QCOMPARE(key.size, 3);
#ifdef _WIN32
        // Windows: vreme izmene u ns od 1970 (kao os.stat() u Pythonu na Windowsu).
        QCOMPARE(key.mtimeNs / 1'000'000, QFileInfo(file).lastModified().toMSecsSinceEpoch());
#else
        struct stat st {};
        ::stat(QFile::encodeName(file).constData(), &st);
        QCOMPARE(key.mtimeNs, static_cast<qint64>(st.st_mtim.tv_sec) * 1'000'000'000LL + st.st_mtim.tv_nsec);
#endif
        QVERIFY(!fileKey(tmp.path() + QStringLiteral("/missing"), key));
    }

    void applyTagsKeepsExistingValues() {
        auto t = track(QStringLiteral("/m/x.ogg"), QStringLiteral("From playlist"));
        t->artist = QStringLiteral("Old");
        TagData d = okTags(QString());
        d.artist = QStringLiteral("New");
        d.durationMs = 5000;
        applyTags(*t, d);
        QCOMPARE(t->title, QStringLiteral("From playlist"));
        QCOMPARE(t->artist, QStringLiteral("New"));
        QCOMPARE(t->durationMs, std::optional<qint64>(5000));
        QCOMPARE(t->codec, QStringLiteral("vorbis"));
        QCOMPARE(t->metaState, MetaState::Loaded);
        auto broken = track(QStringLiteral("/m/y.mp3"));
        applyTags(*broken, TagData{});
        QCOMPARE(broken->metaState, MetaState::Failed);
    }

    // ================= MetadataService =================
    void serviceFillsTracksAndMarksMissing() {
        QTemporaryDir tmp;
        const QStringList files = makeFiles(tmp.path() + QStringLiteral("/Music"), 150);
        FakeReader reader({QStringLiteral("song03.flac")});
        MetadataService service(&reader, tmp.path() + QStringLiteral("/lib.db"), 3, 16);
        TrackList tracks = tracksFor(files);
        tracks.append(Track::fromUri(tmp.path() + QStringLiteral("/gone.flac")));
        tracks.append(Track::fromUri(QStringLiteral("http://r/x")));
        int updates = 0;
        connect(&service, &MetadataService::tracksUpdated, this, [&](const TrackList& l) { updates += static_cast<int>(l.size()); });
        service.request(tracks);
        QVERIFY(waitUntil([&] { return !service.busy(); }, 10'000));
        QCOMPARE(tracks[0]->title, QStringLiteral("T:song00"));
        QCOMPARE(tracks[0]->durationMs, std::optional<qint64>(61'000));
        QCOMPARE(tracks[0]->metaState, MetaState::Loaded);
        QCOMPARE(tracks[3]->metaState, MetaState::Failed);
        QVERIFY(tracks[3]->available);
        QCOMPARE(tracks[150]->available, false);
        QCOMPARE(tracks[150]->metaState, MetaState::Failed);
        QCOMPARE(tracks[151]->metaState, MetaState::Pending);   // streamovi se ne čitaju
        QCOMPARE(updates, 151);
    }

    void secondRunUsesCache() {
        QTemporaryDir tmp;
        const QString db = tmp.path() + QStringLiteral("/lib.db");
        const QStringList files = makeFiles(tmp.path() + QStringLiteral("/Music"), 40);
        {
            FakeReader reader;
            MetadataService first(&reader, db, 3);
            first.request(tracksFor(files));
            QVERIFY(waitUntil([&] { return !first.busy(); }, 10'000));
            QCOMPARE(reader.read().size(), 40);
        }
        {
            FakeReader reader;
            MetadataService second(&reader, db, 3);
            const TrackList tracks = tracksFor(files);
            second.request(tracks);
            QVERIFY(waitUntil([&] { return !second.busy(); }, 10'000));
            QVERIFY(reader.read().isEmpty());   // sve iz keša
            for (const TrackPtr& t : tracks) QVERIFY(t->title.startsWith(QStringLiteral("T:")));
        }
        QTest::qWait(20);
        touch(files[5], "changed content");   // promena fajla → ponovo se čita
        {
            FakeReader reader;
            MetadataService third(&reader, db, 3);
            third.request(tracksFor(files));
            QVERIFY(waitUntil([&] { return !third.busy(); }, 10'000));
            QCOMPARE(reader.read(), QStringList{files[5]});
        }
    }

    void sameFileInSeveralTracksIsReadOnce() {
        QTemporaryDir tmp;
        const QStringList files = makeFiles(tmp.path() + QStringLiteral("/M"), 1);
        FakeReader reader;
        MetadataService service(&reader, QString(), 3);
        const TrackList copies{Track::fromUri(files[0]), Track::fromUri(files[0]), Track::fromUri(files[0])};
        service.request(copies.mid(0, 2));
        service.request(copies.mid(2), true);
        QVERIFY(waitUntil([&] { return !service.busy(); }, 10'000));
        QCOMPARE(reader.read(), QStringList{files[0]});
        for (const TrackPtr& t : copies) QCOMPARE(t->title, QStringLiteral("T:song00"));
    }

    void urgentRequestsGoFirst() {
        QTemporaryDir tmp;
        const QStringList normal = makeFiles(tmp.path() + QStringLiteral("/A"), 200, QStringLiteral("a"));
        const QStringList urgent = makeFiles(tmp.path() + QStringLiteral("/B"), 5, QStringLiteral("b"));
        FakeReader reader;
        MetadataService service(&reader, QString(), 3, 10);
        service.request(tracksFor(normal));
        service.request(tracksFor(urgent), true);
        QVERIFY(waitUntil([&] { return !service.busy(); }, 10'000));
        const QStringList read = reader.read();
        qsizetype firstUrgent = read.size();
        for (const QString& f : urgent) firstUrgent = std::min(firstUrgent, read.indexOf(f));
        QVERIFY2(firstUrgent < 60, qPrintable(QString::number(firstUrgent)));   // posle najviše dve serije koje su već bile u obradi
    }

    void shutdownWhileBusyIsSafe() {
        QTemporaryDir tmp;
        const QStringList files = makeFiles(tmp.path() + QStringLiteral("/M"), 300);
        FakeReader reader;
        auto service = std::make_unique<MetadataService>(&reader, tmp.path() + QStringLiteral("/lib.db"), 3, 8);
        service->request(tracksFor(files));
        service.reset();   // shutdown u destruktoru, dok serije još idu
        QCoreApplication::processEvents();
    }

    // ================= nativni čitač (TagLib/FFmpeg) =================
    void nativeReaderOnWav() {
        QTemporaryDir tmp;
        const QString wav = writeWav(tmp.path() + QStringLiteral("/tone.wav"), 1.5);
        NativeMetadataReader reader;
        const QList<TagData> data = reader.readBatch({wav, tmp.path() + QStringLiteral("/missing.flac")});
        QVERIFY(data[0].ok);
        QVERIFY(*data[0].durationMs >= 1490 && *data[0].durationMs <= 1510);
        QCOMPARE(data[0].sampleRate, std::optional<int>(44100));
        QCOMPARE(data[1].ok, false);
        QVERIFY(!reader.readCover(wav));
    }

    void nativeReaderTagsAndCover() {
        const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
        if (ffmpeg.isEmpty()) QSKIP("ffmpeg CLI not installed");
        QTemporaryDir tmp;
        const QString wav = writeWav(tmp.path() + QStringLiteral("/src.wav"), 1.0);
        // Mali PNG (1×1) kao omot.
        const QByteArray png = QByteArray::fromBase64(
            "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8BQDwAEhQGAhKmMIQAAAABJRU5ErkJggg==");
        const QString cover = touch(tmp.path() + QStringLiteral("/c.png"), png);
        const QString target = tmp.path() + QStringLiteral("/tagged.flac");
        QProcess p;
        p.start(ffmpeg, {QStringLiteral("-loglevel"), QStringLiteral("error"), QStringLiteral("-y"), QStringLiteral("-i"), wav,
                         QStringLiteral("-i"), cover, QStringLiteral("-map"), QStringLiteral("0:a"), QStringLiteral("-map"), QStringLiteral("1"),
                         QStringLiteral("-c:a"), QStringLiteral("flac"), QStringLiteral("-c:v"), QStringLiteral("png"),
                         QStringLiteral("-disposition:v"), QStringLiteral("attached_pic"), QStringLiteral("-metadata"),
                         QStringLiteral("title=Pesma"), QStringLiteral("-metadata"), QStringLiteral("artist=Đorđe"),
                         QStringLiteral("-metadata"), QStringLiteral("album=LP"), QStringLiteral("-metadata"), QStringLiteral("track=7"),
                         QStringLiteral("-metadata"), QStringLiteral("disc=2/3"), QStringLiteral("-metadata"), QStringLiteral("date=2001"),
                         target});
        QVERIFY(p.waitForFinished(30'000) && p.exitCode() == 0);
        NativeMetadataReader reader;
        const TagData d = reader.readBatch({target}).at(0);
        QCOMPARE(d.title, QStringLiteral("Pesma"));
        QCOMPARE(d.artist, QStringLiteral("Đorđe"));
        QCOMPARE(d.album, QStringLiteral("LP"));
        QCOMPARE(d.trackNo, std::optional<int>(7));
        QCOMPARE(d.discNo, std::optional<int>(2));
        QCOMPARE(d.year, std::optional<int>(2001));
        const auto image = reader.readCover(target);
        QVERIFY(image && image->startsWith("\x89PNG"));
    }
};

QTEST_GUILESS_MAIN(TestLibrary)
#include "test_library.moc"
