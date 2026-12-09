// cpp/core/library/library_search.cpp
#include "library_search.h"

#include <QMetaObject>

#include "library/library_database.h"
#include "playlist/search.h"
#include "util/log.h"

namespace aw {

LibrarySearch::LibrarySearch(QString dbPath, QObject* parent) : QObject(parent), dbPath_(std::move(dbPath)) {
    qRegisterMetaType<aw::LibraryResults>();
    pool_.setMaxThreadCount(1);
}

LibrarySearch::~LibrarySearch() { pool_.waitForDone(); }

void LibrarySearch::search(const QString& text) {
    const int number = ++latest_;
    const QString path = dbPath_;
    pool_.start([this, number, text, path] {
        LibraryResults results;
        try {
            LibraryDatabase db(path);
            results = db.search(parseQuery(text), kResultLimit);
        } catch (const std::exception& e) {
            qCCritical(lcLibrary).noquote() << "library search failed:" << QString::fromUtf8(e.what());
        }
        QMetaObject::invokeMethod(this, [this, number, text, results] { onFinished(number, text, results); },
                                  Qt::QueuedConnection);
    });
}

bool LibrarySearch::wait(int timeoutMs) { return pool_.waitForDone(timeoutMs); }

void LibrarySearch::onFinished(int number, const QString& text, const LibraryResults& results) {
    if (number == latest_) emit resultsReady(text, results);
}

}  // namespace aw
