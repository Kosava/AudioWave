// cpp/core/library/library_database.cpp
#include "library_database.h"
#include "util/file_stat.h"

#include <sqlite3.h>

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>

#include "util/log.h"

namespace aw {

namespace {

constexpr int kChunk = 500;

const char* const kColumns =
    "ok, title, artist, album, album_artist, genre, year, track_no, disc_no, duration_ms, bitrate, sample_rate, channels";
constexpr int kColumnCount = 13;

const char* const kSchema = R"SQL(
CREATE TABLE IF NOT EXISTS tracks (
    path TEXT PRIMARY KEY,
    size INTEGER NOT NULL,
    mtime_ns INTEGER NOT NULL,
    ok INTEGER NOT NULL,
    title TEXT, artist TEXT, album TEXT, album_artist TEXT, genre TEXT,
    year INTEGER, track_no INTEGER, disc_no INTEGER,
    duration_ms INTEGER, bitrate INTEGER, sample_rate INTEGER, channels INTEGER,
    scanned_at REAL NOT NULL
);
CREATE INDEX IF NOT EXISTS tracks_artist ON tracks(artist COLLATE NOCASE);
CREATE INDEX IF NOT EXISTS tracks_album ON tracks(album COLLATE NOCASE);
PRAGMA user_version = 1;
)SQL";

// Pripremljena naredba koja se sama finalizuje.
class Statement {
public:
    Statement(sqlite3* db, const QString& sql) {
        const QByteArray utf8 = sql.toUtf8();
        if (sqlite3_prepare_v2(db, utf8.constData(), static_cast<int>(utf8.size()), &stmt_, nullptr) != SQLITE_OK) {
            throw LibraryError(sqlite3_errmsg(db));
        }
    }
    ~Statement() { sqlite3_finalize(stmt_); }
    Statement(const Statement&) = delete;
    Statement& operator=(const Statement&) = delete;

    sqlite3_stmt* get() const { return stmt_; }
    void bind(int index, const QString& value) {
        const QByteArray utf8 = value.toUtf8();
        sqlite3_bind_text(stmt_, index, utf8.constData(), static_cast<int>(utf8.size()), SQLITE_TRANSIENT);
    }
    void bindText(int index, const QString& value) {
        if (value.isEmpty()) sqlite3_bind_null(stmt_, index);
        else bind(index, value);
    }
    void bind(int index, qint64 value) { sqlite3_bind_int64(stmt_, index, value); }
    template <class T>
    void bindOptional(int index, const std::optional<T>& value) {
        if (value) sqlite3_bind_int64(stmt_, index, static_cast<qint64>(*value));
        else sqlite3_bind_null(stmt_, index);
    }
    void bind(int index, double value) { sqlite3_bind_double(stmt_, index, value); }
    int step() { return sqlite3_step(stmt_); }
    void reset() {
        sqlite3_reset(stmt_);
        sqlite3_clear_bindings(stmt_);
    }

private:
    sqlite3_stmt* stmt_ = nullptr;
};

QString columnText(sqlite3_stmt* s, int i) {
    if (sqlite3_column_type(s, i) == SQLITE_NULL) return {};
    const auto* text = reinterpret_cast<const char*>(sqlite3_column_text(s, i));
    return QString::fromUtf8(text, sqlite3_column_bytes(s, i));
}

template <class T>
std::optional<T> columnInt(sqlite3_stmt* s, int i) {
    if (sqlite3_column_type(s, i) == SQLITE_NULL) return std::nullopt;
    return static_cast<T>(sqlite3_column_int64(s, i));
}

// Kolone od `first` naviše redom kao kColumns.
TagData readTagData(sqlite3_stmt* s, int first) {
    TagData d;
    d.ok = sqlite3_column_int(s, first) != 0;
    d.title = columnText(s, first + 1);
    d.artist = columnText(s, first + 2);
    d.album = columnText(s, first + 3);
    d.albumArtist = columnText(s, first + 4);
    d.genre = columnText(s, first + 5);
    d.year = columnInt<int>(s, first + 6);
    d.trackNo = columnInt<int>(s, first + 7);
    d.discNo = columnInt<int>(s, first + 8);
    d.durationMs = columnInt<qint64>(s, first + 9);
    d.bitrate = columnInt<int>(s, first + 10);
    d.sampleRate = columnInt<int>(s, first + 11);
    d.channels = columnInt<int>(s, first + 12);
    return d;
}

QString escapeLike(const QString& text) {
    QString out = text;
    out.replace(u'\\', QStringLiteral("\\\\"));
    out.replace(u'%', QStringLiteral("\\%"));
    out.replace(u'_', QStringLiteral("\\_"));
    return out;
}

// aw_fold(x): ista „presavijena“ forma teksta kao pretraga plejliste.
void foldFunction(sqlite3_context* ctx, int argc, sqlite3_value** argv) {
    if (argc != 1 || sqlite3_value_type(argv[0]) == SQLITE_NULL) {
        sqlite3_result_text(ctx, "", 0, SQLITE_STATIC);
        return;
    }
    const auto* raw = reinterpret_cast<const char*>(sqlite3_value_text(argv[0]));
    const QByteArray folded = fold(QString::fromUtf8(raw, sqlite3_value_bytes(argv[0]))).toUtf8();
    sqlite3_result_text(ctx, folded.constData(), static_cast<int>(folded.size()), SQLITE_TRANSIENT);
}

}  // namespace

