#include "tag_edit.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QSaveFile>
#include <QSet>
#include <QTemporaryFile>
#include <fileref.h>
#include <tpropertymap.h>
#include "metadata.h"

namespace aw {
namespace {
using Hash = QCryptographicHash;

QByteArray transfer(const QString& path, QFileDevice* dest = nullptr, const std::atomic_bool* cancel = nullptr) {
    QFile in(path);
    if (!in.open(QIODevice::ReadOnly)) return {};
    Hash hash(Hash::Sha256);
    QByteArray buffer(256 * 1024, Qt::Uninitialized);
    for (;;) {
        if (cancel && cancel->load()) return {};
        const auto n = in.read(buffer.data(), buffer.size());
        if (n < 0) return {};
        if (n == 0) break;
        if (dest && dest->write(buffer.constData(), n) != n) return {};
        hash.addData(QByteArrayView(buffer.constData(), n));
    }
    return hash.result().toHex();
}

bool update(const QString& path, const TagPatch& patch, bool verify) {
#ifdef _WIN32
    const auto name = path.toStdWString();
#else
    const auto name = QFile::encodeName(path);
#endif
    TagLib::FileRef file(name.data(), false);
    if (file.isNull()) return false;
    auto props = file.file()->properties();
    for (auto it = patch.fields.cbegin(); it != patch.fields.cend(); ++it) {
        const TagLib::String key(it.key().toStdString(), TagLib::String::UTF8);
        const TagLib::String value(it.value().toStdString(), TagLib::String::UTF8);
        if (verify) {
            if (value.isEmpty() ? props.contains(key) : (!props.contains(key) || props[key].isEmpty() || props[key].front() != value))
                return false;
        } else if (value.isEmpty()) props.erase(key);
        else props.replace(key, TagLib::StringList(value));
    }
    if (!verify && !patch.fields.isEmpty() && !file.file()->setProperties(props).isEmpty()) return false;
    if (!patch.cover.isEmpty()) {
#if TAGLIB_MAJOR_VERSION >= 2
        const TagLib::ByteVector bytes(patch.cover.constData(), static_cast<unsigned int>(patch.cover.size()));
        auto pictures = file.complexProperties("PICTURE");
        if (verify) {
            for (auto picture : pictures)
                if (picture["data"].toByteVector() == bytes) return true;
            return false;
        }
        TagLib::VariantMap cover;
        cover["data"] = bytes;
        cover["mimeType"] = TagLib::String(patch.mime.toStdString());
        cover["pictureType"] = TagLib::String("Front Cover");
        cover["description"] = TagLib::String();
        TagLib::List<TagLib::VariantMap> next;
        next.append(cover);
        for (auto picture : pictures)
            if (picture["pictureType"].toString() != "Front Cover") next.append(picture);
        if (!file.setComplexProperties("PICTURE", next)) return false;
#else
        return false;
#endif
    }
    return verify || file.save();
}

EditResult failure(const QString& message) { return {message, {}, {}}; }
}

EditResult editTags(const QString& path, const TagPatch& patch, bool restore) try {
    const QFileInfo info(path);
    if (!info.isFile() || info.isSymLink() || !info.isWritable()) return failure(QStringLiteral("Expected a writable local file"));
    if (!restore && patch.fields.isEmpty() && patch.cover.isEmpty()) return failure(QStringLiteral("No changes selected"));
    const QString dir = info.absolutePath();
    const QDir backups(dir + QStringLiteral("/.audiowave-backups"));
    const QString key = QString::fromLatin1(Hash::hash(info.fileName().toUtf8(), Hash::Sha256).toHex());
    QTemporaryFile temp(dir + QStringLiteral("/.aw-edit-XXXXXX.") + info.suffix());
    if (!temp.open()) return failure(temp.errorString());
    const auto before = transfer(path, restore ? nullptr : &temp);
    if (before.isEmpty() || !temp.flush()) return failure(QStringLiteral("Cannot copy original"));
    const auto stage = temp.fileName();
    temp.close();
    QString source = stage;
    QString backup;
    QByteArray after;
    if (restore) {
        const auto matches = backups.entryList({key + u'-' + QString::fromLatin1(before) + QStringLiteral("-*.bak")},
                                               QDir::Files | QDir::NoSymLinks, QDir::Time);
        if (matches.isEmpty()) return failure(QStringLiteral("No matching backup. The file may have changed."));
        source = backups.filePath(matches.first());
        after = matches.first().section(u'-', -1).chopped(4).toLatin1();
        if (after.size() != 64) return failure(QStringLiteral("Invalid backup name"));
    } else {
        if (!update(stage, patch, false) || !update(stage, patch, true) || !read_tags(stage.toStdString()).ok)
            return failure(QStringLiteral("Cannot verify tags or artwork for this format"));
        after = transfer(stage);
        if (after.isEmpty()) return failure(QStringLiteral("Cannot read edited copy"));
        if (after == before) return {{}, {}, TagData::fromNative(read_tags(path.toStdString()))};
        if (!QDir().mkpath(backups.path())) return failure(QStringLiteral("Cannot create backup folder"));
        backup = backups.filePath(key + u'-' + QString::fromLatin1(after) + u'-' + QString::fromLatin1(before) + QStringLiteral(".bak"));
        if (!QFile::exists(backup) && !QFile::copy(path, backup)) return failure(QStringLiteral("Cannot create backup"));
        if (QFileInfo(backup).isSymLink() || transfer(backup) != before) return failure(QStringLiteral("Backup verification failed"));
    }
    QSaveFile output(path);
    if (!output.open(QIODevice::WriteOnly)) return failure(output.errorString());
    if (transfer(source, &output) != after) return failure(QStringLiteral("Copy or backup verification failed"));
    if (QFileInfo(path).isSymLink() || transfer(path) != before) return failure(QStringLiteral("File changed during edit"));
    if (!output.commit()) return failure(output.errorString());
    return {{}, restore ? source : backup, TagData::fromNative(read_tags(path.toStdString()))};
} catch (...) {
    return failure(QStringLiteral("Cannot process audio file"));
}

DuplicateReport findDuplicates(const QStringList& paths, const std::atomic_bool& cancel) {
    DuplicateReport report;
    QMap<qint64, QStringList> sizes;
    QSet<QString> seen;
    for (const auto& path : paths) {
        if (cancel) return {};
        QFileInfo info(path);
        if (!info.isFile() || !info.isReadable()) report.unreadable.append(path);
        else if (!seen.contains(info.canonicalFilePath())) {
            seen.insert(info.canonicalFilePath());
            sizes[info.size()].append(path);
        }
    }
    for (const auto& group : std::as_const(sizes)) {
        if (group.size() < 2) continue;
        QMap<QByteArray, QStringList> hashes;
        for (const auto& path : group) {
            if (cancel) return {};
            const auto hash = transfer(path, nullptr, &cancel);
            if (hash.isEmpty()) report.unreadable.append(path);
            else hashes[hash].append(path);
        }
        for (const auto& files : std::as_const(hashes))
            if (files.size() > 1) report.groups.append(files);
    }
    return report;
}
}
