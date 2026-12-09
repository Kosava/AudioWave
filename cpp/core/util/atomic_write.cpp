// cpp/core/util/atomic_write.cpp
#include "atomic_write.h"

#include <cerrno>
#include <cstdio>
#include <system_error>

#ifndef _WIN32
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>

namespace aw {

#ifdef _WIN32

// Windows: QSaveFile piše u privremeni fajl i zamenjuje stari jednim potezom (MoveFileEx/ReplaceFile).
void atomicWriteBytes(const QString& path, const QByteArray& data) {
    const QFileInfo info(path);
    if (!QDir().mkpath(info.absolutePath())) {
        throw std::system_error(EACCES, std::generic_category(), "cannot create directory for " + path.toStdString());
    }
    QSaveFile file(info.absoluteFilePath());
    if (!file.open(QIODevice::WriteOnly)) {
        throw std::system_error(EACCES, std::generic_category(),
                                "cannot write " + path.toStdString() + ": " + file.errorString().toStdString());
    }
    if (file.write(data) != data.size() || !file.commit()) {
        throw std::system_error(EIO, std::generic_category(),
                                "cannot replace " + path.toStdString() + ": " + file.errorString().toStdString());
    }
}

#else

namespace {

constexpr mode_t kDefaultFileMode = 0644;

[[noreturn]] void fail(const char* what, const QString& path, int error) {
    throw std::system_error(error, std::generic_category(),
                            std::string(what) + " " + QFile::encodeName(path).toStdString());
}

// Upisuje i sam unos u direktorijumu, da preimenovanje preživi nestanak struje.
void fsyncDirectory(const QByteArray& directory) {
    const int fd = ::open(directory.constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0) return;
    ::fsync(fd);
    ::close(fd);
}

}  // namespace

void atomicWriteBytes(const QString& path, const QByteArray& data) {
    const QFileInfo info(path);
    const QString dirPath = info.absolutePath();
    if (!QDir().mkpath(dirPath)) fail("cannot create directory for", path, errno ? errno : EACCES);

    const QByteArray target = QFile::encodeName(info.absoluteFilePath());
    const QByteArray dir = QFile::encodeName(dirPath);

    mode_t mode = kDefaultFileMode;
    struct stat st {};
    if (::stat(target.constData(), &st) == 0) mode = st.st_mode & 07777;

    QByteArray tmpl = dir + "/." + QFile::encodeName(info.fileName()) + ".XXXXXX.tmp";
    const int fd = ::mkostemps(tmpl.data(), 4, O_CLOEXEC);
    if (fd < 0) fail("cannot create temporary file for", path, errno);

    auto cleanup = [&](const char* what) {
        const int error = errno;
        ::close(fd);
        ::unlink(tmpl.constData());
        fail(what, path, error);
    };

    const char* p = data.constData();
    qsizetype left = data.size();
    while (left > 0) {
        const ssize_t n = ::write(fd, p, static_cast<size_t>(left));
        if (n < 0) {
            if (errno == EINTR) continue;
            cleanup("cannot write");
        }
        p += n;
        left -= n;
    }
    if (::fsync(fd) != 0) cleanup("cannot sync");
    if (::fchmod(fd, mode) != 0) cleanup("cannot set permissions of");
    if (::close(fd) != 0) {
        const int error = errno;
        ::unlink(tmpl.constData());
        fail("cannot close", path, error);
    }
    if (::rename(tmpl.constData(), target.constData()) != 0) {
        const int error = errno;
        ::unlink(tmpl.constData());
        fail("cannot replace", path, error);
    }
    fsyncDirectory(dir);
}

#endif

void atomicWriteText(const QString& path, const QString& text) {
    atomicWriteBytes(path, text.toUtf8());
}

}  // namespace aw