bool fileKey(const QString& path, FileKey& key) {
    FileStat st;
    if (!statPath(path, st)) return false;
    key.path = path;
    key.size = st.size;
    key.mtimeNs = st.mtimeNs;
    return true;
}

LibraryDatabase::LibraryDatabase(const QString& path) : path_(path) {
    const bool memory = path == u":memory:";
    if (!memory) QDir().mkpath(QFileInfo(path).absolutePath());
    if (open()) return;
    if (memory) throw LibraryError("cannot open in-memory library database");
    // Keš se uvek može ponovo napraviti; oštećenu bazu sklanjamo u stranu.
    const QString backup = path + QStringLiteral(".broken-%1").arg(QDateTime::currentSecsSinceEpoch());
    qCCritical(lcLibrary).noquote() << "library:" << path << "is not usable; moving it to" << backup;
    QFile::remove(backup);
    if (!QFile::rename(path, backup)) QFile::remove(path);
    QFile::remove(path + QStringLiteral("-wal"));
    QFile::remove(path + QStringLiteral("-shm"));
    if (!open()) throw LibraryError("cannot create library database");
}

LibraryDatabase::~LibraryDatabase() { close(); }

bool LibraryDatabase::open() {
    const QByteArray file = path_ == u":memory:" ? QByteArray(":memory:") : QFile::encodeName(path_);
    if (sqlite3_open_v2(file.constData(), &db_, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_NOMUTEX,
                        nullptr) != SQLITE_OK) {
        close();
        return false;
    }
    sqlite3_busy_timeout(db_, 10000);
    try {
        Statement version(db_, QStringLiteral("PRAGMA user_version"));
        if (version.step() != SQLITE_ROW) throw LibraryError(sqlite3_errmsg(db_));
        const int v = sqlite3_column_int(version.get(), 0);
        if (v > kLibrarySchemaVersion) throw LibraryError("library.db schema is newer than supported");
    } catch (const LibraryError& e) {
        qCCritical(lcLibrary).noquote() << "library:" << QString::fromUtf8(e.what());
        close();
        return false;
    }
    try {
        exec("PRAGMA journal_mode=WAL");
        exec("PRAGMA synchronous=NORMAL");
        exec(kSchema);
    } catch (const LibraryError& e) {
        qCCritical(lcLibrary).noquote() << "library:" << QString::fromUtf8(e.what());
        close();
        return false;
    }
    sqlite3_create_function_v2(db_, "aw_fold", 1, SQLITE_UTF8 | SQLITE_DETERMINISTIC, nullptr, foldFunction,
                               nullptr, nullptr, nullptr);
    return true;
}

void LibraryDatabase::close() {
    if (db_) {
        sqlite3_close_v2(db_);
        db_ = nullptr;
    }
}

void LibraryDatabase::exec(const char* sql) const {
    char* error = nullptr;
    if (sqlite3_exec(db_, sql, nullptr, nullptr, &error) != SQLITE_OK) {
        const std::string message = error ? error : "sqlite error";
        sqlite3_free(error);
        throw LibraryError(message);
    }
}

int LibraryDatabase::size() const {
    Statement count(db_, QStringLiteral("SELECT COUNT(*) FROM tracks"));
    return count.step() == SQLITE_ROW ? sqlite3_column_int(count.get(), 0) : 0;
}

QHash<QString, TagData> LibraryDatabase::lookup(const QList<FileKey>& keys) const {
    QHash<QString, std::pair<qint64, qint64>> wanted;
    QStringList paths;
    for (const FileKey& k : keys) {
        if (!wanted.contains(k.path)) paths.append(k.path);
        wanted.insert(k.path, {k.size, k.mtimeNs});
    }
    QHash<QString, TagData> found;
    for (qsizetype start = 0; start < paths.size(); start += kChunk) {
        const QStringList chunk = paths.mid(start, kChunk);
        QStringList marks(chunk.size(), QStringLiteral("?"));
        Statement select(db_, QStringLiteral("SELECT path, size, mtime_ns, %1 FROM tracks WHERE path IN (%2)")
                                  .arg(QLatin1String(kColumns), marks.join(u',')));
        for (int i = 0; i < chunk.size(); ++i) select.bind(i + 1, chunk[i]);
        while (select.step() == SQLITE_ROW) {
            sqlite3_stmt* s = select.get();
            const QString path = columnText(s, 0);
            const auto expected = wanted.value(path);
            if (sqlite3_column_int64(s, 1) == expected.first && sqlite3_column_int64(s, 2) == expected.second) {
                found.insert(path, readTagData(s, 3));
            }
        }
    }
    return found;
}

