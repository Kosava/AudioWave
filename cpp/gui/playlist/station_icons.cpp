// cpp/gui/playlist/station_icons.cpp
#include "playlist/station_icons.h"

#include <system_error>

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLoggingCategory>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPainter>

#include "util/atomic_write.h"

namespace aw {

Q_LOGGING_CATEGORY(lcStationIcons, "audiowave.gui.station_icons")

namespace {

// Logotip u kvadratu kIconPx × kIconPx (proporcije se čuvaju, višak je providan).
QImage squared(const QImage& source) {
    const int px = StationIcons::kIconPx;
    QImage out(px, px, QImage::Format_ARGB32_Premultiplied);
    out.fill(Qt::transparent);
    const QImage scaled = source.scaled(px, px, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    QPainter painter(&out);
    painter.drawImage((px - scaled.width()) / 2, (px - scaled.height()) / 2, scaled);
    return out;
}

}  // namespace

StationIcons::StationIcons(QString listFile, QString cacheDir, QObject* parent)
    : QObject(parent), listFile_(std::move(listFile)), cacheDir_(std::move(cacheDir)) {
    saveTimer_.setSingleShot(true);
    saveTimer_.setInterval(800);
    connect(&saveTimer_, &QTimer::timeout, this, &StationIcons::flush);
    load();
}

StationIcons::~StationIcons() {
    closed_ = true;
    for (QNetworkReply* reply : std::as_const(active_)) reply->abort();
    if (saveTimer_.isActive()) flush();
}

void StationIcons::load() {
    if (listFile_.isEmpty()) return;
    QFile file(listFile_);
    if (!file.open(QIODevice::ReadOnly)) return;
    const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
    const QJsonObject stations = root.value(QStringLiteral("stations")).toObject();
    for (auto it = stations.begin(); it != stations.end(); ++it) {
        const QString url = it.value().toString();
        if (it.key().isEmpty() || url.isEmpty()) continue;
        urls_.insert(it.key(), url);
        order_.append(it.key());
    }
}

void StationIcons::flush() {
    saveTimer_.stop();
    if (listFile_.isEmpty()) return;
    QJsonObject stations;
    for (const QString& stream : std::as_const(order_)) stations.insert(stream, urls_.value(stream));
    const QJsonObject root{{QStringLiteral("schema"), 1}, {QStringLiteral("stations"), stations}};
    QDir().mkpath(QFileInfo(listFile_).absolutePath());
    try {
        atomicWriteBytes(listFile_, QJsonDocument(root).toJson(QJsonDocument::Indented));
    } catch (const std::system_error& error) {
        qCWarning(lcStationIcons, "cannot save %s: %s", qUtf8Printable(listFile_), error.what());
    }
}

void StationIcons::setIconUrl(const QString& streamUri, const QString& iconUrl) {
    const QString url = iconUrl.trimmed();
    if (streamUri.isEmpty() || urls_.value(streamUri) == url) return;
    order_.removeAll(streamUri);
    if (url.isEmpty()) {
        urls_.remove(streamUri);
    } else {
        urls_.insert(streamUri, url);
        order_.append(streamUri);
        while (order_.size() > kMaxStations) urls_.remove(order_.takeFirst());
    }
    saveTimer_.start();
    if (!url.isEmpty()) {
        if (icons_.contains(url)) {
            emit iconReady(streamUri);
        } else {
            icon(streamUri);   // zakazuje učitavanje
        }
    }
}

void StationIcons::setImage(const QString& streamUri, const QImage& image) {
    QString url = urls_.value(streamUri);
    if (url.isEmpty()) {
        url = QStringLiteral("image:") + streamUri;
        urls_.insert(streamUri, url);
    }
    icons_.insert(url, QIcon(QPixmap::fromImage(squared(image))));
    emit iconReady(streamUri);
}

QIcon StationIcons::icon(const QString& streamUri) {
    const QString url = urls_.value(streamUri);
    if (url.isEmpty()) return {};
    if (const auto it = icons_.constFind(url); it != icons_.constEnd()) return it.value();
    if (failed_.contains(url)) return {};
    // Keš na disku: logotip se ne preuzima ponovo posle restarta.
    const QString cached = cacheFile(url);
    if (!cached.isEmpty() && QFileInfo::exists(cached)) {
        const QImage image(cached);
        if (!image.isNull()) {
            const QIcon loaded(QPixmap::fromImage(image));
            icons_.insert(url, loaded);
            return loaded;
        }
    }
    request(url);
    return {};
}

QString StationIcons::cacheFile(const QString& iconUrl) const {
    if (cacheDir_.isEmpty()) return {};
    const QByteArray hash = QCryptographicHash::hash(iconUrl.toUtf8(), QCryptographicHash::Sha1).toHex();
    return cacheDir_ + QChar(u'/') + QString::fromLatin1(hash) + QStringLiteral(".png");
}

void StationIcons::request(const QString& iconUrl) {
    if (closed_ || active_.contains(iconUrl) || queue_.contains(iconUrl)) return;
    const QUrl url(iconUrl);
    if (!url.isValid() || (url.scheme() != u"http" && url.scheme() != u"https" && url.scheme() != u"file")) {
        failed_.insert(iconUrl);
        return;
    }
    queue_.append(iconUrl);
    next();
}

void StationIcons::next() {
    while (!closed_ && active_.size() < kMaxParallel && !queue_.isEmpty()) {
        const QString iconUrl = queue_.takeFirst();
        if (nam_ == nullptr) nam_ = new QNetworkAccessManager(this);
        QNetworkRequest request{QUrl(iconUrl)};
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        request.setTransferTimeout(kTimeoutMs);
        request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("AudioWaveNext (station icons)"));
        QNetworkReply* reply = nam_->get(request);
        active_.insert(iconUrl, reply);
        connect(reply, &QNetworkReply::downloadProgress, reply, [reply](qint64 received, qint64 total) {
            if (received > kMaxBytes || total > kMaxBytes) reply->abort();   // ogroman „logotip“
        });
        connect(reply, &QNetworkReply::finished, this, [this, iconUrl, reply] { done(iconUrl, reply); });
    }
}

void StationIcons::done(const QString& iconUrl, QNetworkReply* reply) {
    active_.remove(iconUrl);
    reply->deleteLater();
    if (closed_) return;
    QImage image;
    if (reply->error() == QNetworkReply::NoError) image = QImage::fromData(reply->readAll());
    if (image.isNull()) {
        failed_.insert(iconUrl);
        qCDebug(lcStationIcons, "no icon from %s", qUtf8Printable(iconUrl));
    } else {
        store(iconUrl, squared(image));
    }
    next();
}

void StationIcons::store(const QString& iconUrl, const QImage& image) {
    icons_.insert(iconUrl, QIcon(QPixmap::fromImage(image)));
    const QString cached = cacheFile(iconUrl);
    if (!cached.isEmpty() && QDir().mkpath(cacheDir_) && !image.save(cached, "PNG")) {
        qCWarning(lcStationIcons, "cannot save %s", qUtf8Printable(cached));
    }
    for (auto it = urls_.cbegin(); it != urls_.cend(); ++it) {
        if (it.value() == iconUrl) emit iconReady(it.key());
    }
}

}  // namespace aw
