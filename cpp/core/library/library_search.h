// cpp/core/library/library_search.h
// Pretraga cele biblioteke (svih fajlova koje je aplikacija pročitala) u pozadinskoj niti.
//
// Svaki upit otvara sopstvenu, kratkotrajnu vezu ka library.db. Ako korisnik nastavi da
// kuca, rezultati starijih upita se odbacuju.
#pragma once

#include <utility>

#include <QList>
#include <QObject>
#include <QString>
#include <QThreadPool>

#include "library/tag_data.h"

namespace aw {

using LibraryResults = QList<std::pair<QString, TagData>>;

class LibrarySearch : public QObject {
    Q_OBJECT

public:
    static constexpr int kResultLimit = 5000;

    explicit LibrarySearch(QString dbPath, QObject* parent = nullptr);
    ~LibrarySearch() override;

    void search(const QString& text);
    bool wait(int timeoutMs = 5000);

signals:
    void resultsReady(const QString& text, const aw::LibraryResults& results);

private:
    void onFinished(int number, const QString& text, const LibraryResults& results);

    QString dbPath_;
    int latest_ = 0;
    QThreadPool pool_;
};

}  // namespace aw

Q_DECLARE_METATYPE(aw::LibraryResults)
