// cpp/core/util/time_format.cpp
#include "time_format.h"

namespace aw {

QString formatMs(std::optional<qint64> ms) {
    if (!ms || *ms < 0) return kUnknownTime;
    const qint64 total = *ms / 1000;
    const qint64 hours = total / 3600;
    const qint64 minutes = (total % 3600) / 60;
    const qint64 seconds = total % 60;
    if (hours) {
        return QStringLiteral("%1:%2:%3").arg(hours).arg(minutes, 2, 10, QChar(u'0')).arg(seconds, 2, 10, QChar(u'0'));
    }
    return QStringLiteral("%1:%2").arg(minutes).arg(seconds, 2, 10, QChar(u'0'));
}

}  // namespace aw
