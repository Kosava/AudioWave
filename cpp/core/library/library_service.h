// cpp/core/library/library_service.h
// LibraryService: muzički folderi → skeniranje u pozadini → katalog za prikaz biblioteke.
//
// Skeniranje je postepeno (inkrementalno): pronađu se svi audio fajlovi u folderima, za fajlove
// čija se veličina i vreme izmene nisu promenili koriste se podaci iz library.db, a čitaju se samo
// novi i izmenjeni. Fajlovi koji su nestali iz foldera brišu se iz keša. Na kraju se katalog
// (albumi, izvođači, žanrovi) pravi ponovo i šalje signalom catalogChanged.
//
// Sav rad je u jednoj pozadinskoj niti; novo skeniranje prekida staro.
#pragma once

#include <atomic>
#include <memory>

#include <QMetaType>
#include <QFileSystemWatcher>
#include <QTimer>
#include <QObject>
#include <QStringList>
#include <QThreadPool>

#include "library/library_catalog.h"
#include "library/tag_data.h"

namespace aw {

struct LibraryScanStats {
    QStringList directories;
    int files = 0;      // audio fajlova u folderima
    int read = 0;       // novih ili izmenjenih (pročitani tagovi)
    int removed = 0;    // nestalih iz foldera (obrisani iz keša)
    QStringList errors; // nečitljivi folderi
    bool cancelled = false;
};

class LibraryService : public QObject {
    Q_OBJECT

public:
    static constexpr int kReadChunk = 48;

    // `reader` mora živeti duže od servisa. `dbPath` ":memory:" nije dozvoljen (svaka nit otvara
    // svoju vezu ka istoj bazi).
    LibraryService(MetadataReader* reader, QString dbPath, QObject* parent = nullptr);
    ~LibraryService() override;

    QStringList folders() const { return folders_; }
    // Novi spisak foldera; ako se razlikuje od starog, katalog se pravi ponovo (i skenira, ako `scan`).
    void setFolders(const QStringList& folders, bool scan = true);
    void rescan();    // pronađe nove, izmenjene i nestale fajlove, pa napravi katalog
    void reload();    // samo katalog iz keša (bez čitanja fajlova)
    void cancel();
    bool scanning() const { return scanning_; }
    CatalogPtr catalog() const { return catalog_; }
    // Za testove: čeka da pozadinski posao završi i isporuči rezultate.
    bool waitForIdle(int timeoutMs = 30000);

signals:
    void catalogChanged();
    void scanStarted();
    void scanProgress(int found, int read, int toRead);
    void scanFinished(const aw::LibraryScanStats& stats);

private:
    void start(bool scan);
    void deliver(quint64 job, const CatalogPtr& catalog, const LibraryScanStats& stats, bool scanned);

    QFileSystemWatcher watcher_;
    QTimer debounce_;
    QTimer periodic_;
    MetadataReader* reader_;
    QString dbPath_;
    QStringList folders_;
    CatalogPtr catalog_;
    QThreadPool pool_;
    quint64 job_ = 0;
    std::shared_ptr<std::atomic<bool>> cancel_;
    bool scanning_ = false;
    int pendingJobs_ = 0;
};

}  // namespace aw

Q_DECLARE_METATYPE(aw::LibraryScanStats)
