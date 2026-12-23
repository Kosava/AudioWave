#include "radio_tools.h"
#include "radio_recorder.h"
#include <QApplication>
#include <QDateTime>
#include <QDialog>
#include <QDir>
#include <QFileDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QMainWindow>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QSaveFile>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace aw {
namespace {
class RadioHistory : public QObject {
    QString path_;
    QJsonArray items_;
    bool valid_ = true;
    bool save(const QJsonArray& next) {
        if (!valid_) return false;
        QDir().mkpath(QFileInfo(path_).absolutePath());
        QSaveFile out(path_);
        const auto bytes = QJsonDocument(next).toJson(QJsonDocument::Compact);
        if (!out.open(QIODevice::WriteOnly) || out.write(bytes) != bytes.size() || !out.commit()) return false;
        items_ = next;
        return true;
    }
public:
    RadioHistory(const QString& path, QObject* parent) : QObject(parent), path_(path) {
        QFile file(path_);
        if (!file.exists()) return;
        valid_ = file.open(QIODevice::ReadOnly);
        if (!valid_) return;
        const auto doc = QJsonDocument::fromJson(file.readAll());
        valid_ = doc.isArray();
        items_ = doc.array();
    }
    void add(const QString& station, const QString& title) {
        auto next = items_;
        next.prepend(QJsonObject{{QStringLiteral("station"), station}, {QStringLiteral("title"), title},
                                 {QStringLiteral("time"), QDateTime::currentMSecsSinceEpoch()}});
        while (next.size() > 1000) next.removeLast();
        if (!save(next)) qWarning("Cannot save radio history");
    }
    void show(QWidget* window) {
        QDialog dialog(window);
        dialog.setWindowTitle(QStringLiteral("Radio history"));
        dialog.resize(720, 460);
        auto* layout = new QVBoxLayout(&dialog);
        auto* search = new QLineEdit;
        search->setPlaceholderText(QStringLiteral("Search station or title…"));
        auto* table = new QTreeWidget;
        table->setHeaderLabels({QStringLiteral("Played"), QStringLiteral("Station"), QStringLiteral("Song")});
        table->setRootIsDecorated(false);
        table->setColumnWidth(0, 150);
        table->setColumnWidth(1, 175);
        auto* clear = new QPushButton(QStringLiteral("Clear radio history…"));
        layout->addWidget(search);
        layout->addWidget(table);
        layout->addWidget(clear);
        auto fill = [=, this] {
            table->clear();
            for (const auto item : items_) {
                const auto row = item.toObject();
                const auto title = row.value(u"title").toString();
                const auto station = row.value(u"station").toString();
                if (!(station + u' ' + title).contains(search->text(), Qt::CaseInsensitive)) continue;
                const auto date = QDateTime::fromMSecsSinceEpoch(row.value(u"time").toInteger());
                new QTreeWidgetItem(table, {date.toString(QStringLiteral("yyyy-MM-dd HH:mm")), station, title});
            }
        };
        fill();
        connect(search, &QLineEdit::textChanged, &dialog, fill);
        connect(clear, &QPushButton::clicked, &dialog, [&] {
            if (QMessageBox::question(&dialog, dialog.windowTitle(), QStringLiteral("Clear all radio titles?"),
                    QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes) {
                if (!save({})) QMessageBox::warning(&dialog, dialog.windowTitle(), QStringLiteral("Cannot clear history."));
                fill();
            }
        });
        dialog.exec();
    }
};
}

void installRadioTools(QMainWindow* window, QMenu* menu, PlaybackController* c, const QString& path) {
    auto* recorder = new RadioRecorder(c, window);
    auto* history = new RadioHistory(path, window);
    auto* record = menu->addAction(QStringLiteral("Record radio…"));
    record->setObjectName(QStringLiteral("recordRadio"));
    auto* split = menu->addAction(QStringLiteral("Split recording by song (ICY)"));
    split->setCheckable(true);
    split->setChecked(true);
    auto* indicator = new QPushButton(QStringLiteral("● REC · Stop"));
    indicator->setStyleSheet(QStringLiteral("color:#e34a52;font-weight:bold;"));
    window->statusBar()->addPermanentWidget(indicator);
    indicator->hide();
    QObject::connect(indicator, &QPushButton::clicked, recorder, &RadioRecorder::stop);
    QObject::connect(qApp, &QApplication::aboutToQuit, recorder, &RadioRecorder::stop);
    QObject::connect(record, &QAction::triggered, recorder, [=] {
        if (recorder->active()) { recorder->stop(); return; }
        if (!c->track() || !c->track()->uri.contains(QStringLiteral("://")) || c->state() != PlaybackState::Playing) {
            window->statusBar()->showMessage(QStringLiteral("Play a radio station first."), 5000);
            return;
        }
        const auto path = QFileDialog::getExistingDirectory(window, QStringLiteral("Save stereo WAV recordings in…"),
            QStandardPaths::writableLocation(QStandardPaths::MusicLocation));
        if (!path.isEmpty() && !recorder->start(path, split->isChecked()))
            window->statusBar()->showMessage(QStringLiteral("Could not start recording."), 7000);
    });
    QObject::connect(recorder, &RadioRecorder::changed, window, [=](bool active) {
        record->setText(active ? QStringLiteral("Stop recording") : QStringLiteral("Record radio…"));
        indicator->setVisible(active);
        split->setEnabled(!active);
    });
    QObject::connect(recorder, &RadioRecorder::error, window, [=](const QString& text) {
        window->statusBar()->showMessage(text, 15000);
    });
    QObject::connect(c, &PlaybackController::streamTitleChanged, history, [=](const QString& title) {
        const auto& track = c->track();
        if (title.trimmed().isEmpty() || !track || !track->uri.contains(QStringLiteral("://"))) return;
        history->add(track->tags.station.isEmpty() ? QUrl(track->uri).host() : track->tags.station, title.trimmed());
    });
    menu->addAction(QStringLiteral("Radio history…"), history, [=] { history->show(window); });
}
}
