// cpp/core/model/formats.h
// Ekstenzije audio fajlova i plejlista koje aplikacija prihvata pri dodavanju.
#pragma once

#include <QSet>
#include <QString>

namespace aw {

// Formati koje FFmpeg pouzdano dekodira kao čist audio.
const QSet<QString>& audioExtensions();
const QSet<QString>& playlistExtensions();

// Ekstenzija bez tačke, malim slovima (PurePath(name).suffix).
QString fileExtension(const QString& name);

bool isAudioFile(const QString& name);
bool isPlaylistFile(const QString& name);

}  // namespace aw
