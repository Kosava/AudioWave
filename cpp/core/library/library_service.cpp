// cpp/core/library/library_service.cpp
#include "library/library_service.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QPointer>
#include <QSet>
#include <QThread>

#include "library/folder_scan.h"
#include "library/library_database.h"
#include "util/log.h"

namespace aw {

namespace {

// Folderi bez onih koji su unutar drugih sa spiska (da se ništa ne broji dvaput).
QStringList topFolders(const QStringList& folders) {
    QStringList out;
    for (const QString& f : folders) {
        const QString clean = QDir::cleanPath(f);
        bool nested = false;
        for (const QString& other : folders) {
            const QString o = QDir::cleanPath(other);
            if (o != clean && (clean.startsWith(o + u'/') || o == u"/")) nested = true;
        }
        if (!nested && !out.contains(clean)) out.append(clean);
    }
    return out;
}

}  // namespace

LibraryService::LibraryService(MetadataReader* reader, QString dbPath, QObject* parent)
    : QObject(parent), reader_(reader), dbPath_(std::move(dbPath)), catalog_(LibraryCatalog::build({})) {
    qRegisterMetaType<aw::LibraryScanStats>();
    debounce_.setSingleShot(true);
    debounce_.setInterval(900);
    connect(&watcher_, &QFileSystemWatcher::directoryChanged, this, [this] { debounce_.start(); });
    connect(&debounce_, &QTimer::timeout, this, [this] {
        if (scanning_) debounce_.start();
        else if (!folders_.isEmpty()) rescan();
    });
    // In-place edits and directories beyond the OS watch limit.
    periodic_.setInterval(5 * 60 * 1000);
    connect(&periodic_, &QTimer::timeout, this, [this] { if (!scanning_) rescan(); });
    pool_.setMaxThreadCount(1);
    pool_.setThreadPriority(QThread::LowPriority);
}

LibraryService::~LibraryService() {
    cancel();
    pool_.waitForDone();
}

void LibraryService::setFolders(const QStringList& folders, bool scan) {
    QStringList clean;
    for (const QString& f : folders) {
        const QString c = QDir::cleanPath(f);
        if (!c.isEmpty() && !clean.contains(c)) clean.append(c);
    }
    if (clean == folders_ && catalog_ && !catalog_->empty()) return;
    debounce_.stop();
    if (!watcher_.directories().isEmpty()) watcher_.removePaths(watcher_.directories());
    folders_ = clean;
    if (folders_.isEmpty()) periodic_.stop();
    else {
        periodic_.start();
        watcher_.addPaths(folders_);
    }
    start(scan);
}

void LibraryService::rescan() { start(true); }
void LibraryService::reload() { start(false); }

void LibraryService::cancel() {
    if (cancel_) cancel_->store(true);
}

bool LibraryService::waitForIdle(int timeoutMs) {
    QElapsedTimer timer;
    timer.start();
    while (pendingJobs_ > 0 || pool_.activeThreadCount() > 0) {
        if (timer.elapsed() > timeoutMs) return false;
        pool_.waitForDone(20);
        QCoreApplication::sendPostedEvents(this);
        QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
    }
    return true;
}

void LibraryService::start(bool scan) {
    cancel();
    const quint64 job = ++job_;
    auto flag = std::make_shared<std::atomic<bool>>(false);
    cancel_ = flag;
    if (scan) {
        scanning_ = true;
        emit scanStarted();
    } else if (scanning_) {
        // Skeniranje koje je upravo prekinuto se završava ovde (bez rezultata).
        scanning_ = false;
        LibraryScanStats stopped;
        stopped.cancelled = true;
        emit scanFinished(stopped);
    }
    ++pendingJobs_;
    const QStringList folders = topFolders(folders_);
    const QString dbPath = dbPath_;
    MetadataReader* reader = reader_;
    QPointer<LibraryService> self(this);
    pool_.start([self, job, flag, folders, dbPath, reader, scan] {
        LibraryScanStats stats;
        CatalogPtr catalog;
        const auto progress = [self, job](int found, int read, int toRead) {
            QMetaObject::invokeMethod(
                self, [self, job, found, read, toRead] {
                    if (self && self->job_ == job) emit self->scanProgress(found, read, toRead);
                },
                Qt::QueuedConnection);
        };
        try {
            LibraryDatabase db(dbPath);
            if (scan) {
                for (const QString& folder : folders) {
                    if (flag->load()) break;
                    // 1. Svi audio fajlovi u folderu.
                    QStringList paths;
                    ScanStats found;
                    iterAudioFiles(folder, true, flag.get(), found, [&paths, &flag, &progress, &stats](const QString& p) {
                        paths.append(p);
                        if (paths.size() % 500 == 0) progress(stats.files + static_cast<int>(paths.size()), 0, 0);
                        return !flag->load();
                    });
                    stats.directories += found.directories;
                    stats.errors += found.errors;
                    stats.files += static_cast<int>(paths.size());
                    // 2. Nepromenjeni fajlovi su već u kešu; čitaju se samo novi i izmenjeni.
                    QList<FileKey> keys;
                    keys.reserve(paths.size());
                    for (const QString& p : paths) {
                        FileKey k;
                        if (fileKey(p, k)) keys.append(k);
                    }
                    QList<FileKey> missing;
                    for (qsizetype i = 0; i < keys.size(); i += 500) {
                        const QList<FileKey> chunk = keys.mid(i, 500);
                        const QHash<QString, TagData> cached = db.lookup(chunk);
                        for (const FileKey& k : chunk) {
                            if (!cached.contains(k.path)) missing.append(k);
                        }
                    }
                    progress(stats.files, 0, static_cast<int>(missing.size()));
                    for (qsizetype i = 0; i < missing.size() && !flag->load(); i += kReadChunk) {
                        const QList<FileKey> chunk = missing.mid(i, kReadChunk);
                        QStringList chunkPaths;
                        for (const FileKey& k : chunk) chunkPaths.append(k.path);
                        const QList<TagData> data = reader->readBatch(chunkPaths);
                        QList<std::pair<FileKey, TagData>> rows;
                        for (qsizetype j = 0; j < chunk.size() && j < data.size(); ++j) rows.append({chunk.at(j), data.at(j)});
                        db.store(rows);
                        stats.read += static_cast<int>(rows.size());
                        progress(stats.files, stats.read, static_cast<int>(missing.size()));
                    }
                    if (flag->load()) break;
                    // 3. Nestali fajlovi izlaze iz keša (samo ako je folder pročitan bez greške:
                    //    nedostupan disk ne sme da obriše biblioteku).
                    if (found.errors.isEmpty() && QDir(folder).exists()) {
                        QSet<QString> present(paths.cbegin(), paths.cend());
                        QStringList gone;
                        for (const LibraryRow& row : db.rowsUnder(folder)) {
                            if (!present.contains(row.path)) gone.append(row.path);
                        }
                        db.forget(gone);
                        stats.removed += static_cast<int>(gone.size());
                    }
                }
            }
            stats.cancelled = flag->load();
            if (!stats.cancelled) {
                QList<LibraryRow> rows;
                for (const QString& folder : folders) rows += db.rowsUnder(folder);
                catalog = LibraryCatalog::build(rows);
            }
        } catch (const std::exception& error) {
            qCWarning(lcLibrary, "library: %s", error.what());
            stats.errors.append(QString::fromUtf8(error.what()));
            catalog = LibraryCatalog::build({});
        }
        QMetaObject::invokeMethod(
            self, [self, job, catalog, stats, scan] {
                if (self) self->deliver(job, catalog, stats, scan);
            },
            Qt::QueuedConnection);
    });
}

void LibraryService::deliver(quint64 job, const CatalogPtr& catalog, const LibraryScanStats& stats, bool scanned) {
    --pendingJobs_;
    if (job != job_) return;   // zamenio ga je noviji posao
    if (scanned) {
        scanning_ = false;
        const auto current = watcher_.directories();
        const QSet<QString> watched(current.cbegin(), current.cend());
        QSet<QString> desired(stats.directories.cbegin(), stats.directories.cend());
        desired.unite(QSet<QString>(folders_.cbegin(), folders_.cend()));
        const auto removed = (watched - desired).values();
        const auto added = (desired - watched).values();
        if (!removed.isEmpty()) watcher_.removePaths(removed);
        if (!added.isEmpty()) watcher_.addPaths(added);
    }
    if (catalog) {
        catalog_ = catalog;
        emit catalogChanged();
    }
    if (scanned) {
        qCInfo(lcLibrary, "library: %d files, %d read, %d removed%s", stats.files, stats.read, stats.removed,
               stats.cancelled ? " (cancelled)" : "");
        emit scanFinished(stats);
    }
}

}  // namespace aw
