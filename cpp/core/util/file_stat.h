// cpp/core/util/file_stat.h
// Podaci o fajlu (postoji li, folder/fajl, veličina, vreme izmene u ns) na Linux-u i Windows-u.
//
// Na Linux-u je to stat(2) kao ranije (i nanosekunde izmene, isto što je Python os.stat davao), a
// na Windows-u GetFileAttributesExW sa putanjom u UTF-16, pa rade i putanje sa „čćžšđ“.
#pragma once

#include <QString>

namespace aw {

struct FileStat {
    bool isDir = false;
    bool isFile = false;
    qint64 size = 0;
    qint64 mtimeNs = 0;   // nanosekunde od 1970. (na Windows-u preciznost 100 ns)
};

// false ako putanja ne postoji ili nije dostupna. Simboličke veze se prate.
bool statPath(const QString& path, FileStat& out);

}  // namespace aw
