// cpp/gui/dialogs/playlist_dialogs.h
// Dijalozi za plejliste: otvaranje, čuvanje, pitanje o nesačuvanim izmenama i potvrda brisanja.
#pragma once

#include <optional>
#include <utility>

#include <QList>
#include <QString>
#include <QStringList>
#include <QWidget>

#include "playlist/playlist.h"
#include "playlist/serializers/base.h"

namespace aw {

enum class SaveChoice { Save, Discard, Cancel };

// Filteri dijaloga za čuvanje, redom („M3U8 playlist (*.m3u8)“ → format).
const QList<std::pair<QString, PlaylistFormat>>& saveFilters();
QString openPlaylistFilter();
QString audioFilter();

// Putanja i format iz izbora u dijalogu: ekstenzija iz imena pobeđuje filter, a ako je nema, dodaje se.
std::pair<QString, PlaylistFormat> resolveSaveTarget(const QString& path, const QString& chosenFilter);

SaveChoice askSaveChanges(QWidget* parent, const Playlist& playlist);
bool confirm(QWidget* parent, const QString& title, const QString& text);
std::optional<std::pair<QString, PlaylistFormat>> chooseSavePath(QWidget* parent, const Playlist& playlist,
                                                                 const QString& startDir);
QString choosePlaylistFile(QWidget* parent, const QString& startDir);
QStringList chooseAudioFiles(QWidget* parent, const QString& startDir);
QString chooseFolder(QWidget* parent, const QString& startDir, bool recursive);

}  // namespace aw
