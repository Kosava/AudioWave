// cpp/gui/player/cover_art.h
// Omot albuma: ugrađena slika iz fajla (FFmpeg), a ako je nema — slika iz foldera (cover.jpg i slično).
//
// Učitavanje ide u pozadinskoj niti; poslednjih nekoliko omota čuva se u memoriji, pa povratak
// na istu pesmu ili album ne čita fajl ponovo.
#pragma once

#include <functional>
#include <optional>

#include <QByteArray>
#include <QHash>
#include <QImage>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <QThreadPool>

namespace aw {

inline constexpr int kCoverCacheSize = 48;

// Ugrađen omot iz fajla (poziva se iz pozadinske niti, mora biti bezbedno za to).
using CoverSource = std::function<std::optional<QByteArray>(const QString& uri)>;

const QStringList& folderImageNames();   // cover, folder, front…
// Prva slika iz foldera po uobičajenim imenima (bez obzira na velika i mala slova); prazno ako je nema.
QString findFolderImage(const QString& directory);
// Ugrađen omot ili slika iz foldera, umanjena na `size` piksela (najduža stranica). Null ako nema omota.
QImage loadCoverImage(const QString& uri, const CoverSource& embedded, int size);

class CoverLoader : public QObject {
    Q_OBJECT

public:
    // `cacheSize`: koliko omota se čuva u memoriji (biblioteka sa mrežom albuma traži više).
    explicit CoverLoader(CoverSource embedded, int size = 256, QObject* parent = nullptr,
                         int cacheSize = kCoverCacheSize);
    ~CoverLoader() override;

    void invalidate(const QString& uri);
    int size() const { return size_; }
    // Učitava omot; rezultat stiže signalom coverReady (odmah, ako je u kešu).
    void request(const QString& uri);
    // Omot iz memorije, bez učitavanja i bez signala (null = još nije učitan ili nema omota).
    std::optional<QImage> cached(const QString& uri) const;
    bool wait(int timeoutMs = 5000) { return pool_.waitForDone(timeoutMs); }

signals:
    void coverReady(const QString& uri, const QImage& image);   // null slika = nema omota

private:
    void onLoaded(const QString& uri, const QImage& image);

    CoverSource embedded_;
    int size_;
    int cacheSize_;
    QHash<QString, QImage> cache_;
    QStringList order_;   // od najstarijeg ka najnovijem
    QSet<QString> pending_;
    QSet<QString> stale_;
    QThreadPool pool_;
};

}  // namespace aw
