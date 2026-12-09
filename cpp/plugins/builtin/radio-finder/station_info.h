// cpp/plugins/builtin/radio-finder/station_info.h
// Station Info (desni klik na stanicu): podaci iz Radio Browser-a i, ako stanica svira, šta engine
// stvarno prima (format, ime koje stanica javlja, trenutna pesma).
#pragma once

#include <optional>

#include <QDialog>
#include <QList>

#include <audiowave/plugin_api.h>

#include "radio-finder/stations.h"

namespace aw::builtin {

struct InfoRow {
    QString section;
    QString label;
    QString value;
};

QList<InfoRow> stationRows(const Station& station, const std::optional<plugin::Format>& live = std::nullopt,
                           const QString& streamTitle = {});

class StationInfoDialog : public QDialog {
    Q_OBJECT

public:
    StationInfoDialog(const Station& station, const std::optional<plugin::Format>& live = std::nullopt,
                      const QString& streamTitle = {}, QWidget* parent = nullptr);

    QList<InfoRow> rows;
};

}  // namespace aw::builtin
