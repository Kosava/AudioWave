#pragma once
#include "library/tag_edit.h"
#include <QHash>
class QWidget;
namespace aw {
QList<TagData> musicBrainzResults(const QByteArray& json);
QHash<QString, TagData> editAudioFiles(QWidget* parent, const QStringList& paths,
    const QString& musicBrainz = QStringLiteral("https://musicbrainz.org"));
void showDuplicates(QWidget* parent, const QStringList& paths);
}
