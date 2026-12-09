// cpp/tests/core/test_playback.cpp
// PlaybackController sa lažnim engine-om, PlaybackQueue (sledeća/prethodna, Up Next, shuffle, repeat)
// i PlaylistPlayer (gapless, neispravni fajlovi, Stop After Current).
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include "playback/controller.h"
#include "playback/playlist_player.h"
#include "playback/queue.h"
#include "test_support.h"

using namespace aw;
using namespace aw::test;

namespace {

QString titleOf(const std::optional<NextStep>& step) { return step ? step->target.entry().track->title : QStringLiteral("<none>"); }
QString titleOf(const std::optional<Target>& t) { return t ? t->entry().track->title : QStringLiteral("<none>"); }
QString titleOf(const Target& t) { return t.entry().track->title; }

QStringList playAll(PlaybackQueue& queue, int limit = 100) {
    QStringList played;
    while (played.size() < limit) {
        const auto step = queue.takeNext();
        if (!step) break;
        played.append(titleOf(step));
    }
    return played;
}

QString sortedLetters(QStringList items) {
    items.sort();
    return items.join(QString());
}

// Kontroler sa lažnim engine-om; testovi pozivaju poll() ručno.
struct Rig {
    FakeAudioEngine engine;
    PlaybackController controller{&engine, nullptr, 10'000};
    PlaylistPlayer player{&controller, 0u};

    QStringList opened() const { return engine.uris(QStringLiteral("open")); }
    QStringList queued() const { return engine.uris(QStringLiteral("enqueue_next")); }

    // Engine je uspešno otvorio poslednji `open` i svira.
    quint64 start() {
        const Call call = *engine.lastCall(QStringLiteral("open"));
        const quint64 id = call.args.at(1).toULongLong();
        engine.startTrack(id, call.args.at(0).toString());
        controller.poll();
        return id;
    }
    // Kraj pesme bez gapless prelaza (npr. prvo otvaranje nije uspelo).
    void finishPlain(EndReason reason = EndReason::Finished) {
        const Call call = *engine.lastCall(QStringLiteral("open"));
        const quint64 id = call.args.at(1).toULongLong();
        if (reason == EndReason::Finished) engine.startTrack(id, call.args.at(0).toString());
        else engine.push(EventType::Error, id, 0, QStringLiteral("cannot open"));
        engine.finishTrack(id, reason);
        controller.poll();
    }
    // Simulira engine: trenutna pesma se završava, pripremljena odmah kreće.
    void gaplessTransition() {
        const quint64 current = *controller.currentRequestId();
        const Call next = *engine.lastCall(QStringLiteral("enqueue_next"));
        engine.push(EventType::TrackEnded, current, static_cast<qint64>(EndReason::Finished));
        engine.track.reset();
        engine.startTrack(next.args.at(1).toULongLong(), next.args.at(0).toString());
        controller.poll();
    }
    QString currentTitle() const {
        const auto now = player.current();
        return now ? now->second.track->title : QStringLiteral("<none>");
    }
};

}  // namespace

class TestPlayback : public QObject {
    Q_OBJECT

private slots:
    // ================= PlaybackController =================
    void playUriIssuesNewRequestIds() {
        FakeAudioEngine engine;
        PlaybackController c(&engine, nullptr, 10'000);
        const quint64 first = c.playUri(QStringLiteral("/music/a.flac"));
        const quint64 second = c.playUri(QStringLiteral("/music/b.flac"));
        QVERIFY(second > first);
        const Call call = *engine.lastCall(QStringLiteral("open"));
        QCOMPARE(call.args, (QVariantList{QStringLiteral("/music/b.flac"), second, true}));
    }

    void trackStartedUpdatesTrackAndDuration() {
        FakeAudioEngine engine;
        PlaybackController c(&engine, nullptr, 10'000);
        QSignalSpy track(&c, &PlaybackController::trackChanged);
        QSignalSpy duration(&c, &PlaybackController::durationChanged);
        QSignalSpy state(&c, &PlaybackController::stateChanged);
        const quint64 rid = c.playUri(QStringLiteral("/music/a.flac"));
        engine.startTrack(rid, QStringLiteral("/music/a.flac"), 200'000, true, QStringLiteral("Song"));
        c.poll();
        QCOMPARE(track.count(), 1);
        QCOMPARE(duration.count(), 1);
        QCOMPARE(state.count(), 1);
        QVERIFY(c.track() && c.track()->tags.title == u"Song");
        QCOMPARE(c.duration(), 200'000);
        QCOMPARE(c.state(), PlaybackState::Playing);
    }

    void staleEventsAreIgnored() {
        FakeAudioEngine engine;
        PlaybackController c(&engine, nullptr, 10'000);
        QSignalSpy track(&c, &PlaybackController::trackChanged);
        QSignalSpy error(&c, &PlaybackController::errorOccurred);
        const quint64 old = c.playUri(QStringLiteral("/music/old.flac"));
        const quint64 now = c.playUri(QStringLiteral("/music/new.flac"));
        engine.push(EventType::TrackStarted, old, 1000);
        engine.push(EventType::Error, old, 0, QStringLiteral("boom"));
        c.poll();
        QCOMPARE(track.count(), 0);
        QCOMPARE(error.count(), 0);
        engine.startTrack(now, QStringLiteral("/music/new.flac"));
        c.poll();
        QCOMPARE(track.count(), 1);
    }

    void errorIsReportedWithUri() {
        FakeAudioEngine engine;
        PlaybackController c(&engine, nullptr, 10'000);
        QSignalSpy error(&c, &PlaybackController::errorOccurred);
        const quint64 rid = c.playUri(QStringLiteral("/music/missing.mp3"));
        engine.push(EventType::Error, rid, 0, QStringLiteral("No such file or directory"));
        engine.push(EventType::TrackEnded, rid, static_cast<qint64>(EndReason::Error));
        c.poll();
        QCOMPARE(error.count(), 1);
        QCOMPARE(error.at(0).at(0).toString(), QStringLiteral("/music/missing.mp3"));
        QCOMPARE(error.at(0).at(1).toString(), QStringLiteral("No such file or directory"));
    }

    void outputErrorWithoutRequest() {
        FakeAudioEngine engine;
        PlaybackController c(&engine, nullptr, 10'000);
        QSignalSpy error(&c, &PlaybackController::errorOccurred);
        engine.push(EventType::Error, 0, 0, QStringLiteral("device lost"));
        c.poll();
        QCOMPARE(error.count(), 1);
        QCOMPARE(error.at(0).at(0).toString(), QString());
        QCOMPARE(error.at(0).at(1).toString(), QStringLiteral("device lost"));
    }

    void seekIsClampedAndReflectedImmediately() {
        FakeAudioEngine engine;
        PlaybackController c(&engine, nullptr, 10'000);
        const quint64 rid = c.playUri(QStringLiteral("/music/a.flac"));
        engine.startTrack(rid, QStringLiteral("/music/a.flac"), 10'000);
        c.poll();
        QSignalSpy position(&c, &PlaybackController::positionChanged);
        c.seek(4'000);
        QCOMPARE(position.count(), 1);
        QCOMPARE(position.at(0).at(0).toLongLong(), 4'000);
        QCOMPARE(engine.lastCall(QStringLiteral("seek"))->args.at(0).toLongLong(), 4'000);
        c.seek(99'000);
        QCOMPARE(engine.lastCall(QStringLiteral("seek"))->args.at(0).toLongLong(), 9'999);
        c.seek(-5);
        QCOMPARE(engine.lastCall(QStringLiteral("seek"))->args.at(0).toLongLong(), 0);
    }

    void seekIgnoredForStreams() {
        FakeAudioEngine engine;
        PlaybackController c(&engine, nullptr, 10'000);
        const quint64 rid = c.playUri(QStringLiteral("http://radio.example/stream"));
        engine.startTrack(rid, QStringLiteral("http://radio.example/stream"), -1, false);
        c.poll();
        c.seek(1000);
        QVERIFY(!engine.lastCall(QStringLiteral("seek")));
    }

    void positionIsPolledWhilePlaying() {
        FakeAudioEngine engine;
        PlaybackController c(&engine, nullptr, 10'000);
        const quint64 rid = c.playUri(QStringLiteral("/music/a.flac"));
        engine.startTrack(rid, QStringLiteral("/music/a.flac"));
        c.poll();
        engine.position = 1234;
        c.expirePositionThrottle();   // prošlo je više od 100 ms
        QSignalSpy position(&c, &PlaybackController::positionChanged);
        c.poll();
        QCOMPARE(position.count(), 1);
        QCOMPARE(position.at(0).at(0).toLongLong(), 1234);
        engine.position = 1250;
        c.poll();   // odmah ponovo: pozicija se ne čita (najviše ~10 puta u sekundi)
        QCOMPARE(c.position(), 1234);
    }

    void playAfterNaturalEndReplaysLastUri() {
        FakeAudioEngine engine;
        PlaybackController c(&engine, nullptr, 10'000);
        const quint64 rid = c.playUri(QStringLiteral("/music/a.flac"));
        engine.startTrack(rid, QStringLiteral("/music/a.flac"));
        c.poll();
        engine.finishTrack(rid);
        c.poll();
        QCOMPARE(c.state(), PlaybackState::Stopped);
        c.play();
        const Call call = *engine.lastCall(QStringLiteral("open"));
        QCOMPARE(call.args.at(0).toString(), QStringLiteral("/music/a.flac"));
        QVERIFY(call.args.at(1).toULongLong() > rid);
    }

    void togglePlayPause() {
        FakeAudioEngine engine;
        PlaybackController c(&engine, nullptr, 10'000);
        const quint64 rid = c.playUri(QStringLiteral("/music/a.flac"));
        engine.startTrack(rid, QStringLiteral("/music/a.flac"));
        c.poll();
        c.togglePlayPause();
        QVERIFY(engine.lastCall(QStringLiteral("pause")));
        engine.setState(PlaybackState::Paused);
        c.poll();
        c.togglePlayPause();
        QVERIFY(engine.lastCall(QStringLiteral("play")));
    }

    void volumeUsesPerceptualCurve() {
        FakeAudioEngine engine;
        PlaybackController c(&engine, nullptr, 10'000);
        QSignalSpy volume(&c, &PlaybackController::volumeChanged);
        c.setVolume(0.5);
        QCOMPARE(volume.count(), 1);
        QVERIFY(qAbs(engine.lastCall(QStringLiteral("set_volume"))->args.at(0).toDouble() - 0.125) < 1e-9);
        c.setVolume(3);
        QCOMPARE(c.volume(), 1.0);
        QCOMPARE(perceivedToGain(0.0), 0.0);
    }

    void muteToggle() {
        FakeAudioEngine engine;
        PlaybackController c(&engine, nullptr, 10'000);
        QSignalSpy muted(&c, &PlaybackController::mutedChanged);
        c.toggleMute();
        QCOMPARE(muted.count(), 1);
        QCOMPARE(muted.at(0).at(0).toBool(), true);
        QCOMPARE(engine.lastCall(QStringLiteral("set_muted"))->args.at(0).toBool(), true);
    }

    void equalizerUsesEffectivePreamp() {
        FakeAudioEngine engine;
        PlaybackController c(&engine, nullptr, 10'000);
        QSignalSpy changed(&c, &PlaybackController::equalizerChanged);
        eq::EqState s;
        s.enabled = true;
        s.preampDb = 2.0;
        s.gainsDb = {0, 0, 0, 0, 0, 6, 0, 0, 0, 0};
        c.setEqualizer(s);
        QCOMPARE(changed.count(), 1);
        const Call call = *engine.lastCall(QStringLiteral("set_equalizer"));
        QCOMPARE(call.args.at(0).toBool(), true);
        QVERIFY(qAbs(call.args.at(1).toDouble() - (2.0 - 6.0)) < 0.06);   // „Prevent clipping“
        QCOMPARE(c.equalizer(), s);
    }

    void shutdownIsIdempotent() {
        FakeAudioEngine engine;
        {
            PlaybackController c(&engine, nullptr, 10'000);
            c.shutdown();
            c.shutdown();
        }   // i destruktor
        QCOMPARE(engine.count(QStringLiteral("shutdown")), 1);
    }

    void pollsRarelyWhileIdleAndFastAfterCommands() {
        FakeAudioEngine engine;
        PlaybackController c(&engine, nullptr, 20);
        c.expireFastPolling();
        c.poll();
        QCOMPARE(c.pollInterval(), PlaybackController::kIdlePollIntervalMs);
        c.playUri(QStringLiteral("/music/a.flac"));
        QCOMPARE(c.pollInterval(), 20);   // odmah brzo posle komande
        engine.startTrack(1, QStringLiteral("/music/a.flac"));
        c.poll();
        c.expireFastPolling();
        c.poll();
        QCOMPARE(c.pollInterval(), 20);   // svira: ostaje brzo
        engine.setState(PlaybackState::Paused);
        c.poll();
        c.poll();
        QCOMPARE(c.pollInterval(), PlaybackController::kIdlePollIntervalMs);
    }

    // ================= PlaybackQueue =================
    void nextAndPreviousFollowLiveOrder() {
        auto p = makePlaylist(QStringLiteral("abcd"));
        PlaybackQueue q;
        q.jump(p, idOf(*p, u'b'));
        QCOMPARE(titleOf(q.peekNext()), QStringLiteral("c"));
        QCOMPARE(titleOf(q.peekPrevious()), QStringLiteral("a"));
        p->moveEntries(idsFor(*p, QStringLiteral("d")), idOf(*p, u'c'));   // a b d c
        QCOMPARE(titleOf(q.peekNext()), QStringLiteral("d"));
    }

    void removedCurrentContinuesWithEntryThatTookItsPlace() {
        auto p = makePlaylist(QStringLiteral("abcd"));
        PlaybackQueue q;
        q.jump(p, idOf(*p, u'b'));
        p->removeEntries(idsFor(*p, QStringLiteral("b")));
        QVERIFY(!q.currentEntry());
        QCOMPARE(titleOf(q.peekNext()), QStringLiteral("c"));
        QCOMPARE(titleOf(q.peekPrevious()), QStringLiteral("a"));
    }

    void endOfListAndRepeatPlaylist() {
        auto p = makePlaylist(QStringLiteral("ab"));
        PlaybackQueue q;
        QVERIFY(!q.peekNext());
        q.jump(p, idOf(*p, u'b'));
        QVERIFY(!q.peekNext());
        q.setRepeat(RepeatMode::Playlist);
        QCOMPARE(titleOf(q.peekNext()), QStringLiteral("a"));
        q.jump(p, idOf(*p, u'a'));
        QCOMPARE(titleOf(q.peekPrevious()), QStringLiteral("b"));
    }

    void repeatTrackOnlyForAutomaticAdvance() {
        auto p = makePlaylist(QStringLiteral("ab"));
        PlaybackQueue q;
        q.jump(p, idOf(*p, u'a'));
        q.setRepeat(RepeatMode::Track);
        QCOMPARE(titleOf(q.peekNext(true)), QStringLiteral("a"));
        QCOMPARE(titleOf(q.peekNext(false)), QStringLiteral("b"));
    }

    void repeatModeCycle() {
        QCOMPARE(cycled(RepeatMode::Off), RepeatMode::Playlist);
        QCOMPARE(cycled(RepeatMode::Playlist), RepeatMode::Track);
        QCOMPARE(cycled(RepeatMode::Track), RepeatMode::Off);
        QCOMPARE(repeatModeFromName(repeatModeName(RepeatMode::Track)), RepeatMode::Track);
        QCOMPARE(repeatModeFromName(QStringLiteral("bogus")), RepeatMode::Off);
    }

    void upNextHasPriorityAndSwitchesContext() {
        auto rock = makePlaylist(QStringLiteral("abc"), QStringLiteral("Rock"));
        auto ambient = makePlaylist(QStringLiteral("xyz"), QStringLiteral("Ambient"));
        PlaybackQueue q;
        q.jump(rock, idOf(*rock, u'a'));
        q.enqueue({Target{ambient, idOf(*ambient, u'y')}});
        q.enqueue({Target{rock, idOf(*rock, u'c')}}, true);
        QStringList up;
        for (const Target& t : q.upNext()) up.append(titleOf(t));
        QCOMPARE(up, (QStringList{QStringLiteral("c"), QStringLiteral("y")}));
        const auto positions = q.queuePositions();
        QCOMPARE(positions.value({rock->id(), idOf(*rock, u'c')}), 1);
        QCOMPARE(positions.value({ambient->id(), idOf(*ambient, u'y')}), 2);
        QCOMPARE(titleOf(q.takeNext()), QStringLiteral("c"));
        QCOMPARE(titleOf(q.takeNext()), QStringLiteral("y"));
        QVERIFY(q.playlist() == ambient);
        QCOMPARE(titleOf(q.takeNext()), QStringLiteral("z"));   // nastavlja iz plejliste pesme iz reda
    }

    void upNextSkipsRemovedEntriesAndCanBeEdited() {
        auto p = makePlaylist(QStringLiteral("abcd"));
        PlaybackQueue q;
        q.jump(p, p->at(0).entryId);
        QList<Target> targets;
        for (int id : idsFor(*p, QStringLiteral("cdb"))) targets.append(Target{p, id});
        q.enqueue(targets);
        p->removeEntries(idsFor(*p, QStringLiteral("c")));
        QStringList up;
        for (const Target& t : q.upNext()) up.append(titleOf(t));
        QCOMPARE(up, (QStringList{QStringLiteral("d"), QStringLiteral("b")}));
        q.removeFromUpNext(0);
        QCOMPARE(titleOf(q.upNext().first()), QStringLiteral("b"));
        q.clearUpNext();
        QVERIFY(q.upNext().isEmpty());
    }

    void upcomingPreview() {
        auto p = makePlaylist(QStringLiteral("abcdef"));
        PlaybackQueue q;
        q.jump(p, p->at(1).entryId);
        q.enqueue({Target{p, p->at(5).entryId}});
        const QList<NextStep> steps = q.upcoming(3);
        QCOMPARE(steps.size(), 3);
        QCOMPARE(titleOf(steps[0].target), QStringLiteral("f"));
        QVERIFY(steps[0].fromUpNext);
        QCOMPARE(titleOf(steps[1].target), QStringLiteral("c"));
        QVERIFY(!steps[1].fromUpNext);
        QCOMPARE(titleOf(steps[2].target), QStringLiteral("d"));
    }

    void shufflePlaysEveryTrackOnce() {
        auto p = makePlaylist(QStringLiteral("abcdefghij"));
        PlaybackQueue q(3u);
        q.jump(p, p->at(0).entryId);
        q.setShuffle(true);
        QStringList played{QStringLiteral("a")};
        played += playAll(q);
        QCOMPARE(sortedLetters(played), QStringLiteral("abcdefghij"));
        QVERIFY(played.join(QString()) != u"abcdefghij");
    }

    void shufflePreviousUsesHistory() {
        auto p = makePlaylist(QStringLiteral("abcdefgh"));
        PlaybackQueue q(1u);
        q.setShuffle(true);
        q.jump(p, p->at(0).entryId);
        const QStringList sequence{QStringLiteral("a"), titleOf(q.takeNext()), titleOf(q.takeNext()), titleOf(q.takeNext())};
        QCOMPARE(titleOf(q.takePrevious()), sequence[2]);
        QCOMPARE(titleOf(q.takePrevious()), sequence[1]);
        QCOMPARE(titleOf(q.takeNext()), sequence[2]);   // napred ide istim nasumičnim redom
    }

    void shuffleSurvivesEditsWithoutReplaying() {
        auto p = makePlaylist(QStringLiteral("abcdef"));
        PlaybackQueue q(5u);
        q.jump(p, p->at(0).entryId);
        q.setShuffle(true);
        QStringList played{QStringLiteral("a"), titleOf(q.takeNext()), titleOf(q.takeNext())};
        QStringList before;
        for (const NextStep& s : q.upcoming()) before.append(titleOf(s.target));
        p->addTracks({track(QStringLiteral("/new1"), QStringLiteral("X")), track(QStringLiteral("/new2"), QStringLiteral("Y"))});
        QStringList after;
        for (const NextStep& s : q.upcoming()) {
            const QString t = titleOf(s.target);
            if (t != u"X" && t != u"Y") after.append(t);
        }
        QCOMPARE(after, before);   // relativni redosled ostaje
        played += playAll(q);
        QCOMPARE(sortedLetters(played), QStringLiteral("XYabcdef"));
    }

    void shuffleWithRepeatPlaylistReshuffles() {
        auto p = makePlaylist(QStringLiteral("abcd"));
        PlaybackQueue q(2u);
        q.setRepeat(RepeatMode::Playlist);
        q.setShuffle(true);
        q.jump(p, p->at(0).entryId);
        QStringList played{QStringLiteral("a")};
        for (int i = 0; i < 11; ++i) played.append(titleOf(q.takeNext()));
        QCOMPARE(sortedLetters(played.mid(0, 4)), QStringLiteral("abcd"));
        QCOMPARE(sortedLetters(played.mid(4, 4)), QStringLiteral("abcd"));
        QCOMPARE(sortedLetters(played.mid(8, 4)), QStringLiteral("abcd"));
    }

    void jumpInShuffleKeepsUnplayedTracks() {
        auto p = makePlaylist(QStringLiteral("abcdefg"));
        PlaybackQueue q(4u);
        q.jump(p, p->at(0).entryId);
        q.setShuffle(true);
        q.jump(p, idOf(*p, u'e'));   // korisnik izabere pesmu
        QStringList all{QStringLiteral("a"), QStringLiteral("e")};
        all += playAll(q);
        QCOMPARE(sortedLetters(all), QStringLiteral("abcdefg"));
    }

    void switchingContextUnsubscribes() {
        auto first = makePlaylist(QStringLiteral("ab"));
        auto second = makePlaylist(QStringLiteral("xy"));
        PlaybackQueue q;
        q.jump(first, first->at(0).entryId);
        q.jump(second, second->at(0).entryId);
        QSignalSpy changed(&q, &PlaybackQueue::changed);
        first->removeEntries({first->at(1).entryId});   // stari kontekst više ne javlja promene
        QCOMPARE(changed.count(), 0);
        second->removeEntries({second->at(1).entryId});
        QCOMPARE(changed.count(), 1);
        q.clear();
        changed.clear();
        second->clear();
        QCOMPARE(changed.count(), 0);
    }

    void missingFilesAreSkippedWhenAdvancing() {
        auto p = makePlaylist(QStringLiteral("abcd"));
        p->at(1).track->available = false;
        PlaybackQueue q;
        q.jump(p, p->at(0).entryId);
        QCOMPARE(titleOf(q.peekNext()), QStringLiteral("c"));
        q.jump(p, p->at(3).entryId);
        q.setRepeat(RepeatMode::Playlist);
        QCOMPARE(titleOf(q.peekNext()), QStringLiteral("a"));
    }

    // ================= PlaylistPlayer =================
    void playEntryPreparesNextForGapless() {
        Rig r;
        auto p = makePlaylist(QStringLiteral("abc"));
        r.player.playEntry(p, p->at(0).entryId);
        r.start();
        QCOMPARE(r.queued(), QStringList{QStringLiteral("/music/b.flac")});
        r.gaplessTransition();
        QCOMPARE(r.currentTitle(), QStringLiteral("b"));
        QCOMPARE(r.opened(), QStringList{QStringLiteral("/music/a.flac")});   // nije bilo novog otvaranja
        QCOMPARE(r.queued(), (QStringList{QStringLiteral("/music/b.flac"), QStringLiteral("/music/c.flac")}));
        r.gaplessTransition();
        QCOMPARE(r.currentTitle(), QStringLiteral("c"));
        QCOMPARE(r.queued().size(), 2);   // posle poslednje nema sledeće
    }

    void editingPlaylistReplacesPreparedTrack() {
        Rig r;
        auto p = makePlaylist(QStringLiteral("abcd"));
        r.player.playEntry(p, p->at(0).entryId);
        r.start();
        QCOMPARE(r.queued(), QStringList{QStringLiteral("/music/b.flac")});
        p->moveEntries(idsFor(*p, QStringLiteral("d")), idOf(*p, u'b'));   // a d b c
        QVERIFY(r.engine.lastCall(QStringLiteral("clear_next")));
        QCOMPARE(r.queued(), (QStringList{QStringLiteral("/music/b.flac"), QStringLiteral("/music/d.flac")}));
        r.gaplessTransition();
        QCOMPARE(r.currentTitle(), QStringLiteral("d"));
    }

    void playNextChangesPreparedTrack() {
        Rig r;
        auto rock = makePlaylist(QStringLiteral("ab"), QStringLiteral("Rock"));
        auto ambient = makePlaylist(QStringLiteral("xy"), QStringLiteral("Ambient"));
        r.player.playEntry(rock, rock->at(0).entryId);
        r.start();
        r.player.playNext(ambient, idsFor(*ambient, QStringLiteral("y")));
        QCOMPARE(r.queued().last(), QStringLiteral("/music/y.flac"));
        r.gaplessTransition();
        QVERIFY(r.player.current()->first == ambient);
        QVERIFY(r.player.queue().upNext().isEmpty());
    }

    void failedPreparedTrackIsSkippedAfterCurrent() {
        QTemporaryDir tmp;
        Rig r;
        auto p = Playlist::create();
        const QString good = touch(tmp.path() + QStringLiteral("/good.flac"));
        p->addTracks({track(QStringLiteral("/music/a.flac"), QStringLiteral("a")), track(tmp.path() + QStringLiteral("/gone.flac")),
                      track(good)});
        r.player.playEntry(p, p->at(0).entryId);
        r.start();
        const quint64 bad = r.engine.lastCall(QStringLiteral("enqueue_next"))->args.at(1).toULongLong();
        r.engine.push(EventType::Error, bad, 0, QStringLiteral("No such file"));
        r.engine.push(EventType::TrackEnded, bad, static_cast<qint64>(EndReason::Error));
        r.controller.poll();
        QCOMPARE(p->at(1).track->available, false);
        r.finishPlain();   // a se završi normalno; poznato neispravna se preskače
        QCOMPARE(r.opened().last(), good);
    }

    void autoAdvanceWithoutGapless() {
        Rig r;
        auto p = makePlaylist(QStringLiteral("abc"));
        r.player.playEntry(p, idOf(*p, u'b'));
        r.finishPlain(EndReason::Error);
        QCOMPARE(r.opened(), (QStringList{QStringLiteral("/music/b.flac"), QStringLiteral("/music/c.flac")}));
    }

    void nextPreviousAndRestart() {
        Rig r;
        auto p = makePlaylist(QStringLiteral("abc"));
        QVERIFY(!r.player.next());
        r.player.playEntry(p, p->at(0).entryId);
        QVERIFY(r.player.previous());   // nema prethodne → ponovo prva
        QVERIFY(r.player.next() && r.player.next());
        QVERIFY(!r.player.next());
        QVERIFY(r.player.previous());
        QCOMPARE(r.opened(), (QStringList{QStringLiteral("/music/a.flac"), QStringLiteral("/music/a.flac"), QStringLiteral("/music/b.flac"),
                                          QStringLiteral("/music/c.flac"), QStringLiteral("/music/b.flac")}));
    }

    void stopsAfterEveryTrackFailed() {
        Rig r;
        auto p = makePlaylist(QStringLiteral("abc"));
        r.player.setRepeat(RepeatMode::Playlist);
        r.player.playEntry(p, p->at(0).entryId);
        for (int i = 0; i < 3; ++i) r.finishPlain(EndReason::Error);
        QCOMPARE(r.opened().size(), 3);
    }

    void staleEndEventDoesNotAdvance() {
        Rig r;
        auto p = makePlaylist(QStringLiteral("abc"));
        r.player.playEntry(p, p->at(0).entryId);
        const quint64 first = r.engine.lastCall(QStringLiteral("open"))->args.at(1).toULongLong();
        r.player.playEntry(p, p->at(2).entryId);
        r.engine.finishTrack(first);
        r.controller.poll();
        QCOMPARE(r.opened(), (QStringList{QStringLiteral("/music/a.flac"), QStringLiteral("/music/c.flac")}));
    }

    void playSelectionQueuesTheRest() {
        Rig r;
        auto p = makePlaylist(QStringLiteral("abcde"));
        r.player.playSelection(p, idsFor(*p, QStringLiteral("bd")));
        QCOMPARE(r.opened(), QStringList{QStringLiteral("/music/b.flac")});
        QCOMPARE(r.player.queue().upNext().size(), 1);
        QCOMPARE(titleOf(r.player.queue().upNext().first()), QStringLiteral("d"));
    }

    void togglePlayPauseUsesFallbackAndCurrent() {
        Rig r;
        auto p = makePlaylist(QStringLiteral("ab"));
        r.player.togglePlayPause([&] { return std::optional<PlayTarget>({p, p->at(1).entryId}); });
        QCOMPARE(r.opened(), QStringList{QStringLiteral("/music/b.flac")});
        r.start();
        r.player.togglePlayPause();
        QVERIFY(r.engine.lastCall(QStringLiteral("pause")));
        r.engine.setState(PlaybackState::Stopped);
        r.controller.poll();
        r.player.togglePlayPause([&] { return std::optional<PlayTarget>({p, p->at(0).entryId}); });
        QCOMPARE(r.opened().last(), QStringLiteral("/music/b.flac"));
    }

    void metadataFromEngineFillsPlayingTrack() {
        Rig r;
        auto p = Playlist::create();
        p->addTracks({track(QStringLiteral("/music/01 song.flac"))});
        QSignalSpy updated(&r.player, &PlaylistPlayer::entryUpdated);
        r.player.playEntry(p, p->at(0).entryId);
        const quint64 id = r.engine.lastCall(QStringLiteral("open"))->args.at(1).toULongLong();
        r.engine.startTrack(id, QStringLiteral("/music/01 song.flac"), 200'000, true, QStringLiteral("Song"), QStringLiteral("Band"),
                            QStringLiteral("LP"));
        r.controller.poll();
        QCOMPARE(updated.count(), 1);
        const Track& t = *p->at(0).track;
        QCOMPARE(t.title, QStringLiteral("Song"));
        QCOMPARE(t.artist, QStringLiteral("Band"));
        QCOMPARE(t.album, QStringLiteral("LP"));
        QCOMPARE(t.durationMs, std::optional<qint64>(200'000));
        QCOMPARE(t.codec, QStringLiteral("flac"));
    }

    void radioStationNameFillsMissingTitle() {
        Rig r;
        auto p = Playlist::create();
        p->addTracks({Track::fromUri(QStringLiteral("http://radio.example/live"))});
        r.player.playEntry(p, p->at(0).entryId);
        const quint64 id = r.engine.lastCall(QStringLiteral("open"))->args.at(1).toULongLong();
        r.engine.startTrack(id, QStringLiteral("http://radio.example/live"), -1, false, QStringLiteral("Now playing"));
        r.engine.track->tags.station = QStringLiteral("Radio X");
        r.controller.poll();
        QCOMPARE(p->at(0).track->title, QStringLiteral("Radio X"));   // ne „Now playing“
    }

    void stopAfterCurrentCancelsPreparedTrackAndStops() {
        Rig r;
        auto p = makePlaylist(QStringLiteral("abc"));
        r.player.playEntry(p, p->at(0).entryId);
        const quint64 rid = r.start();
        QCOMPARE(r.queued(), QStringList{QStringLiteral("/music/b.flac")});
        QSignalSpy changed(&r.player, &PlaylistPlayer::stopAfterCurrentChanged);
        r.player.setStopAfterCurrent(true);
        QCOMPARE(changed.count(), 1);
        QCOMPARE(changed.at(0).at(0).toBool(), true);
        QVERIFY(r.engine.lastCall(QStringLiteral("clear_next")));   // pripremljena sledeća je otkazana
        r.engine.finishTrack(rid);
        r.controller.poll();
        QCOMPARE(r.opened(), QStringList{QStringLiteral("/music/a.flac")});   // ništa novo se ne pušta
        QVERIFY(!r.player.stopAfterCurrent());                                  // jednokratno
        r.player.playEntry(p, p->at(1).entryId);
        r.start();
        QCOMPARE(r.queued().last(), QStringLiteral("/music/c.flac"));            // posle toga gapless radi normalno
    }

    void stopAfterCurrentCanBeTurnedOff() {
        Rig r;
        auto p = makePlaylist(QStringLiteral("ab"));
        r.player.playEntry(p, p->at(0).entryId);
        r.start();
        r.player.setStopAfterCurrent(true);
        r.player.setStopAfterCurrent(false);
        QCOMPARE(r.queued(), (QStringList{QStringLiteral("/music/b.flac"), QStringLiteral("/music/b.flac")}));   // ponovo pripremljena
        r.gaplessTransition();
        QCOMPARE(r.currentTitle(), QStringLiteral("b"));
    }

    void queueKeepsClosedPlaylistAlive() {
        // Tab sa plejlistom se zatvori dok njena pesma čeka u „Up Next“ redu.
        PlaybackQueue q;
        auto keep = makePlaylist(QStringLiteral("ab"));
        {
            auto closed = makePlaylist(QStringLiteral("xy"));
            q.jump(keep, keep->at(0).entryId);
            q.enqueue({Target{closed, closed->at(1).entryId}});
        }
        QCOMPARE(titleOf(q.takeNext()), QStringLiteral("y"));
        QCOMPARE(titleOf(q.takeNext()), QStringLiteral("<none>"));
    }
};

QTEST_GUILESS_MAIN(TestPlayback)
#include "test_playback.moc"
