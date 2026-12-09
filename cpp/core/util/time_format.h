// cpp/core/util/time_format.h
// Formatiranje trajanja i pozicije reprodukcije za prikaz korisniku.
#pragma once

#include <optional>

#include <QString>

namespace aw {

inline const QString kUnknownTime = QStringLiteral("--:--");

// Vraća `m:ss` ili `h:mm:ss`; nepoznato ili negativno trajanje daje `--:--`.
QString formatMs(std::optional<qint64> ms);

}  // namespace aw
