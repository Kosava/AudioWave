// cpp/core/app/logging.cpp
#include "logging.h"

#include <cstdio>
#include <cstdlib>
#include <mutex>

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLoggingCategory>

namespace aw {

namespace {

struct LogState {
    std::mutex mutex;
    QString path;
    QFile file;
};

LogState& state() {
    static LogState s;
    return s;
}

const char* levelName(QtMsgType type) {
    switch (type) {
    case QtDebugMsg: return "DEBUG  ";
    case QtInfoMsg: return "INFO   ";
    case QtWarningMsg: return "WARNING";
    case QtCriticalMsg: return "ERROR  ";
    case QtFatalMsg: return "CRITICAL";
    }
    return "INFO   ";
}

// RotatingFileHandler: audiowave.log → .1 → .2 → .3 (najstariji se briše).
void rotateLocked(LogState& s) {
    s.file.close();
    QFile::remove(s.path + QStringLiteral(".%1").arg(kLogFileBackups));
    for (int i = kLogFileBackups - 1; i >= 1; --i) {
        const QString from = s.path + QStringLiteral(".%1").arg(i);
        if (QFile::exists(from)) QFile::rename(from, s.path + QStringLiteral(".%1").arg(i + 1));
    }
    QFile::rename(s.path, s.path + QStringLiteral(".1"));
    s.file.setFileName(s.path);
    if (!s.file.open(QIODevice::Append | QIODevice::Text)) {
        std::fprintf(stderr, "file logging disabled after rotation: %s\n", qPrintable(s.file.errorString()));
    }
}

void handler(QtMsgType type, const QMessageLogContext& context, const QString& message) {
    const QString name = context.category && qstrcmp(context.category, "default") != 0
                             ? QString::fromLatin1(context.category)
                             : QStringLiteral("audiowave");
    const QByteArray line = (QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss,zzz")) + u' ' +
                             QLatin1String(levelName(type)) + u' ' + name + QStringLiteral(": ") + message + u'\n')
                                .toUtf8();
    LogState& s = state();
    {
        const std::lock_guard<std::mutex> lock(s.mutex);
        std::fwrite(line.constData(), 1, static_cast<size_t>(line.size()), stderr);
        std::fflush(stderr);
        if (s.file.isOpen()) {
            if (s.file.size() + line.size() > kLogFileBytes) rotateLocked(s);
            if (s.file.isOpen()) {
                s.file.write(line);
                s.file.flush();
            }
        }
    }
    if (type == QtFatalMsg) std::abort();
}

}  // namespace

void setupLogging(const QString& logFile, const QString& level) {
    LogState& s = state();
    {
        const std::lock_guard<std::mutex> lock(s.mutex);
        s.file.close();
        s.path = logFile;
        if (!logFile.isEmpty()) {
            QDir().mkpath(QFileInfo(logFile).absolutePath());
            s.file.setFileName(logFile);
            if (!s.file.open(QIODevice::Append | QIODevice::Text)) {
                std::fprintf(stderr, "file logging disabled: %s\n", qPrintable(s.file.errorString()));
            }
        }
    }
    // Pravila po nivou za sve kategorije aplikacije (Qt-ove interne poruke ostaju na upozorenjima).
    const QString upper = level.toUpper();
    QString rules = QStringLiteral("audiowave.*.debug=%1\naudiowave.*.info=%2\naudiowave.*.warning=%3\n");
    rules = rules.arg(upper == u"DEBUG" ? QStringLiteral("true") : QStringLiteral("false"),
                      upper == u"DEBUG" || upper == u"INFO" ? QStringLiteral("true") : QStringLiteral("false"),
                      upper == u"ERROR" ? QStringLiteral("false") : QStringLiteral("true"));
    QLoggingCategory::setFilterRules(rules);
    qInstallMessageHandler(handler);
}

void resetLogging() {
    qInstallMessageHandler(nullptr);
    LogState& s = state();
    const std::lock_guard<std::mutex> lock(s.mutex);
    s.file.close();
}

}  // namespace aw
