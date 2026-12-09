// cpp/core/util/file_stat.cpp
#include "util/file_stat.h"

#ifdef _WIN32
#include <windows.h>

#include <QDir>
#else
#include <sys/stat.h>

#include <QFile>
#endif

namespace aw {

bool statPath(const QString& path, FileStat& out) {
    out = FileStat{};
#ifdef _WIN32
    const std::wstring native = QDir::toNativeSeparators(path).toStdWString();
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!GetFileAttributesExW(native.c_str(), GetFileExInfoStandard, &data)) return false;
    out.isDir = (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    out.isFile = !out.isDir && (data.dwFileAttributes & FILE_ATTRIBUTE_DEVICE) == 0;
    out.size = (static_cast<qint64>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
    // FILETIME: 100 ns od 1601-01-01; razlika do 1970. je 11 644 473 600 s.
    const qint64 ticks = (static_cast<qint64>(data.ftLastWriteTime.dwHighDateTime) << 32) | data.ftLastWriteTime.dwLowDateTime;
    out.mtimeNs = (ticks - 116444736000000000LL) * 100;
    return true;
#else
    struct stat st {};
    if (::stat(QFile::encodeName(path).constData(), &st) != 0) return false;
    out.isDir = S_ISDIR(st.st_mode);
    out.isFile = S_ISREG(st.st_mode);
    out.size = static_cast<qint64>(st.st_size);
    out.mtimeNs = static_cast<qint64>(st.st_mtim.tv_sec) * 1000000000LL + st.st_mtim.tv_nsec;
    return true;
#endif
}

}  // namespace aw
