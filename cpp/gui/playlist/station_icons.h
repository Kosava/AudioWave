// cpp/gui/playlist/station_icons.h
// Ikonice (logotipi) radio stanica u plejlistama.
//
// Plugin koji dodaje stanicu (Radio Finder) javi i adresu njenog logotipa (Playlists::setStreamIcon).
// Par „stream → adresa logotipa“ se pamti u fajlu, a umanjen logotip u kešu na disku, pa se ikonice
// vide i posle restarta i bez mreže. Logotip se učitava u pozadini (najviše 4 istovremeno); mnogi su
// pokvareni ili ogromni, pa se preveliki prekidaju, a neuspeli se ne traže ponovo do restarta.
#pragma once

#include <QHash>
#include <QIcon>
#include <QImage>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTimer>

class QNetworkAccessManager;
class QNetworkReply;

namespace aw {

class StationIcons : public QObject {
    Q_OBJECT

public:
    static constexpr int kIconPx = 40;               // čuva se 2× veće od prikaza (HiDPI)
    static constexpr int kMaxParallel = 4;
    static constexpr qint64 kMaxBytes = 512 * 1024;
    static constexpr int kTimeoutMs = 8000;
    static constexpr int kMaxStations = 2000;        // najstariji parovi se zaboravljaju

    // `listFile`: JSON sa parovima stream → logotip; `cacheDir`: umanjeni logotipi (PNG).
    // Prazne putanje = samo u memoriji (testovi, prozor bez servisa).
    StationIcons(QString listFile, QString cacheDir, QObject* parent = nullptr);
    ~StationIcons() override;

    // Pamti logotip stanice (prazna adresa briše par). Učitava ga ako ga još nema.
    void setIconUrl(const QString& streamUri, const QString& iconUrl);
    QString iconUrl(const QString& streamUri) const { return urls_.value(streamUri); }
    // Ikona stanice ili prazna (nema logotipa, još se učitava ili nije uspelo).
    QIcon icon(const QString& streamUri);
    // Logotip zadat direktno (testovi, ili plugin koji ga već ima u memoriji).
    void setImage(const QString& streamUri, const QImage& image);
    // Odmah upisuje listu na disk (inače se upisuje malo posle izmene i pri zatvaranju).
    void flush();

signals:
    void iconReady(const QString& streamUri);

private:
    void load();
    void request(const QString& iconUrl);
    void next();
    void done(const QString& iconUrl, QNetworkReply* reply);
    void store(const QString& iconUrl, const QImage& image);
    QString cacheFile(const QString& iconUrl) const;

    QString listFile_;
    QString cacheDir_;
    QHash<QString, QString> urls_;     // stream → adresa logotipa
    QStringList order_;                // redosled dodavanja (najstariji prvi)
    QHash<QString, QIcon> icons_;      // adresa logotipa → ikona
    QSet<QString> failed_;
    QStringList queue_;
    QHash<QString, QNetworkReply*> active_;
    QNetworkAccessManager* nam_ = nullptr;
    QTimer saveTimer_;
    bool closed_ = false;
};

}  // namespace aw
