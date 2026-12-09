// cpp/plugins/builtin/radio-finder/favicons.h
// Logotipi stanica: učitavaju se u pozadini (najviše 4 istovremeno), umanjuju i čuvaju u memoriji.
// Mnogi logotipi su pokvareni ili ogromni, pa se preveliki prekidaju, a neuspeli se pamte da se ne
// bi tražili ponovo.
#pragma once

#include <optional>

#include <QHash>
#include <QIcon>
#include <QList>
#include <QObject>
#include <QStringList>

class QNetworkAccessManager;
class QNetworkReply;

namespace aw::builtin {

inline constexpr int kFaviconMaxParallel = 4;
inline constexpr qint64 kFaviconMaxBytes = 512 * 1024;
inline constexpr int kFaviconTimeoutMs = 8000;
inline constexpr int kFaviconCacheSize = 600;
inline constexpr int kFaviconPx = 40;   // čuva se 2× veće od prikaza, za HiDPI ekrane

class FaviconLoader : public QObject {
    Q_OBJECT

public:
    explicit FaviconLoader(QByteArray userAgent, QObject* parent = nullptr);

    // Ikona iz keša; ako je nema, zakazuje učitavanje (stiže kroz iconReady). Prazna = nema (još).
    QIcon icon(const QString& url);
    // Nova lista stanica: logotipi starih koji još čekaju više nisu potrebni.
    void clearQueue() { queue_.clear(); }
    void close();

signals:
    void iconReady(const QString& url, const QIcon& icon);

private:
    void next();
    void done(const QString& url, QNetworkReply* reply);

    QByteArray agent_;
    QNetworkAccessManager* nam_ = nullptr;
    QHash<QString, QIcon> cache_;   // prazna ikona = neuspelo (ne traži se ponovo)
    QStringList order_;             // najstariji prvi (LRU)
    QStringList queue_;
    QHash<QString, QNetworkReply*> active_;
    bool closed_ = false;
};

}  // namespace aw::builtin