void LibraryDatabase::store(const QList<std::pair<FileKey, TagData>>& rows) {
    if (rows.isEmpty()) return;
    const double now = static_cast<double>(QDateTime::currentMSecsSinceEpoch()) / 1000.0;
    exec("BEGIN");
    try {
        Statement insert(db_, QStringLiteral("INSERT OR REPLACE INTO tracks (path, size, mtime_ns, %1, scanned_at) "
                                             "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)")
                                  .arg(QLatin1String(kColumns)));
        for (const auto& [key, d] : rows) {
            insert.bind(1, key.path);
            insert.bind(2, key.size);
            insert.bind(3, key.mtimeNs);
            insert.bind(4, static_cast<qint64>(d.ok ? 1 : 0));
            insert.bindText(5, d.title);
            insert.bindText(6, d.artist);
            insert.bindText(7, d.album);
            insert.bindText(8, d.albumArtist);
            insert.bindText(9, d.genre);
            insert.bindOptional(10, d.year);
            insert.bindOptional(11, d.trackNo);
            insert.bindOptional(12, d.discNo);
            insert.bindOptional(13, d.durationMs);
            insert.bindOptional(14, d.bitrate);
            insert.bindOptional(15, d.sampleRate);
            insert.bindOptional(16, d.channels);
            insert.bind(17, now);
            if (insert.step() != SQLITE_DONE) throw LibraryError(sqlite3_errmsg(db_));
            insert.reset();
        }
        exec("COMMIT");
    } catch (...) {
        exec("ROLLBACK");
        throw;
    }
    static_assert(kColumnCount + 4 == 17, "broj kolona i parametara se mora poklapati");
}

QList<LibraryRow> LibraryDatabase::rowsUnder(const QString& folder) const {
    // Opseg po primarnom ključu: „folder/“ ≤ path < „folder0“ ('0' je odmah iza '/').
    QString base = folder;
    while (base.size() > 1 && base.endsWith(u'/')) base.chop(1);
    const QString from = base == u"/" ? base : base + u'/';
    const QString to = base == u"/" ? QStringLiteral("0") : base + u'0';
    Statement select(db_, QStringLiteral("SELECT path, scanned_at, %1 FROM tracks WHERE path >= ? AND path < ?")
                              .arg(QLatin1String(kColumns)));
    select.bind(1, from);
    select.bind(2, to);
    QList<LibraryRow> rows;
    while (select.step() == SQLITE_ROW) {
        sqlite3_stmt* s = select.get();
        rows.append(LibraryRow{columnText(s, 0), readTagData(s, 2), sqlite3_column_double(s, 1)});
    }
    return rows;
}

QList<std::pair<QString, TagData>> LibraryDatabase::search(const SearchQuery& query, int limit) const {
    if (query.empty()) return {};
    const QString text = QStringLiteral(
        "aw_fold(coalesce(title,'') || ' ' || coalesce(artist,'') || ' ' || coalesce(album,'') || ' ' || "
        "coalesce(album_artist,'') || ' ' || coalesce(genre,'') || ' ' || coalesce(year,'') || ' ' || path)");
    static const QHash<QString, QString> columns{
        {QStringLiteral("title"), QStringLiteral("title")},       {QStringLiteral("artist"), QStringLiteral("artist")},
        {QStringLiteral("album"), QStringLiteral("album")},       {QStringLiteral("albumartist"), QStringLiteral("album_artist")},
        {QStringLiteral("genre"), QStringLiteral("genre")},       {QStringLiteral("year"), QStringLiteral("year")},
        {QStringLiteral("track"), QStringLiteral("track_no")},    {QStringLiteral("file"), QStringLiteral("path")},
        {QStringLiteral("path"), QStringLiteral("path")},
    };
    QStringList clauses{QStringLiteral("ok = 1")};
    QStringList params;
    for (const QString& term : query.terms) {
        clauses.append(text + QStringLiteral(" LIKE ? ESCAPE '\\'"));
        params.append(u'%' + escapeLike(term) + u'%');
    }
    for (const auto& [name, value] : query.fielded) {
        clauses.append(QStringLiteral("aw_fold(coalesce(%1,'')) LIKE ? ESCAPE '\\'").arg(columns.value(name)));
        params.append(u'%' + escapeLike(value) + u'%');
    }
    Statement select(db_, QStringLiteral("SELECT path, %1 FROM tracks WHERE %2 ORDER BY artist COLLATE NOCASE, "
                                         "album COLLATE NOCASE, disc_no, track_no, path LIMIT ?")
                              .arg(QLatin1String(kColumns), clauses.join(QStringLiteral(" AND "))));
    int index = 1;
    for (const QString& p : params) select.bind(index++, p);
    select.bind(index, static_cast<qint64>(limit));
    QList<std::pair<QString, TagData>> results;
    while (select.step() == SQLITE_ROW) results.append({columnText(select.get(), 0), readTagData(select.get(), 1)});
    return results;
}

void LibraryDatabase::forget(const QStringList& paths) {
    exec("BEGIN");
    try {
        Statement remove(db_, QStringLiteral("DELETE FROM tracks WHERE path = ?"));
        for (const QString& p : paths) {
            remove.bind(1, p);
            remove.step();
            remove.reset();
        }
        exec("COMMIT");
    } catch (...) {
        exec("ROLLBACK");
        throw;
    }
}

}  // namespace aw
