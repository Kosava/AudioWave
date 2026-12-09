// cpp/core/library/metadata_service.cpp
#include "metadata_service.h"

#include <algorithm>
#include <future>
#include <thread>
#include <vector>

#include <QMetaObject>

#include "library/library_database.h"
#include "util/log.h"

namespace aw {

// ---- pozadinski radnik ---------------------------------------------------------

class MetadataWorker : public QObject {
public:
    MetadataWorker(MetadataReader* reader, QString dbPath, int threads)
        : reader_(reader), dbPath_(std::move(dbPath)), threads_(threads) {}

    // Poziva se u pozadinskoj niti.
    QList<MetadataResult> process(const QStringList& uris) {
        try {
            return processBatch(uris);
        } catch (const std::exception& e) {
            qCCritical(lcMetadata).noquote() << "metadata batch failed:" << QString::fromUtf8(e.what());
            QList<MetadataResult> failed;
            for (const QString& uri : uris) failed.append(MetadataResult{uri, true, TagData{}});
            return failed;
        }
    }

    // Baza mora da se zatvori u niti koja ju je otvorila.
    void close() { db_.reset(); }

private:
    QList<MetadataResult> processBatch(const QStringList& uris) {
        if (!db_ && !dbPath_.isEmpty()) {
            try {
                db_ = std::make_unique<LibraryDatabase>(dbPath_);
            } catch (const std::exception& e) {
                qCCritical(lcMetadata).noquote() << "metadata: cache disabled:" << QString::fromUtf8(e.what());
                dbPath_.clear();
            }
        }
        QHash<QString, MetadataResult> results;
        QList<FileKey> keys;
        for (const QString& uri : uris) {
            FileKey key;
            if (fileKey(uri, key)) keys.append(key);
            else results.insert(uri, MetadataResult{uri, false, std::nullopt});
        }

        const QHash<QString, TagData> cached = db_ ? db_->lookup(keys) : QHash<QString, TagData>{};
        QList<FileKey> missing;
        for (const FileKey& key : keys) {
            const auto hit = cached.constFind(key.path);
            if (hit != cached.cend()) results.insert(key.path, MetadataResult{key.path, true, hit.value()});
            else missing.append(key);
        }

        if (!missing.isEmpty()) {
            const qsizetype chunk = std::max<qsizetype>(1, missing.size() / threads_ + 1);
            std::vector<QList<FileKey>> groups;
            for (qsizetype i = 0; i < missing.size(); i += chunk) groups.push_back(missing.mid(i, chunk));
            std::vector<std::future<QList<TagData>>> reads;
            for (const auto& group : groups) {
                QStringList paths;
                for (const FileKey& k : group) paths.append(k.path);
                reads.push_back(std::async(std::launch::async, [this, paths] { return reader_->readBatch(paths); }));
            }
            QList<std::pair<FileKey, TagData>> fresh;
            for (size_t g = 0; g < groups.size(); ++g) {
                const QList<TagData> datas = reads[g].get();
                for (qsizetype i = 0; i < std::min(groups[g].size(), datas.size()); ++i) {
                    results.insert(groups[g][i].path, MetadataResult{groups[g][i].path, true, datas[i]});
                    fresh.append({groups[g][i], datas[i]});
                }
            }
            if (db_) db_->store(fresh);
        }
        QList<MetadataResult> ordered;
        ordered.reserve(uris.size());
        for (const QString& uri : uris) ordered.append(results.value(uri, MetadataResult{uri, true, TagData{}}));
        return ordered;
    }

