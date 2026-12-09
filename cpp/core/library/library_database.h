// cpp/core/library/library_database.h
// SQLite keš metapodataka (library.db): jednom pročitan fajl se ne čita ponovo dok se ne promeni.
//
// Ključ je putanja; zapis važi samo ako se veličina i vreme izmene fajla (ns) poklapaju sa
// sačuvanim. Baza je ujedno osnova pretrage biblioteke. Šema je ista kao u Python verziji.
// Svaka nit koristi sopstvenu instancu (SQLite konekcija se ne deli između niti).
#pragma once

#include <stdexcept>
#include <utility>

#include <QHash>
#include <QList>
#include <QString>

#include "library/tag_data.h"
#include "playlist/search.h"

struct sqlite3;

namespace aw {

inline constexpr int kLibrarySchemaVersion = 1;

// Zapis iz keša za prikaz biblioteke.
struct LibraryRow {
    QString path;
    TagData tags;
    double scannedAt = 0.0;   // kada je fajl pročitan (sekunde od 1970.)
};

struct FileKey {
    QString path;
    qint64 size = 0;
    qint64 mtimeNs = 0;
};

class LibraryError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

class LibraryDatabase {
public:
    // ":memory:" = baza u memoriji. Oštećena baza se skloni u stranu (library.db.broken-<vreme>)
    // i pravi se nova — keš se uvek može ponovo napraviti. Baca LibraryError ako ni to ne uspe.
    explicit LibraryDatabase(const QString& path);
    ~LibraryDatabase();
    LibraryDatabase(const LibraryDatabase&) = delete;
    LibraryDatabase& operator=(const LibraryDatabase&) = delete;

    void close();
    int size() const;

    // Važeći keširani podaci za fajlove čija se veličina i vreme izmene nisu promenili.
    QHash<QString, TagData> lookup(const QList<FileKey>& keys) const;
    void store(const QList<std::pair<FileKey, TagData>>& rows);
    // Fajlovi iz keša koji odgovaraju upitu (ista pravila kao pretraga plejliste).
    QList<std::pair<QString, TagData>> search(const SearchQuery& query, int limit = 5000) const;
    void forget(const QStringList& paths);
    // Svi pročitani fajlovi u folderu `folder` i njegovim podfolderima (biblioteka).
    QList<LibraryRow> rowsUnder(const QString& folder) const;

private:
    bool open();
    void exec(const char* sql) const;

    QString path_;
    sqlite3* db_ = nullptr;
};

// (veličina, mtime u ns) kao os.stat; false ako fajl ne postoji.
bool fileKey(const QString& path, FileKey& key);

}  // namespace aw
