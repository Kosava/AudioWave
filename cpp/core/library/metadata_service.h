// cpp/core/library/metadata_service.h
// MetadataService: čita tagove i trajanje za pesme u plejlistama, u pozadini i postepeno.
//
// Tok jedne serije (do batchSize fajlova):
// 1. pozadinska nit proveri fajlove (stat): nepostojeći se odmah označavaju;
// 2. podaci za nepromenjene fajlove dolaze iz SQLite keša (library.db);
// 3. ostali se čitaju TagLib-om, paralelno u nekoliko niti, pa upisuju u keš;
// 4. rezultati se u GUI niti upisuju u sve Track objekte sa istom putanjom i emituju
//    signalom tracksUpdated, da prikaz osveži redove.
//
// Pesme aktivne plejliste dobijaju prednost. Istovremeno su u obradi najviše dve serije,
// pa interfejs ostaje odziv i kod desetina hiljada fajlova.
#pragma once

#include <memory>
#include <optional>

#include <QHash>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QThread>

#include "library/tag_data.h"
#include "model/track.h"

namespace aw {

struct MetadataResult {
    QString uri;
    bool available = true;
    std::optional<TagData> data;   // nullopt: fajl ne postoji (ili nije dostupan)
};

class MetadataWorker;

class MetadataService : public QObject {
    Q_OBJECT

public:
    static constexpr int kMaxInFlight = 2;

    // `reader` mora živeti duže od servisa; `dbPath` prazan = bez keša. threads 0 = po broju jezgara (2–8).
    MetadataService(MetadataReader* reader, const QString& dbPath = {}, int threads = 0, int batchSize = 64,
                    QObject* parent = nullptr);
    ~MetadataService() override;

    int pending() const;
    bool busy() const { return pending() > 0; }
    // Zakazuje čitanje za lokalne fajlove čiji metapodaci još nisu pročitani.
    void request(const TrackList& tracks, bool urgent = false);
    void shutdown();   // idempotentno; čeka da pozadinska nit završi

signals:
    void tracksUpdated(const aw::TrackList& tracks);
    void progressChanged(int pending);   // broj pesama koje još čekaju (0 = gotovo)

private:
    // Red koji pamti redosled dodavanja (OrderedDict iz Python verzije).
    struct Queue {
        QStringList order;
        QHash<QString, TrackList> tracks;
        bool contains(const QString& uri) const { return tracks.contains(uri); }
        void append(const QString& uri, const TrackPtr& t);
        TrackList take(const QString& uri);
        QString popFirst();
        int size() const { return static_cast<int>(tracks.size()); }
        void clear() { order.clear(); tracks.clear(); }
        qsizetype head = 0;   // indeks prvog važećeg u `order` (izbačeni ostaju do sažimanja)
    };

    QStringList nextBatch();
    void pump();
    void onDone(const QList<MetadataResult>& results);

    int batchSize_;
    Queue urgent_;
    Queue normal_;
    QHash<QString, TrackList> inFlight_;
    int batchesInFlight_ = 0;
    bool closed_ = false;
    QThread thread_;
    MetadataWorker* worker_;   // živi u thread_, briše se kad nit završi
};

}  // namespace aw

Q_DECLARE_METATYPE(aw::MetadataResult)
