#include "radio_recorder.h"
#include <QDataStream>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QtEndian>
#include <algorithm>
#include <array>
#include <cmath>

namespace aw {
namespace {
bool header(QFile& file, int rate) {
    const auto bytes = static_cast<quint32>(std::max<qint64>(0, file.pos() - 44));
    if (!file.seek(0)) return false;
    QDataStream stream(&file);
    stream.setByteOrder(QDataStream::LittleEndian);
    stream.writeRawData("RIFF", 4);
    stream << quint32(bytes + 36);
    stream.writeRawData("WAVEfmt ", 8);
    stream << quint32(16) << quint16(1) << quint16(2) << quint32(rate) << quint32(rate * 4) << quint16(4) << quint16(16);
    stream.writeRawData("data", 4);
    stream << bytes;
    return stream.status() == QDataStream::Ok && file.flush();
}

QString safeName(QString title) {
    title.replace(QRegularExpression(QStringLiteral(R"([^\p{L}\p{N} ._()-])")), QStringLiteral("_"));
    return title.simplified().left(54);
}
}

RadioRecorder::RadioRecorder(PlaybackController* c, QObject* parent) : QObject(parent), controller_(c) {
    connect(c, &PlaybackController::trackChanged, this, [this](const EngineTrackInfo& info) {
        if (active() && info.requestId != request_) stop();
    });
    connect(c, &PlaybackController::stateChanged, this, [this](PlaybackState state) {
        if (state == PlaybackState::Stopped || state == PlaybackState::Opening) stop();
    });
    connect(c, &PlaybackController::streamTitleChanged, this, [this](const QString& title) {
        if (!active() || title.trimmed().isEmpty() || controller_->currentRequestId() != request_) return;
        std::lock_guard lock(mutex_);
        title_ = title.trimmed();
    });
}

RadioRecorder::~RadioRecorder() {
    blockSignals(true);
    stop();
}

bool RadioRecorder::start(const QString& directory, bool split) {
    const auto track = controller_->track();
    if (active() || !track || !track->uri.contains(QStringLiteral("://")) ||
        controller_->state() != PlaybackState::Playing || !QDir(directory).exists()) return false;
    engine_ = controller_->captureEngine();
    if (!engine_) return false;
    request_ = track->requestId;
    const int rate = engine_->start_capture(request_);
    if (!rate) return false;
    title_ = controller_->streamTitle().trimmed();
    if (title_.isEmpty()) title_ = track->tags.station;
    stopping_ = false;
    failure_.clear();
    worker_ = QThread::create([this, rate, directory, split] { writeStream(engine_, rate, directory, split); });
    connect(worker_, &QThread::finished, this, [this, id = request_] {
        if (active() && request_ == id && worker_->isFinished()) stop();
    }, Qt::QueuedConnection);
    worker_->start();
    emit changed(true);
    return true;
}

void RadioRecorder::stop() {
    if (!worker_) return;
    engine_->stop_capture();
    stopping_ = true;
    worker_->wait();
    delete worker_;
    worker_ = nullptr;
    emit changed(false);
    if (!failure_.isEmpty()) emit error(failure_);
}

void RadioRecorder::writeStream(Engine* engine, int rate, const QString& directory, bool split) {
    QFile file;
    QString current;
    std::array<float, 8192> frames;
    std::array<qint16, 8192> pcm;
    auto finish = [&] {
        if (!file.isOpen()) return true;
        const bool ok = header(file, rate);
        file.close();
        return ok;
    };
    for (;;) {
        const auto count = engine->read_capture(frames.data(), frames.size() / 2);
        if (!count) {
            if (stopping_) break;
            QThread::msleep(20);
            continue;
        }
        QString title;
        {
            std::lock_guard lock(mutex_);
            title = title_;
        }
        if (!file.isOpen() || (split && current != title) || file.pos() >= 2000000000) {
            if (!finish()) { failure_ = file.errorString(); break; }
            current = title;
            const auto base = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz")) +
                              QStringLiteral(" - ") + (title.isEmpty() ? QStringLiteral("Radio") : safeName(title));
            for (int n = 0; n < 100; ++n) {
                const auto extra = n ? QStringLiteral(" (%1)").arg(n) : QString();
                file.setFileName(QDir(directory).filePath(base + extra + QStringLiteral(".wav")));
                if (file.open(QIODevice::WriteOnly | QIODevice::NewOnly) || !file.exists()) break;
            }
            if (!file.isOpen() || !header(file, rate)) { failure_ = file.errorString(); break; }
        }
        for (size_t i = 0; i < count * 2; ++i)
            pcm[i] = qToLittleEndian(static_cast<qint16>(std::lrint(std::clamp(frames[i], -1.f, 1.f) * 32767.f)));
        const auto bytes = static_cast<qint64>(count * 4);
        if (file.write(reinterpret_cast<const char*>(pcm.data()), bytes) != bytes) { failure_ = file.errorString(); break; }
        if (engine->capture_overflow()) { failure_ = QStringLiteral("Recording stopped. The disk could not keep up."); break; }
    }
    if (!finish() && failure_.isEmpty()) failure_ = QStringLiteral("Could not finalize WAV header.");
}
}
