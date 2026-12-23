// cpp/core/library/folder_scan.cpp
#include "folder_scan.h"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <set>
#include <utility>

#ifndef _WIN32
#include <dirent.h>
#include <sys/stat.h>
#endif

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include "model/formats.h"
#include "playlist/serializers/io.h"
#include "util/natural_sort.h"

namespace aw {

namespace {

bool cancelled(const std::atomic<bool>* cancel) { return cancel && cancel->load(std::memory_order_relaxed); }

#ifndef _WIN32
QString errorText(const QString& path, int error) {
    return path + QStringLiteral(": ") + QString::fromLocal8Bit(std::strerror(error));
}
#endif

struct Named {
    QString name;
    QString path;
};

void sortNatural(std::vector<Named>& items) {
    std::vector<std::pair<NaturalKey, size_t>> keys;
    keys.reserve(items.size());
    for (size_t i = 0; i < items.size(); ++i) keys.emplace_back(naturalKey(items[i].name), i);
    std::stable_sort(keys.begin(), keys.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    std::vector<Named> sorted;
    sorted.reserve(items.size());
    for (const auto& k : keys) sorted.push_back(std::move(items[k.second]));
    items = std::move(sorted);
}

#ifdef _WIN32
// Windows: QDir (UTF-16 putanje), petlje (junction/symlink) se prepoznaju po kanonskoj putanji.
using Visited = std::set<QString>;

bool walk(const QString& directory, bool recursive, const std::atomic<bool>* cancel, ScanStats& stats,
          Visited& visited, const PathSink& sink) {
    const QFileInfo info(directory);
    if (!info.exists() || !info.isDir()) {
        stats.errors.append(directory + QStringLiteral(": folder not found"));
        return true;
    }
    if (!visited.insert(info.canonicalFilePath().toCaseFolded()).second) return true;
    QDir dir(directory);
    if (!dir.isReadable()) {
        stats.errors.append(directory + QStringLiteral(": permission denied"));
        return true;
    }
    stats.directories.append(directory);
    std::vector<Named> files;
    std::vector<Named> folders;
    const QFileInfoList entries = dir.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot);   // bez skrivenih
    for (const QFileInfo& entry : entries) {
        const QString name = entry.fileName();
        if (name.startsWith(u'.')) continue;
        const QString path = directory.endsWith(u'/') ? directory + name : directory + u'/' + name;
        if (entry.isDir()) folders.push_back({name, path});
        else if (entry.isFile() && isAudioFile(name)) files.push_back({name, path});
    }
#else
using Visited = std::set<std::pair<dev_t, ino_t>>;

// false = zaustavi (otkazano ili sink je odbio).
bool walk(const QString& directory, bool recursive, const std::atomic<bool>* cancel, ScanStats& stats,
          Visited& visited, const PathSink& sink) {
    const QByteArray native = QFile::encodeName(directory);
    struct stat info {};
    if (::stat(native.constData(), &info) != 0) {
        stats.errors.append(errorText(directory, errno));
        return true;
    }
    if (!visited.insert({info.st_dev, info.st_ino}).second) return true;
    DIR* dir = ::opendir(native.constData());
    if (!dir) {
        stats.errors.append(errorText(directory, errno));
        return true;
    }

    stats.directories.append(directory);
    std::vector<Named> files;
    std::vector<Named> folders;
    while (const dirent* entry = ::readdir(dir)) {
        if (entry->d_name[0] == '.') continue;   // skriveni, „.“ i „..“
        const QString name = QFile::decodeName(entry->d_name);
        const QString path = directory.endsWith(u'/') ? directory + name : directory + u'/' + name;
        // is_dir()/is_file() prate simboličke veze, kao os.scandir.
        struct stat st {};
        if (::stat(QFile::encodeName(path).constData(), &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) folders.push_back({name, path});
        else if (S_ISREG(st.st_mode) && isAudioFile(name)) files.push_back({name, path});
    }
    ::closedir(dir);
#endif

    sortNatural(files);
    for (const Named& f : files) {
        if (cancelled(cancel)) return false;
        ++stats.found;
        if (!sink(f.path)) return false;
    }
    if (recursive) {
        sortNatural(folders);
        for (const Named& f : folders) {
            if (cancelled(cancel)) return false;
            if (!walk(f.path, recursive, cancel, stats, visited, sink)) return false;
        }
    }
    return true;
}

}  // namespace

void iterAudioFiles(const QString& root, bool recursive, const std::atomic<bool>* cancel, ScanStats& stats,
                    const PathSink& sink) {
    Visited visited;
    walk(QDir::fromNativeSeparators(root), recursive, cancel, stats, visited, sink);
}

QStringList listAudioFiles(const QString& root, bool recursive, ScanStats* stats) {
    ScanStats local;
    QStringList out;
    iterAudioFiles(root, recursive, nullptr, stats ? *stats : local, [&out](const QString& p) {
        out.append(p);
        return true;
    });
    return out;
}

void expandSources(const QStringList& sources, bool recursive, const std::atomic<bool>* cancel, ScanStats& stats,
                   const ItemSink& sink) {
    for (const QString& raw : sources) {
        if (cancelled(cancel)) return;
        const QString source = normalizeUri(raw);
        if (classifyUri(source) == SourceKind::Stream) {
            ++stats.found;
            ParsedItem item;
            item.uri = source;
            if (!sink(item)) return;
            continue;
        }
        const QFileInfo info(source);
        if (info.isDir()) {
            bool keepGoing = true;
            iterAudioFiles(source, recursive, cancel, stats, [&](const QString& path) {
                ParsedItem item;
                item.uri = path;
                keepGoing = sink(item);
                return keepGoing;
            });
            if (!keepGoing) return;
        } else if (isPlaylistFile(info.fileName())) {
            ParsedPlaylist parsed;
            try {
                parsed = readPlaylist(source);
            } catch (const std::exception& e) {
                stats.errors.append(source + QStringLiteral(": ") + QString::fromUtf8(e.what()));
                continue;
            }
            for (const ParsedItem& item : parsed.items) {
                ++stats.found;
                if (!sink(item)) return;
            }
        } else if (info.isFile() && isAudioFile(info.fileName())) {
            ++stats.found;
            ParsedItem item;
            item.uri = source;
            if (!sink(item)) return;
        } else {
            ++stats.skipped;
        }
    }
}

}  // namespace aw
