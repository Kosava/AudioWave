#pragma once
#include <QMap>
#include <QStringList>
#include <atomic>
#include "library/tag_data.h"

namespace aw {
struct TagPatch {
    QMap<QString, QString> fields;
    QByteArray cover;
    QString mime;
};
struct EditResult {
    QString error;
    QString backup;
    TagData tags;
};
EditResult editTags(const QString& path, const TagPatch& patch, bool restore = false);
struct DuplicateReport {
    QList<QStringList> groups;
    QStringList unreadable;
};
DuplicateReport findDuplicates(const QStringList& paths, const std::atomic_bool& cancel);
}
