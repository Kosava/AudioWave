// cpp/gui/player/cover_art.cpp
#include "player/cover_art.h"

#include <algorithm>
#include <exception>

#include <QDir>
#include <QFileInfo>
#include <QLoggingCategory>

namespace aw {

Q_LOGGING_CATEGORY(lcCover, "audiowave.gui.player.cover_art")

const QStringList& folderImageNames() {
    static const QStringList names{QStringLiteral("cover"),    QStringLiteral("folder"),        QStringLiteral("front"),
                                   QStringLiteral("album"),    QStringLiteral("albumart"),      QStringLiteral("albumartsmall"),
                                   QStringLiteral("artwork")};
    return names;
}

QString findFolderImage(const QString& directory) {
    QDir dir(directory);
    if (directory.isEmpty() || !dir.exists()) return {};
    QHash<QString, QString> candidates;
    for (const QFileInfo& info : dir.entryInfoList(QDir::Files | QDir::Hidden)) {
        candidates.insert(info.fileName().toLower(), info.absoluteFilePath());
    }
    static const QStringList extensions{QStringLiteral(".jpg"), QStringLiteral(".jpeg"), QStringLiteral(".png"),
                                        QStringLiteral(".webp"), QStringLiteral(".bmp")};
    for (const QString& name : folderImageNames()) {
        for (const QString& extension : extensions) {
            const QString found = candidates.value(name + extension);
            if (!found.isEmpty()) return found;
        }
    }
    return {};
}

QImage loadCoverImage(const QString& uri, const CoverSource& embedded, int size) {
    std::optional<QByteArray> data;
    try {
        if (embedded) data = embedded(uri);
    } catch (const std::exception& error) {
        qCDebug(lcCover, "embedded cover failed for %s: %s", qUtf8Printable(uri), error.what());
    }
    QImage image = data && !data->isEmpty() ? QImage::fromData(*data) : QImage();
    if (image.isNull()) {
        const QString folderImage = findFolderImage(QFileInfo(uri).path());
        if (!folderImage.isEmpty()) image = QImage(folderImage);
    }
    if (image.isNull()) return {};
    if (std::max(image.width(), image.height()) > size) {
        image = image.scaled(size, size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    return image;
}

CoverLoader::CoverLoader(CoverSource embedded, int size, QObject* parent, int cacheSize)
    : QObject(parent), embedded_(std::move(embedded)), size_(size), cacheSize_(std::max(cacheSize, 1)) {
    pool_.setMaxThreadCount(1);
}

CoverLoader::~CoverLoader() { pool_.waitForDone(); }

void CoverLoader::request(const QString& uri) {
    if (cache_.contains(uri)) {
        order_.removeOne(uri);
        order_.append(uri);
        emit coverReady(uri, cache_.value(uri));
        return;
    }
    if (pending_.contains(uri)) return;
    pending_.insert(uri);
    const CoverSource embedded = embedded_;
    const int size = size_;
    pool_.start([this, uri, embedded, size] {
        const QImage image = loadCoverImage(uri, embedded, size);
        // Destruktor čeka da se zadatak završi, a red događaja odbacuje poruke obrisanom objektu.
        QMetaObject::invokeMethod(this, [this, uri, image] { onLoaded(uri, image); }, Qt::QueuedConnection);
    });
}

std::optional<QImage> CoverLoader::cached(const QString& uri) const {
    const auto it = cache_.constFind(uri);
    if (it == cache_.cend()) return std::nullopt;
    return *it;
}

void CoverLoader::invalidate(const QString& uri) {
    cache_.remove(uri);
    order_.removeOne(uri);
    if (pending_.contains(uri)) stale_.insert(uri);
    else request(uri);
}

void CoverLoader::onLoaded(const QString& uri, const QImage& image) {
    pending_.remove(uri);
    if (stale_.remove(uri)) { request(uri); return; }
    cache_.insert(uri, image);
    order_.removeOne(uri);
    order_.append(uri);
    while (order_.size() > cacheSize_) cache_.remove(order_.takeFirst());
    emit coverReady(uri, image);
}

}  // namespace aw
