// cpp/gui/dialogs/track_info_dialog.cpp
#include "dialogs/track_info_dialog.h"

#include <cmath>

#include <QClipboard>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QFormLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QPointer>
#include <QPushButton>
#include <QUrl>
#include <QVBoxLayout>

#include "player/track_text.h"
#include "util/time_format.h"

namespace aw {

namespace {

std::optional<qint64> bitrateKbps(std::optional<int> value) {
    if (!value.value_or(0)) return std::nullopt;
    // TagLib daje kbps, engine bps.
    return *value > 10'000 ? static_cast<qint64>(std::nearbyint(*value / 1000.0)) : *value;
}

QString netloc(const QString& uri) { return QUrl(uri).authority(); }

}  // namespace

QString humanSize(qint64 size) {
    double value = static_cast<double>(size);
    const char* units[] = {"B", "KB", "MB", "GB"};
    for (const char* unit : units) {
        const bool last = qstrcmp(unit, "GB") == 0;
        if (value < 1024 || last) {
            if (qstrcmp(unit, "B") == 0) return QStringLiteral("%1 B").arg(QString::number(value, 'f', 0));
            return QStringLiteral("%1 %2").arg(QString::number(value, 'f', 1), QString::fromLatin1(unit));
        }
        value /= 1024;
    }
    return QStringLiteral("%1 B").arg(size);
}

QList<InfoRow> trackInfoRows(const Track& track, const std::optional<EngineTrackInfo>& live, const QString& streamTitle) {
    QList<InfoRow> rows;
    auto add = [&rows](const char* section, const char* label, const QString& value) {
        rows.append(InfoRow{QString::fromUtf8(section), QString::fromUtf8(label), value});
    };
    if (track.isStream()) {
        const QUrl url(track.uri);
        QString name = track.title;
        if (name.isEmpty() && live) name = live->tags.station;
        if (name.isEmpty()) name = netloc(track.uri);
        add("Station", "Name", name);
        if (live && !live->tags.station.isEmpty() && live->tags.station != track.title) {
            add("Station", "Station says", live->tags.station);
        }
        if (!streamTitle.isEmpty()) add("Station", "Now playing", streamTitle);
        add("Stream", "URL", track.uri);
        add("Stream", "Server", netloc(track.uri));
        add("Stream", "Protocol", url.scheme().toUpper());
    } else {
        QString trackText;
        if (track.trackNo.value_or(0)) {
            trackText = QString::number(*track.trackNo);
            if (track.discNo.value_or(0)) trackText += QStringLiteral(" (disc %1)").arg(*track.discNo);
        }
        const std::pair<const char*, QString> tags[] = {
            {"Title", track.title},
            {"Artist", track.artist},
            {"Album", track.album},
            {"Album artist", track.albumArtist},
            {"Genre", track.genre},
            {"Year", track.year.value_or(0) ? QString::number(*track.year) : QString()},
            {"Track", trackText},
        };
        for (const auto& [label, value] : tags) {
            if (!value.isEmpty()) add("Tags", label, value);
        }
        if (rows.isEmpty()) add("Tags", "Title", track.displayTitle() + QStringLiteral(" (from the file name)"));
        if (track.durationMs.value_or(0)) add("Audio", "Duration", formatMs(track.durationMs));
        if (!track.codec.isEmpty()) add("Audio", "Format", track.codec.toUpper());
        if (track.sampleRate.value_or(0)) {
            add("Audio", "Sample rate", QString::number(*track.sampleRate / 1000.0, 'g', 6) + QStringLiteral(" kHz"));
        }
        if (track.channels.value_or(0)) {
            const int ch = *track.channels;
            add("Audio", "Channels", ch == 1 ? QStringLiteral("Mono") : ch == 2 ? QStringLiteral("Stereo") : QString::number(ch));
        }
        if (const auto kbps = bitrateKbps(track.bitrate)) add("Audio", "Bitrate", QStringLiteral("%1 kbps").arg(*kbps));
        const QFileInfo info(track.uri);
        add("File", "Name", info.fileName());
        add("File", "Folder", info.path());
        if (!info.exists()) {
            add("File", "Status", QStringLiteral("File not found"));
        } else {
            add("File", "Size", humanSize(info.size()));
            add("File", "Modified", info.lastModified().toString(QStringLiteral("yyyy-MM-dd HH:mm")));
        }
    }
    if (live) {
        const QString described = describeFormat(live->format);
        if (!described.isEmpty()) add("Playing now", "Decoded as", described);
        if (live->durationMs > 0 && track.isStream()) add("Playing now", "Duration", formatMs(live->durationMs));
        // ReplayGain: vrednosti iz fajla i ono što plejer stvarno primenjuje.
        const ReplayGainInfo& tags = live->replayGainTags;
        const auto db = [](float v) { return QString::asprintf("%+.2f dB", static_cast<double>(v)); };
        QStringList stored;
        if (tags.track_gain_db) stored.append(QStringLiteral("track ") + db(*tags.track_gain_db));
        if (tags.album_gain_db) stored.append(QStringLiteral("album ") + db(*tags.album_gain_db));
        if (!stored.isEmpty()) add("Playing now", "ReplayGain in file", stored.join(QStringLiteral(", ")));
        if (!live->replayGain.source.isEmpty()) {
            const QString source = live->replayGain.source == u"untagged" ? QStringLiteral("no ReplayGain in the file")
                                                                           : live->replayGain.source + QStringLiteral(" gain");
            add("Playing now", "Volume adjusted", db(static_cast<float>(live->replayGain.db)) + QStringLiteral(" (") +
                                                     source + u')');
        }
    }
    return rows;
}

TrackInfoDialog::TrackInfoDialog(TrackPtr track, const std::optional<EngineTrackInfo>& live, const QString& streamTitle,
                                 const CoverRequest& requestCover, QWidget* parent)
    : QDialog(parent), track_(std::move(track)) {
    setObjectName(QStringLiteral("trackInfoDialog"));
    setWindowTitle(track_->isStream() ? QStringLiteral("Station Info") : QStringLiteral("Track Info"));
    setMinimumWidth(520);
    rows_ = trackInfoRows(*track_, live, streamTitle);

    auto* heading = new QLabel(track_->isStream() && !streamTitle.isEmpty() ? streamTitle : track_->displayTitle(), this);
    QFont headingFont = font();
    headingFont.setPointSizeF(headingFont.pointSizeF() * 1.3);
    headingFont.setWeight(QFont::DemiBold);
    heading->setFont(headingFont);
    heading->setWordWrap(true);
    heading->setTextInteractionFlags(Qt::TextSelectableByMouse);

    cover = new QLabel(this);
    cover->setObjectName(QStringLiteral("trackInfoCover"));
    cover->setFixedSize(kTrackInfoCoverPx, kTrackInfoCoverPx);
    cover->setAlignment(Qt::AlignCenter);
    cover->hide();

    auto* details = new QWidget(this);
    auto* detailsLayout = new QVBoxLayout(details);
    detailsLayout->setContentsMargins(0, 0, 0, 0);
    QString section;
    QFormLayout* form = nullptr;
    for (const InfoRow& row : rows_) {
        if (row.section != section || form == nullptr) {
            section = row.section;
            auto* title = new QLabel(section, details);
            QFont titleFont = font();
            titleFont.setWeight(QFont::DemiBold);
            title->setFont(titleFont);
            detailsLayout->addSpacing(4);
            detailsLayout->addWidget(title);
            form = new QFormLayout;
            form->setLabelAlignment(Qt::AlignRight);
            detailsLayout->addLayout(form);
        }
        auto* text = new QLabel(row.value, details);
        text->setWordWrap(true);
        text->setTextInteractionFlags(Qt::TextSelectableByMouse);
        auto* caption = new QLabel(row.label + u':', details);
        caption->setForegroundRole(QPalette::PlaceholderText);
        form->addRow(caption, text);
    }
    detailsLayout->addStretch(1);

    auto* top = new QHBoxLayout;
    top->addWidget(details, 1);
    top->addWidget(cover, 0, Qt::AlignTop);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto* copy = new QPushButton(track_->isStream() ? QStringLiteral("Copy URL") : QStringLiteral("Copy Path"), this);
    copy->setObjectName(QStringLiteral("copyButton"));
    const QString uri = track_->uri;
    connect(copy, &QPushButton::clicked, this, [uri] { QGuiApplication::clipboard()->setText(uri); });
    buttons->addButton(copy, QDialogButtonBox::ActionRole);
    if (!track_->isStream()) {
        auto* folder = new QPushButton(QStringLiteral("Open Folder"), this);
        folder->setObjectName(QStringLiteral("openFolderButton"));
        const QString directory = QFileInfo(uri).path();
        folder->setEnabled(QFileInfo(directory).isDir());
        connect(folder, &QPushButton::clicked, this,
                [directory] { QDesktopServices::openUrl(QUrl::fromLocalFile(directory)); });
        buttons->addButton(folder, QDialogButtonBox::ActionRole);
    }

    auto* layout = new QVBoxLayout(this);
    layout->addWidget(heading);
    layout->addLayout(top);
    layout->addWidget(buttons);

    if (requestCover && !track_->isStream()) {
        QPointer<TrackInfoDialog> self(this);
        requestCover(uri, [self](const QImage& image) {
            if (self) self->showCover(image);
        });
    }
}

void TrackInfoDialog::showCover(const QImage& image) {
    if (image.isNull()) return;
    const qreal ratio = devicePixelRatioF();
    QPixmap pixmap = QPixmap::fromImage(image).scaled(static_cast<int>(kTrackInfoCoverPx * ratio),
                                                      static_cast<int>(kTrackInfoCoverPx * ratio), Qt::KeepAspectRatio,
                                                      Qt::SmoothTransformation);
    pixmap.setDevicePixelRatio(ratio);
    cover->setPixmap(pixmap);
    cover->show();
}

}  // namespace aw
