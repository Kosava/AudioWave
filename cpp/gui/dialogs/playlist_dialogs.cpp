// cpp/gui/dialogs/playlist_dialogs.cpp
#include "dialogs/playlist_dialogs.h"

#include <algorithm>

#include <QDir>
#include <QFileDialog>
#include <QMessageBox>

#include "model/formats.h"

namespace aw {

const QList<std::pair<QString, PlaylistFormat>>& saveFilters() {
    static const QList<std::pair<QString, PlaylistFormat>> filters{
        {QStringLiteral("M3U8 playlist (*.m3u8)"), PlaylistFormat::M3U8},
        {QStringLiteral("PLS playlist (*.pls)"), PlaylistFormat::PLS},
        {QStringLiteral("M3U playlist (*.m3u)"), PlaylistFormat::M3U},
        {QStringLiteral("AudioWave playlist (*.awpl)"), PlaylistFormat::AWPL},
    };
    return filters;
}

QString openPlaylistFilter() { return QStringLiteral("Playlists (*.m3u8 *.m3u *.pls *.awpl);;All files (*)"); }

QString audioFilter() {
    QStringList extensions(audioExtensions().cbegin(), audioExtensions().cend());
    std::sort(extensions.begin(), extensions.end());
    QStringList patterns;
    for (const QString& e : extensions) patterns.append(QStringLiteral("*.") + e);
    return QStringLiteral("Audio files (%1);;All files (*)").arg(patterns.join(u' '));
}

std::pair<QString, PlaylistFormat> resolveSaveTarget(const QString& path, const QString& chosenFilter) {
    if (const auto format = formatForPath(path)) return {path, *format};
    PlaylistFormat format = PlaylistFormat::M3U8;
    for (const auto& [filter, f] : saveFilters()) {
        if (filter == chosenFilter) format = f;
    }
    return {path + formatExtension(format), format};
}

SaveChoice askSaveChanges(QWidget* parent, const Playlist& playlist) {
    QMessageBox box(parent);
    box.setIcon(QMessageBox::Warning);
    box.setWindowTitle(QStringLiteral("Unsaved Changes"));
    box.setText(QStringLiteral("Playlist “%1” has unsaved changes.").arg(playlist.name()));
    box.setInformativeText(QStringLiteral("Do you want to save them?"));
    box.setStandardButtons(QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
    box.setDefaultButton(QMessageBox::Save);
    const int result = box.exec();
    if (result == QMessageBox::Save) return SaveChoice::Save;
    if (result == QMessageBox::Discard) return SaveChoice::Discard;
    return SaveChoice::Cancel;
}

bool confirm(QWidget* parent, const QString& title, const QString& text) {
    return QMessageBox::question(parent, title, text, QMessageBox::Yes | QMessageBox::No, QMessageBox::No) ==
           QMessageBox::Yes;
}

std::optional<std::pair<QString, PlaylistFormat>> chooseSavePath(QWidget* parent, const Playlist& playlist,
                                                                 const QString& startDir) {
    const QString suggested = !playlist.filePath().isEmpty()
                                  ? playlist.filePath()
                                  : QDir(startDir).filePath(playlist.name() + QStringLiteral(".m3u8"));
    QString preferred = saveFilters().first().first;
    QStringList filters;
    for (const auto& [filter, format] : saveFilters()) {
        filters.append(filter);
        if (formatName(format) == playlist.fileFormat()) preferred = filter;
    }
    QString chosen = preferred;
    const QString path = QFileDialog::getSaveFileName(parent, QStringLiteral("Save Playlist As"), suggested,
                                                      filters.join(QStringLiteral(";;")), &chosen);
    if (path.isEmpty()) return std::nullopt;
    return resolveSaveTarget(path, chosen);
}

QString choosePlaylistFile(QWidget* parent, const QString& startDir) {
    return QFileDialog::getOpenFileName(parent, QStringLiteral("Open Playlist"), startDir, openPlaylistFilter());
}

QStringList chooseAudioFiles(QWidget* parent, const QString& startDir) {
    return QFileDialog::getOpenFileNames(parent, QStringLiteral("Add Files"), startDir, audioFilter());
}

QString chooseFolder(QWidget* parent, const QString& startDir, bool recursive) {
    const QString title = recursive ? QStringLiteral("Add Folder (Including Subfolders)") : QStringLiteral("Add Folder");
    return QFileDialog::getExistingDirectory(parent, title, startDir);
}

}  // namespace aw
