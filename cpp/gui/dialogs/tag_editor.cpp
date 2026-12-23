#include "dialogs/tag_editor.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QFormLayout>
#include <QImageReader>
#include <QIntValidator>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QProgressDialog>
#include <QPushButton>
#include <QThread>
#include <QUrlQuery>
#include <QVBoxLayout>
#include <taglib.h>

namespace aw {
QList<TagData> musicBrainzResults(const QByteArray& json) {
    QList<TagData> results;
    const auto records = QJsonDocument::fromJson(json).object().value(QStringLiteral("recordings")).toArray();
    for (const auto record : records) {
        const auto obj = record.toObject();
        TagData tags;
        tags.title = obj.value(QStringLiteral("title")).toString();
        if (tags.title.isEmpty()) continue;
        for (const auto credit : obj.value(QStringLiteral("artist-credit")).toArray()) {
            const auto part = credit.toObject();
            tags.artist += part.value(QStringLiteral("name")).toString() + part.value(QStringLiteral("joinphrase")).toString();
        }
        const auto releases = obj.value(QStringLiteral("releases")).toArray();
        if (releases.isEmpty()) results.append(tags);
        for (const auto release : releases) {
            TagData copy = tags;
            copy.album = release.toObject().value(QStringLiteral("title")).toString();
            const int year = release.toObject().value(QStringLiteral("date")).toString().left(4).toInt();
            if (year > 0) copy.year = year;
            if (!results.contains(copy)) results.append(copy);
            if (results.size() >= 100) return results;
        }
    }
    return results;
}

namespace {
QString number(std::optional<int> n) { return n ? QString::number(*n) : QString(); }

QString quoted(QString term) {
    term.replace(QStringLiteral("\\"), QStringLiteral("\\\\"));
    term.replace(QStringLiteral("\""), QStringLiteral("\\\""));
    return u'"' + term + u'"';
}

void lookup(QDialog& dialog, QFormLayout* form, QLineEdit* title, QLineEdit* artist, QLineEdit* album,
            QLineEdit* year, const QString& server) {
    auto* search = new QPushButton(QStringLiteral("Search MusicBrainz"));
    search->setObjectName(QStringLiteral("musicBrainzSearch"));
    auto* matches = new QComboBox;
    matches->setObjectName(QStringLiteral("musicBrainzResults"));
    matches->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    matches->setMinimumContentsLength(22);
    matches->addItem(QStringLiteral("Sends title and artist only when clicked"));
    form->addRow(search, matches);
    auto* manager = new QNetworkAccessManager(&dialog);
    QObject::connect(search, &QPushButton::clicked, &dialog, [=] {
        static QElapsedTimer last;
        if (title->text().trimmed().isEmpty()) {
            title->setFocus();
            title->setPlaceholderText(QStringLiteral("Enter a title to search"));
            return;
        }
        if (last.isValid() && last.elapsed() < 1100) return;
        last.start();
        const auto name = title->text().trimmed();
        auto query = QStringLiteral("recording:") + quoted(name);
        if (!artist->text().trimmed().isEmpty()) query += QStringLiteral(" AND artist:") + quoted(artist->text().trimmed());
        QUrl url(server + QStringLiteral("/ws/2/recording/"));
        QUrlQuery params;
        params.addQueryItem(QStringLiteral("query"), query);
        params.addQueryItem(QStringLiteral("fmt"), QStringLiteral("json"));
        params.addQueryItem(QStringLiteral("limit"), QStringLiteral("10"));
        url.setQuery(params);
        QNetworkRequest request(url);
        request.setRawHeader("User-Agent", "AudioWave/" AW_VERSION " (https://github.com/Kosava/AudioWave)");
        request.setTransferTimeout(12000);
        matches->clear();
        matches->addItem(QStringLiteral("Searching…"));
        search->setEnabled(false);
        auto* reply = manager->get(request);
        QObject::connect(reply, &QNetworkReply::downloadProgress, reply, [reply](qint64 n, qint64) {
            if (n > 4 * 1024 * 1024) reply->abort();
        });
        QObject::connect(reply, &QNetworkReply::finished, matches, [=] {
            reply->deleteLater();
            search->setEnabled(true);
            matches->clear();
            if (reply->error() != QNetworkReply::NoError) {
                const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                matches->addItem(status == 503 ? QStringLiteral("MusicBrainz is busy. Try again later.") : reply->errorString());
                return;
            }
            const auto list = musicBrainzResults(reply->readAll());
            matches->addItem(list.isEmpty() ? QStringLiteral("No matches") : QStringLiteral("Select a release to fill fields…"));
            for (const auto& t : list)
                matches->addItem(t.artist + QStringLiteral(" — ") + t.title + QStringLiteral(" · ") + t.album + u' ' + number(t.year),
                                 QVariant::fromValue(t));
        });
    });
    QObject::connect(matches, &QComboBox::activated, &dialog, [=](int index) {
        if (index <= 0) return;
        const auto t = matches->itemData(index).value<TagData>();
        title->setText(t.title);
        if (!t.artist.isEmpty()) artist->setText(t.artist);
        if (!t.album.isEmpty()) album->setText(t.album);
        if (t.year) year->setText(number(t.year));
    });
}

template<typename Work>
bool runJob(QWidget* parent, const QString& label, Work work) {
    QProgressDialog progress(label, QStringLiteral("Cancel"), 0, 0, parent);
    progress.setMinimumDuration(0);
    progress.setWindowModality(Qt::ApplicationModal);
    std::atomic_bool stop{false};
    auto* thread = QThread::create([&] { work(stop); });
    QObject::connect(thread, &QThread::finished, &progress, &QDialog::accept);
    thread->start();
    const int result = progress.exec();
    stop = true;
    thread->wait();
    delete thread;
    return result == QDialog::Accepted;
}
}

QHash<QString, TagData> editAudioFiles(QWidget* parent, const QStringList& paths, const QString& musicBrainz) {
    if (paths.isEmpty()) return {};
    const bool single = paths.size() == 1;
    const auto tags = single ? NativeMetadataReader().readBatch(paths).value(0) : TagData{};
    QDialog dialog(parent);
    dialog.setWindowTitle(QStringLiteral("Tag Editor"));
    dialog.setMinimumWidth(490);
    auto* layout = new QVBoxLayout(&dialog);
    auto* info = new QLabel(single ? QFileInfo(paths.first()).fileName() :
        QStringLiteral("%1 files · Only checked fields will change").arg(paths.size()));
    info->setTextFormat(Qt::PlainText);
    info->setWordWrap(true);
    layout->addWidget(info);
    auto* files = new QComboBox;
    files->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    files->addItems(paths);
    files->setToolTip(QStringLiteral("All listed files will be edited"));
    layout->addWidget(files);
    auto* form = new QFormLayout;
    layout->addLayout(form);
    QMap<QString, QPair<QCheckBox*, QLineEdit*>> fields;
    auto field = [&](const char* key, const char* label, const QString& value, int max = 0) {
        auto* check = new QCheckBox(QString::fromLatin1(label));
        auto* input = new QLineEdit(value);
        input->setObjectName(QString::fromLatin1(key));
        if (max) input->setValidator(new QIntValidator(1, max, input));
        if (!single) input->setPlaceholderText(QStringLiteral("Keep existing values"));
        QObject::connect(input, &QLineEdit::textChanged, check, [check] { check->setChecked(true); });
        fields.insert(QString::fromLatin1(key), {check, input});
        form->addRow(check, input);
        return input;
    };
    auto* title = field("TITLE", "Title", tags.title);
    auto* artist = field("ARTIST", "Artist", tags.artist);
    auto* album = field("ALBUM", "Album", tags.album);
    field("ALBUMARTIST", "Album artist", tags.albumArtist);
    field("GENRE", "Genre", tags.genre);
    auto* year = field("DATE", "Year", number(tags.year), 9999);
    field("TRACKNUMBER", "Track", number(tags.trackNo), 9999);
    field("DISCNUMBER", "Disc", number(tags.discNo), 999);
    if (single) lookup(dialog, form, title, artist, album, year, musicBrainz);
    TagPatch patch;
    auto* cover = new QLabel(QStringLiteral("Keep existing artwork"));
    if (single) {
        if (const auto embedded = NativeMetadataReader().readCover(paths.first())) {
            const auto image = QImage::fromData(*embedded);
            if (!image.isNull()) cover->setPixmap(QPixmap::fromImage(image.scaled(110, 110, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
        }
    }
    auto* choose = new QPushButton(QStringLiteral("Choose cover…"));
    form->addRow(choose, cover);
#if TAGLIB_MAJOR_VERSION < 2
    choose->setEnabled(false);
    cover->setText(QStringLiteral("Artwork editing requires TagLib 2"));
#endif
    QObject::connect(choose, &QPushButton::clicked, &dialog, [&] {
        const auto path = QFileDialog::getOpenFileName(&dialog, QStringLiteral("Front cover"), {}, QStringLiteral("Images (*.jpg *.jpeg *.png)"));
        if (path.isEmpty()) return;
        QFile file(path);
        QImageReader reader(path);
        const auto format = reader.format();
        const auto size = reader.size();
        if ((format != "jpeg" && format != "png") || !size.isValid() || qint64(size.width()) * size.height() > 32000000 ||
            file.size() > 16 * 1024 * 1024 || !file.open(QIODevice::ReadOnly)) {
            QMessageBox::warning(&dialog, QStringLiteral("Artwork"), QStringLiteral("Choose a valid JPEG or PNG up to 16 MiB and 32 megapixels."));
            return;
        }
        reader.setScaledSize(size.scaled(110, 110, Qt::KeepAspectRatio));
        const auto image = reader.read();
        if (image.isNull()) return;
        patch.cover = file.readAll();
        patch.mime = QStringLiteral("image/") + QString::fromLatin1(format);
        cover->setPixmap(QPixmap::fromImage(image));
    });
    auto* note = new QLabel(QStringLiteral("Checked empty fields are cleared. Originals are kept in .audiowave-backups beside each file. Restore undoes the last matching edit."));
    note->setWordWrap(true);
    layout->addWidget(note);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    auto* restore = buttons->addButton(QStringLiteral("Restore backup…"), QDialogButtonBox::ActionRole);
    layout->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(restore, &QPushButton::clicked, &dialog, [&] {
        if (QMessageBox::question(&dialog, QStringLiteral("Restore"), QStringLiteral("Restore matching backups for %1 files?").arg(paths.size()),
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes) dialog.done(2);
    });
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        patch.fields.clear();
        for (auto it = fields.cbegin(); it != fields.cend(); ++it) {
            if (!it.value().first->isChecked()) continue;
            auto* edit = it.value().second;
            if (!edit->text().isEmpty() && !edit->hasAcceptableInput()) {
                edit->setFocus();
                return;
            }
            patch.fields.insert(it.key(), edit->text().trimmed());
        }
        if (patch.fields.isEmpty() && patch.cover.isEmpty()) {
            QMessageBox::information(&dialog, QStringLiteral("Tag Editor"), QStringLiteral("Select a field or choose a cover first."));
            return;
        }
        if (!single && QMessageBox::question(&dialog, QStringLiteral("Batch edit"),
            QStringLiteral("Apply these changes to all %1 listed files?").arg(paths.size()),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
        dialog.accept();
    });
    const int choice = dialog.exec();
    if (!choice) return {};
    QHash<QString, TagData> changes;
    QStringList errors;
    runJob(parent, QStringLiteral("Processing %1 files…").arg(paths.size()), [&](const std::atomic_bool& stop) {
        for (const auto& path : paths) {
            if (stop) break;
            const auto result = editTags(path, patch, choice == 2);
            if (result.error.isEmpty()) changes.insert(path, result.tags);
            else errors.append(path + QStringLiteral(" — ") + result.error);
        }
    });
    if (!errors.isEmpty() || changes.size() != paths.size())
        QMessageBox::warning(parent, QStringLiteral("Tag Editor"), QStringLiteral("Completed %1 of %2 files.\n").arg(changes.size()).arg(paths.size()) + errors.mid(0, 8).join(u'\n'));
    return changes;
}

void showDuplicates(QWidget* parent, const QStringList& paths) {
    DuplicateReport report;
    if (!runJob(parent, QStringLiteral("Comparing file contents…"), [&](const std::atomic_bool& stop) {
        report = findDuplicates(paths, stop);
    })) return;
    QDialog dialog(parent);
    dialog.setWindowTitle(QStringLiteral("Duplicate files"));
    dialog.resize(720, 400);
    auto* layout = new QVBoxLayout(&dialog);
    layout->addWidget(new QLabel(QStringLiteral("%1 groups · %2 unreadable · Double-click a file to open its folder.")
        .arg(report.groups.size()).arg(report.unreadable.size())));
    auto* list = new QListWidget;
    layout->addWidget(list);
    for (const auto& group : report.groups) {
        auto* header = new QListWidgetItem(QStringLiteral("%1 identical files").arg(group.size()), list);
        header->setFlags(Qt::NoItemFlags);
        list->addItems(group);
    }
    QObject::connect(list, &QListWidget::itemActivated, &dialog, [](QListWidgetItem* item) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(item->text()).absolutePath()));
    });
    dialog.exec();
}
}
