// cpp/plugins/builtin/radio-finder/station_info.cpp
#include "radio-finder/station_info.h"

#include <QClipboard>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGuiApplication>
#include <QLabel>
#include <QPushButton>
#include <QUrl>
#include <QVBoxLayout>

namespace aw::builtin {

QList<InfoRow> stationRows(const Station& station, const std::optional<plugin::Format>& live, const QString& streamTitle) {
    const QString st = QStringLiteral("Station");
    const QString stream = QStringLiteral("Stream");
    const QString directory = QStringLiteral("Radio Browser");
    const QString now = QStringLiteral("Playing now");
    QList<InfoRow> rows{{st, QStringLiteral("Name"), station.name}};
    if (!station.homepage.isEmpty()) rows.append({st, QStringLiteral("Homepage"), station.homepage});
    if (!station.country.isEmpty() || !station.countrycode.isEmpty()) {
        const QString country = station.country.isEmpty() ? station.countrycode : station.country;
        rows.append({st, QStringLiteral("Country"),
                     !station.countrycode.isEmpty() && !station.country.isEmpty()
                         ? QStringLiteral("%1 (%2)").arg(country, station.countrycode)
                         : country});
    }
    if (!station.language.isEmpty()) rows.append({st, QStringLiteral("Language"), station.language});
    if (!station.tags.isEmpty()) rows.append({st, QStringLiteral("Genres"), station.tagsText()});
    rows.append({stream, QStringLiteral("URL"), station.url});
    if (!station.formatText().isEmpty()) rows.append({stream, QStringLiteral("Format (directory)"), station.formatText()});
    rows.append({stream, QStringLiteral("Last check"),
                 station.ok ? QStringLiteral("OK") : QStringLiteral("Failed — the station may be offline")});
    rows.append({directory, QStringLiteral("Votes"), groupThousands(station.votes)});
    rows.append({directory, QStringLiteral("Plays"), groupThousands(station.clicks)});
    if (station.uuid != station.url) rows.append({directory, QStringLiteral("Station ID"), station.uuid});
    if (live) {
        if (!streamTitle.isEmpty()) rows.append({now, QStringLiteral("Song"), streamTitle});
        if (!live->station.isEmpty() && live->station != station.name) {
            rows.append({now, QStringLiteral("Station says"), live->station});
        }
        if (!live->description.isEmpty()) rows.append({now, QStringLiteral("Decoded as"), live->description});
    }
    return rows;
}

StationInfoDialog::StationInfoDialog(const Station& station, const std::optional<plugin::Format>& live,
                                     const QString& streamTitle, QWidget* parent)
    : QDialog(parent), rows(stationRows(station, live, streamTitle)) {
    setObjectName(QStringLiteral("stationInfoDialog"));
    setWindowTitle(QStringLiteral("Station Info"));
    setMinimumWidth(480);
    auto* layout = new QVBoxLayout(this);
    auto* heading = new QLabel(station.name, this);
    QFont headingFont = font();
    headingFont.setPointSizeF(headingFont.pointSizeF() * 1.3);
    headingFont.setWeight(QFont::DemiBold);
    heading->setFont(headingFont);
    heading->setWordWrap(true);
    layout->addWidget(heading);
    QString section;
    QFormLayout* form = nullptr;
    for (const InfoRow& row : rows) {
        if (row.section != section || form == nullptr) {
            section = row.section;
            auto* title = new QLabel(section, this);
            QFont bold = font();
            bold.setWeight(QFont::DemiBold);
            title->setFont(bold);
            layout->addSpacing(4);
            layout->addWidget(title);
            form = new QFormLayout;
            form->setLabelAlignment(Qt::AlignRight);
            layout->addLayout(form);
        }
        auto* text = new QLabel(row.value, this);
        text->setWordWrap(true);
        text->setTextInteractionFlags(Qt::TextSelectableByMouse);
        auto* caption = new QLabel(row.label + u':', this);
        caption->setForegroundRole(QPalette::PlaceholderText);
        form->addRow(caption, text);
    }
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto* copy = new QPushButton(QStringLiteral("Copy Stream URL"), this);
    const QString url = station.url;
    connect(copy, &QPushButton::clicked, this, [url] { QGuiApplication::clipboard()->setText(url); });
    buttons->addButton(copy, QDialogButtonBox::ActionRole);
    if (!station.homepage.isEmpty()) {
        auto* home = new QPushButton(QStringLiteral("Open Homepage"), this);
        const QString homepage = station.homepage;
        connect(home, &QPushButton::clicked, this, [homepage] { QDesktopServices::openUrl(QUrl(homepage)); });
        buttons->addButton(home, QDialogButtonBox::ActionRole);
    }
    layout->addWidget(buttons);
}

}  // namespace aw::builtin
