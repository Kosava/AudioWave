// cpp/core/settings/paths.cpp
#include "paths.h"

#include <QDir>

namespace aw {

namespace {

QString envValue(const QHash<QString, QString>* env, const char* name) {
    if (env) return env->value(QString::fromLatin1(name));
    return qEnvironmentVariable(name);
}

// XDG direktorijum; relativne vrednosti se ignorišu, kako specifikacija nalaže.
[[maybe_unused]] QString xdgDir(const QHash<QString, QString>* env, const char* var, const QString& home, const char* fallback) {
    const QString value = envValue(env, var);
    if (!value.isEmpty() && QDir::isAbsolutePath(value)) return QDir::cleanPath(value);
    return QDir::cleanPath(home + u'/' + QString::fromLatin1(fallback));
}

}  // namespace

AppPaths AppPaths::fromEnvironment(const QHash<QString, QString>* env, const QString& appId) {
#ifdef _WIN32
    // Windows: podešavanja u %APPDATA% (prate korisnika), podaci, keš i logovi u %LOCALAPPDATA%.
    // AUDIOWAVE_HOME (npr. za prenosivu verziju ili testove) zamenjuje oba.
    const QString portable = envValue(env, "AUDIOWAVE_HOME");
    QString roaming = envValue(env, "APPDATA");
    QString local = envValue(env, "LOCALAPPDATA");
    if (!portable.isEmpty()) roaming = local = portable;
    if (roaming.isEmpty()) roaming = QDir::homePath() + QStringLiteral("/AppData/Roaming");
    if (local.isEmpty()) local = QDir::homePath() + QStringLiteral("/AppData/Local");
    roaming = QDir::fromNativeSeparators(QDir::cleanPath(roaming)) + u'/' + appId;
    local = QDir::fromNativeSeparators(QDir::cleanPath(local)) + u'/' + appId;
    return AppPaths{roaming, local + QStringLiteral("/data"), local + QStringLiteral("/cache"), local + QStringLiteral("/state")};
#else
    QString home = envValue(env, "HOME");
    if (home.isEmpty()) home = QDir::homePath();
    const QString suffix = u'/' + appId;
    return AppPaths{
        xdgDir(env, "XDG_CONFIG_HOME", home, ".config") + suffix,
        xdgDir(env, "XDG_DATA_HOME", home, ".local/share") + suffix,
        xdgDir(env, "XDG_CACHE_HOME", home, ".cache") + suffix,
        xdgDir(env, "XDG_STATE_HOME", home, ".local/state") + suffix,
    };
#endif
}

void AppPaths::ensure() const {
    for (const QString& dir : {configDir, dataDir, cacheDir, logDir()}) QDir().mkpath(dir);
}

}  // namespace aw
