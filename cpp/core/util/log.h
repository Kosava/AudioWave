// cpp/core/util/log.h
// Kategorije logovanja; imena prate Python logere (npr. „audiowave.core.settings.config“),
// pa log izgleda isto kao ranije.
#pragma once

#include <QLoggingCategory>

namespace aw {

Q_DECLARE_LOGGING_CATEGORY(lcConfig)
Q_DECLARE_LOGGING_CATEGORY(lcSession)
Q_DECLARE_LOGGING_CATEGORY(lcPlayback)
Q_DECLARE_LOGGING_CATEGORY(lcScan)
Q_DECLARE_LOGGING_CATEGORY(lcLibrary)
Q_DECLARE_LOGGING_CATEGORY(lcMetadata)
Q_DECLARE_LOGGING_CATEGORY(lcApp)
Q_DECLARE_LOGGING_CATEGORY(lcSingleInstance)

}  // namespace aw