    MetadataReader* reader_;
    QString dbPath_;
    int threads_;
    std::unique_ptr<LibraryDatabase> db_;
};

// ---- red ----------------------------------------------------------------------

void MetadataService::Queue::append(const QString& uri, const TrackPtr& t) {
    auto it = tracks.find(uri);
    if (it == tracks.end()) {
        order.append(uri);
        tracks.insert(uri, TrackList{t});
    } else {
        it->append(t);
    }
}

TrackList MetadataService::Queue::take(const QString& uri) {
    // Uri ostaje u `order`; popFirst ga preskače jer više nije u `tracks`.
    return tracks.take(uri);
}

QString MetadataService::Queue::popFirst() {
    while (head < order.size()) {
        const QString uri = order.at(head++);
        if (tracks.contains(uri)) {
            if (head > 1024 && head * 2 > order.size()) {   // povremeno sažimanje
                order.remove(0, head);
                head = 0;
            }
            return uri;
        }
    }
    order.clear();
    head = 0;
    return {};
}

// ---- servis --------------------------------------------------------------------

MetadataService::MetadataService(MetadataReader* reader, const QString& dbPath, int threads, int batchSize,
                                 QObject* parent)
    : QObject(parent), batchSize_(std::max(1, batchSize)) {
    qRegisterMetaType<aw::TrackList>();
    const int hardware = static_cast<int>(std::thread::hardware_concurrency());
    const int workerThreads = threads > 0 ? threads : std::clamp(hardware ? hardware : 2, 2, 8);
    thread_.setObjectName(QStringLiteral("metadata"));
    worker_ = new MetadataWorker(reader, dbPath, workerThreads);
    worker_->moveToThread(&thread_);
    connect(&thread_, &QThread::finished, worker_, &QObject::deleteLater);
    thread_.start();
}

MetadataService::~MetadataService() { shutdown(); }

int MetadataService::pending() const {
    return urgent_.size() + normal_.size() + static_cast<int>(inFlight_.size());
}

void MetadataService::request(const TrackList& tracks, bool urgent) {
    if (closed_) return;
    Queue& target = urgent ? urgent_ : normal_;
    bool added = false;
    for (const TrackPtr& track : tracks) {
        if (track->isStream() || track->metaState != MetaState::Pending) continue;
        const QString& uri = track->uri;
        if (auto it = inFlight_.find(uri); it != inFlight_.end()) {
            it->append(track);
        } else if (urgent_.contains(uri)) {
            urgent_.append(uri, track);
        } else if (normal_.contains(uri)) {
            if (urgent) {
                for (const TrackPtr& t : normal_.take(uri)) urgent_.append(uri, t);
                urgent_.append(uri, track);
            } else {
                normal_.append(uri, track);
            }
        } else {
            target.append(uri, track);
            added = true;
        }
    }
    if (added) {
        pump();
        emit progressChanged(pending());
    }
}

void MetadataService::shutdown() {
    if (closed_) return;
    closed_ = true;
    urgent_.clear();
    normal_.clear();
    // Zatvaranje baze mora da se desi u niti koja ju je otvorila.
    QMetaObject::invokeMethod(worker_, [w = worker_] { w->close(); }, Qt::BlockingQueuedConnection);
    thread_.quit();
    thread_.wait();
}

QStringList MetadataService::nextBatch() {
    QStringList batch;
    for (Queue* source : {&urgent_, &normal_}) {
        while (source->size() && batch.size() < batchSize_) {
            const QString uri = source->popFirst();
            inFlight_.insert(uri, source->take(uri));
            batch.append(uri);
        }
    }
    return batch;
}

void MetadataService::pump() {
    while (batchesInFlight_ < kMaxInFlight && !closed_) {
        const QStringList batch = nextBatch();
        if (batch.isEmpty()) return;
        ++batchesInFlight_;
        QMetaObject::invokeMethod(worker_, [this, w = worker_, batch] {
            const QList<MetadataResult> results = w->process(batch);
            QMetaObject::invokeMethod(this, [this, results] { onDone(results); }, Qt::QueuedConnection);
        }, Qt::QueuedConnection);
    }
}

void MetadataService::onDone(const QList<MetadataResult>& results) {
    --batchesInFlight_;
    TrackList updated;
    for (const MetadataResult& result : results) {
        for (const TrackPtr& track : inFlight_.take(result.uri)) {
            if (!result.available || !result.data) {
                track->available = false;
                track->metaState = MetaState::Failed;
            } else {
                track->available = true;
                applyTags(*track, *result.data);
            }
            updated.append(track);
        }
    }
    if (!closed_) pump();
    if (!updated.isEmpty()) emit tracksUpdated(updated);
    emit progressChanged(pending());
}

}  // namespace aw
