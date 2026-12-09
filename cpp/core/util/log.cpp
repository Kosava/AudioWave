// cpp/core/util/log.cpp
#include "log.h"

namespace aw {

// Podrazumevano se loguje od nivoa „info“ (kao Python INFO); --log-level menja pravila u aplikaciji.
Q_LOGGING_CATEGORY(lcConfig, "audiowave.core.settings.config", QtInfoMsg)
Q_LOGGING_CATEGORY(lcSession, "audiowave.core.session.session_store", QtInfoMsg)
Q_LOGGING_CATEGORY(lcPlayback, "audiowave.core.playback.controller", QtInfoMsg)
Q_LOGGING_CATEGORY(lcScan, "audiowave.core.library.scan_job", QtInfoMsg)
Q_LOGGING_CATEGORY(lcLibrary, "audiowave.core.library.library_database", QtInfoMsg)
Q_LOGGING_CATEGORY(lcMetadata, "audiowave.core.library.metadata_service", QtInfoMsg)
Q_LOGGING_CATEGORY(lcApp, "audiowave.app.application", QtInfoMsg)
Q_LOGGING_CATEGORY(lcSingleInstance, "audiowave.app.single_instance", QtInfoMsg)

}  // namespace aw
