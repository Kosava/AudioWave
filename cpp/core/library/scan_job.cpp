// cpp/core/library/scan_job.cpp
#include "scan_job.h"

#include <algorithm>

#include <QElapsedTimer>
#include <QMetaObject>

#include "library/folder_scan.h"
#include "playlist/availability.h"
#include "playlist/serializers/io.h"
#include "util/log.h"

namespace aw {

namespace {

std::atomic<int> nextJobId{1};

}  // namespace

ScanJob::ScanJob(QStringList sources, bool recursive, int batchSize, int batchIntervalMs, QObject* parent)
    : QObject(parent),
      sources_(std::move(sources)),
      recursive_(recursive),
      batchSize_(std::max(1, batchSize)),
      batchIntervalMs_(batchIntervalMs),
      jobId_(nextJobId.fetch_add(1)) {
    qRegisterMetaType<aw::TrackList>();
    qRegisterMetaType<aw::ScanResult>();
}

ScanJob::~ScanJob() {
    cancel();
    if (thread_) thread_->wait();
}

void ScanJob::start() {
    if (thread_) return;
    running_ = true;
    thread_.reset(QThread::create([this] { run(); }));
    thread_->setObjectName(QStringLiteral("scan"));
    thread_->start();
}

bool ScanJob::wait(int timeoutMs) { return !thread_ || thread_->wait(QDeadlineTimer(timeoutMs)); }

void ScanJob::run() {
    ScanStats stats;
    TrackList batch;
    QElapsedTimer sinceFlush;
    sinceFlush.start();
    // Serije idu u GUI nit kroz red događaja (this živi u GUI niti).
    const auto flush = [this, &batch, &stats] {
        refreshAvailability(batch);   // stavke iz plejlista mogu pokazivati na nepostojeće fajlove
        QMetaObject::invokeMethod(this, [this, batch] { onBatch(batch); }, Qt::QueuedConnection);
        const int found = stats.found;
        QMetaObject::invokeMethod(this, [this, found] { emit progress(found); }, Qt::QueuedConnection);
        batch.clear();
    };
    try {
        expandSources(sources_, recursive_, &cancel_, stats, [&](const ParsedItem& item) {
            batch.append(trackFromItem(item));
            if (batch.size() >= batchSize_ || sinceFlush.elapsed() >= batchIntervalMs_) {
                flush();
                sinceFlush.restart();
            }
            return true;
        });
        if (!batch.isEmpty() && !cancel_.load()) flush();
    } catch (const std::exception& e) {
        qCCritical(lcScan).noquote() << "scan failed:" << QString::fromUtf8(e.what());
        stats.errors.append(QString::fromUtf8(e.what()));
    }
    const ScanResult result{stats.found, stats.skipped, stats.errors, cancel_.load()};
    QMetaObject::invokeMethod(this, [this, result] { onDone(result); }, Qt::QueuedConnection);
}

void ScanJob::onBatch(const TrackList& batch) {
    if (!cancel_.load()) emit batchReady(batch);
}

void ScanJob::onDone(const ScanResult& result) {
    running_ = false;
    if (thread_) thread_->wait();
    emit finished(result);
}

}  // namespace aw
