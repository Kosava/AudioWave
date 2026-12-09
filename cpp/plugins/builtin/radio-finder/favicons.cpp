// cpp/plugins/builtin/radio-finder/favicons.cpp
#include "radio-finder/favicons.h"

#include <QImage>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPixmap>
#include <QUrl>

namespace aw::builtin {

FaviconLoader::FaviconLoader(QByteArray userAgent, QObject* parent) : QObject(parent), agent_(std::move(userAgent)) {}

QIcon FaviconLoader::icon(const QString& url) {
    if (url.isEmpty()) return {};
    const auto it = cache_.constFind(url);
    if (it != cache_.cend()) {
        order_.removeOne(url);
        order_.append(url);
        return *it;
    }
    if (!active_.contains(url) && !queue_.contains(url)) {
        queue_.append(url);
        next();
    }
    return {};
}

void FaviconLoader::close() {
    closed_ = true;
    queue_.clear();
    const QList<QNetworkReply*> replies = active_.values();
    for (QNetworkReply* reply : replies) reply->abort();
}

void FaviconLoader::next() {
    while (!queue_.isEmpty() && active_.size() < kFaviconMaxParallel && !closed_) {
        const QString url = queue_.takeFirst();
        QNetworkRequest request{QUrl(url)};
        request.setRawHeader("User-Agent", agent_);
        request.setTransferTimeout(kFaviconTimeoutMs);
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        if (nam_ == nullptr) nam_ = new QNetworkAccessManager(this);
        QNetworkReply* reply = nam_->get(request);
        active_.insert(url, reply);
        connect(reply, &QNetworkReply::downloadProgress, reply, [reply](qint64 received, qint64) {
            if (received > kFaviconMaxBytes) reply->abort();
        });
        connect(reply, &QNetworkReply::finished, this, [this, url, reply] { done(url, reply); });
    }
}

void FaviconLoader::done(const QString& url, QNetworkReply* reply) {
    active_.remove(url);
    reply->deleteLater();
    if (closed_) return;
    QIcon icon;
    if (reply->error() == QNetworkReply::NoError) {
        QImage image;
        if (image.loadFromData(reply->readAll()) && !image.isNull()) {
            image = image.scaled(kFaviconPx, kFaviconPx, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            icon = QIcon(QPixmap::fromImage(image));
        }
    }
    cache_.insert(url, icon);
    order_.removeOne(url);
    order_.append(url);
    while (order_.size() > kFaviconCacheSize) cache_.remove(order_.takeFirst());
    if (!icon.isNull()) emit iconReady(url, icon);
    next();
}

}  // namespace aw::builtin
