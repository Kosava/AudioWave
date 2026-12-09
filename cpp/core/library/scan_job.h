// cpp/core/library/scan_job.h
// ScanJob: pronalaženje fajlova u pozadinskoj niti, sa isporukom u serijama i mogućnošću otkazivanja.
//
// GUI nit dobija serije Track objekata signalom batchReady i dodaje ih u plejlistu, pa se lista
// puni postepeno i interfejs ostaje odziv i kod desetina hiljada fajlova. Metapodaci (trajanje,
// tagovi) se ovde ne čitaju; to radi MetadataService.
#pragma once

#include <atomic>
#include <memory>

#include <QMetaType>
#include <QObject>
#include <QStringList>
#include <QThread>

#include "model/track.h"

namespace aw {

struct ScanResult {
    int found = 0;
    int skipped = 0;
    QStringList errors;
    bool cancelled = false;
};

class ScanJob : public QObject {
    Q_OBJECT

public:
    explicit ScanJob(QStringList sources, bool recursive = true, int batchSize = 250, int batchIntervalMs = 150,
                     QObject* parent = nullptr);
    ~ScanJob() override;   // otkazuje i čeka pozadinsku nit

    int jobId() const { return jobId_; }
    bool running() const { return running_; }
    bool cancelled() const { return cancel_.load(); }
    void start();
    void cancel() { cancel_.store(true); }
    bool wait(int timeoutMs = 5000);

signals:
    void batchReady(const aw::TrackList& batch);   // u GUI niti
    void progress(int found);
    void finished(const aw::ScanResult& result);

private:
    void run();   // u pozadinskoj niti
    void onBatch(const aw::TrackList& batch);
    void onDone(const aw::ScanResult& result);

    QStringList sources_;
    bool recursive_;
    int batchSize_;
    int batchIntervalMs_;
    int jobId_;
    std::atomic<bool> cancel_{false};
    bool running_ = false;
    std::unique_ptr<QThread> thread_;
};

}  // namespace aw

Q_DECLARE_METATYPE(aw::ScanResult)
