// cpp/plugins/builtin/lyrics/lyrics_store.cpp
#include "lyrics/lyrics_store.h"

#include <algorithm>
#include <QSaveFile>
#include <QTemporaryFile>
#include <stdexcept>

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLoggingCategory>
#include <QUrl>

Q_LOGGING_CATEGORY(lcLyricsStore, "audiowave.plugin.lyrics")

namespace aw::builtin {

QString localSongPath(const QString& uri) {
    if (uri.startsWith(QStringLiteral("file://"))) return QUrl(uri).toLocalFile();
    if (uri.contains(QStringLiteral("://"))) return {};
    return uri;
}

QString sidecarPath(const QString& song, const QString& suffix) {
    const QFileInfo info(song);
    const QString name = info.fileName();
    const qsizetype dot = name.lastIndexOf(u'.');
    const QString stem = dot > 0 && dot < name.size() - 1 ? name.left(dot) : name;
    return info.dir().filePath(stem + suffix);
}

std::optional<Lyrics> readSidecar(const QString& song) {
    for (const QString& suffix : {QStringLiteral(".lrc"), QStringLiteral(".txt")}) {
        const QString candidate = sidecarPath(song, suffix);
        const QFileInfo info(candidate);
        if (!info.isFile() || info.size() > kMaxSidecarBytes) continue;
        QFile file(candidate);
        if (!file.open(QIODevice::ReadOnly)) {
            qCDebug(lcLyricsStore, "cannot read %s: %s", qUtf8Printable(candidate), qUtf8Printable(file.errorString()));
            continue;
        }
        Lyrics lyrics = parseLrc(decodeLyricsText(file.readAll()), info.fileName());
        if (!lyrics.lines.isEmpty()) return lyrics;
    }
    return std::nullopt;
}

QString writeSidecar(const QString& song, const Lyrics& lyrics) {
    const QString target = sidecarPath(song, QStringLiteral(".lrc"));
    const QFileInfo info(target);
    if (info.exists()) throw std::runtime_error((info.fileName() + QStringLiteral(" already exists")).toStdString());
    QTemporaryFile file(info.dir().filePath(QStringLiteral(".lyrics-XXXXXX")));
    const QByteArray data = lyrics.toLrc().toUtf8();
    if (!file.open() || file.write(data) != data.size() || !file.flush()) {
        throw std::runtime_error(file.errorString().toStdString());
    }
    file.close();
    // rename odbija postojeći cilj čak i ako je nastao tokom upisa.
    if (!file.rename(target)) throw std::runtime_error(file.errorString().toStdString());
    file.setAutoRemove(false);
    return target;
}

// ---- keš -------------------------------------------------------------------------------------

LyricsCache::LyricsCache(QString directory)
    : now([] { return static_cast<double>(QDateTime::currentMSecsSinceEpoch()) / 1000.0; }),
      directory_(std::move(directory)) {}

QString LyricsCache::fileFor(const QString& key) const {
    return directory_ + u'/' + QString::fromLatin1(QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha1).toHex()) +
           QStringLiteral(".json");
}

CacheResult LyricsCache::get(const QString& key) const {
    QFile file(fileFor(key));
    if (!file.open(QIODevice::ReadOnly)) return CacheMiss{};
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
    if (!document.isObject()) return CacheMiss{};
    const QJsonObject entry = document.object();
    const QString source = entry.value(u"source").toVariant().toString();
    if (!entry.value(u"found").toBool()) {
        if (now() - entry.value(u"time").toDouble(0) > kLyricsMissTtlS) return CacheMiss{};
        return KnownMissing{};
    }
    const QJsonValue text = entry.value(u"lrc");
    if (!text.isString()) return CacheMiss{};
    if (entry.value(u"instrumental").toBool()) return Lyrics{{QStringLiteral("♪ Instrumental ♪")}, {}, source, true};
    Lyrics lyrics = parseLrc(text.toString(), source);
    if (lyrics.lines.isEmpty()) return CacheMiss{};
    return lyrics;
}

void LyricsCache::put(const QString& key, const std::optional<Lyrics>& lyrics) {
    QJsonObject entry{{QStringLiteral("key"), key}, {QStringLiteral("time"), now()}, {QStringLiteral("found"), lyrics.has_value()}};
    if (lyrics) {
        entry.insert(QStringLiteral("lrc"), lyrics->toLrc());
        entry.insert(QStringLiteral("source"), lyrics->source);
        entry.insert(QStringLiteral("instrumental"), lyrics->instrumental);
    }
    if (!QDir().mkpath(directory_)) {
        qCWarning(lcLyricsStore, "cannot write lyrics cache: cannot create %s", qUtf8Printable(directory_));
        return;
    }
    const QString target = fileFor(key);
    QSaveFile file(target);
    const QByteArray data = QJsonDocument(entry).toJson(QJsonDocument::Compact);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
        qCWarning(lcLyricsStore, "cannot write lyrics cache: %s", qUtf8Printable(file.errorString()));
        return;
    }
    prune();
}

void LyricsCache::forget(const QString& key) {
    QFile::remove(fileFor(key));
}

void LyricsCache::prune() {
    QFileInfoList files = QDir(directory_).entryInfoList({QStringLiteral("*.json")}, QDir::Files);
    if (files.size() <= kLyricsMaxCacheFiles) return;
    std::sort(files.begin(), files.end(),
              [](const QFileInfo& a, const QFileInfo& b) { return a.lastModified() < b.lastModified(); });
    for (qsizetype i = 0; i < files.size() - kLyricsMaxCacheFiles; ++i) QFile::remove(files.at(i).filePath());
}

}  // namespace aw::builtin
