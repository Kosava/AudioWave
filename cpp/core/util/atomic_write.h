// cpp/core/util/atomic_write.h
// Atomično upisivanje fajlova: privremeni fajl, fsync, pa zamena, tako da prekid nikad ne ostavi polovičan fajl.
#pragma once

#include <QByteArray>
#include <QString>

namespace aw {

// Upisuje `data` u `path` atomično; postojeća prava pristupa fajla se zadržavaju.
// Baca std::system_error ako upis ne uspe (fajl na disku tada ostaje netaknut).
void atomicWriteBytes(const QString& path, const QByteArray& data);

// Tekstualna varijanta (UTF-8).
void atomicWriteText(const QString& path, const QString& text);

}  // namespace aw
