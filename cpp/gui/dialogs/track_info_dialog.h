// cpp/gui/dialogs/track_info_dialog.h
// Track Info (desni klik → Track Info…, Alt+Enter): tagovi, format i fajl pesme, odnosno podaci o
// radio streamu. Ako pesma upravo svira, prikazuje i ono što je engine stvarno otvorio.
#pragma once

#include <functional>
#include <optional>

#include <QDialog>
#include <QImage>
#include <QLabel>
#include <QList>

#include "model/track.h"
#include "playback/audio_engine.h"

namespace aw {

inline constexpr int kTrackInfoCoverPx = 160;

struct InfoRow {
    QString section;
    QString label;
    QString value;
    bool operator==(const InfoRow&) const = default;
};

QString humanSize(qint64 size);
// Sadržaj dijaloga, bez Qt widgeta (lako se testira).
QList<InfoRow> trackInfoRows(const Track& track, const std::optional<EngineTrackInfo>& live = std::nullopt,
                             const QString& streamTitle = {});

using CoverRequest = std::function<void(const QString& uri, std::function<void(const QImage&)> deliver)>;

class TrackInfoDialog : public QDialog {
    Q_OBJECT

public:
    TrackInfoDialog(TrackPtr track, const std::optional<EngineTrackInfo>& live = std::nullopt,
                    const QString& streamTitle = {}, const CoverRequest& requestCover = {}, QWidget* parent = nullptr);

    const QList<InfoRow>& rows() const { return rows_; }
    void showCover(const QImage& image);

    QLabel* cover;

private:
    TrackPtr track_;
    QList<InfoRow> rows_;
};

}  // namespace aw
