// cpp/core/app/logging.h
// Logovanje: stderr i `$XDG_STATE_HOME/audiowave-next/logs/audiowave.log` (rotira se), u istom
// obliku kao Python verzija: „2026-10-25 02:41:00,123 INFO    audiowave.core…: poruka“.
#pragma once

#include <QString>

namespace aw {

inline constexpr qint64 kLogFileBytes = 1'000'000;
inline constexpr int kLogFileBackups = 3;

// level: "DEBUG", "INFO", "WARNING" ili "ERROR". `logFile` prazan = samo stderr.
void setupLogging(const QString& logFile, const QString& level = QStringLiteral("INFO"));

// Vraća Qt-ov podrazumevani handler (za testove).
void resetLogging();

}  // namespace aw
