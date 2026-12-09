// cpp/core/playback/waveform.cpp
#include "playback/waveform.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPointer>
#include <QThread>
#include <QUrl>

#include "decoder.h"
#include "model/track.h"
#include "util/atomic_write.h"
#include "util/log.h"

namespace aw {

namespace {

constexpr int kAnalysisRate = 11025;          // za obris talasa je dovoljno
constexpr int kBinFrames = 220;               // ~20 ms po finom delu
constexpr std::size_t kReadFrames = 4096;
constexpr quint32 kMagic = 0x46575741;        // "AWWF"
constexpr quint32 kFormatVersion = 1;
constexpr int kMemoryEntries = 8;

QString localPath(const QString& uri) {
    const QUrl url(uri);
    return url.isLocalFile() ? url.toLocalFile() : uri;
}

quint8 toByte(double value) {
    return static_cast<quint8>(std::clamp(std::lround(value * 255.0), 0L, 255L));
}

// Fini delovi (vrh, zbir kvadrata) → kWaveformBuckets delova za `totalFrames` frejmova.
Waveform buildWaveform(const QString& uri, const std::vector<float>& peaks, const std::vector<double>& squares,
                       const std::vector<int>& counts, qint64 totalFrames, qint64 durationMs) {
    Waveform w;
    w.uri = uri;
    w.durationMs = durationMs;
    w.peaks = QByteArray(kWaveformBuckets, '\0');
    w.rms = QByteArray(kWaveformBuckets, '\0');
    const qint64 bins = std::max<qint64>((totalFrames + kBinFrames - 1) / kBinFrames, 1);
    for (int b = 0; b < kWaveformBuckets; ++b) {
        const qint64 first = b * bins / kWaveformBuckets;
        const qint64 last = std::max(first + 1, (b + 1) * bins / kWaveformBuckets);
        float peak = 0.0f;
        double sum = 0.0;
        qint64 frames = 0;
        for (qint64 i = first; i < last && i < static_cast<qint64>(peaks.size()); ++i) {
            const auto k = static_cast<std::size_t>(i);
            peak = std::max(peak, peaks[k]);
            sum += squares[k];
            frames += counts[k];
        }
        w.peaks[b] = static_cast<char>(toByte(peak));
        w.rms[b] = static_cast<char>(toByte(frames > 0 ? std::sqrt(sum / static_cast<double>(frames)) : 0.0));
    }
    return w;
}

}  // namespace

std::optional<Waveform> analyzeWaveform(const QString& uri, const std::function<bool()>& cancel,
                                        const std::function<void(const Waveform&)>& partial) {
    if (classifyUri(uri) == SourceKind::Stream) return std::nullopt;
    const QString path = localPath(uri);
    Decoder decoder(kAnalysisRate, 2);
    const auto interrupted = [&cancel] { return cancel && cancel(); };
    const std::string err = decoder.open(path.toStdString(), interrupted, 10000, 15000);
    if (!err.empty()) {
        if (!interrupted()) qCDebug(lcPlayback, "waveform: %s: %s", qUtf8Printable(path), err.c_str());
        return std::nullopt;
    }
    if (decoder.is_live()) return std::nullopt;

    const qint64 estimatedMs = decoder.duration_ms();
    const qint64 estimatedFrames = estimatedMs > 0 ? estimatedMs * kAnalysisRate / 1000 : 0;
    std::vector<float> peaks;
    std::vector<double> squares;
    std::vector<int> counts;
    if (estimatedFrames > 0) {
        const auto reserve = static_cast<std::size_t>(estimatedFrames / kBinFrames + 2);
        peaks.reserve(reserve);
        squares.reserve(reserve);
        counts.reserve(reserve);
    }
    std::vector<float> buffer(kReadFrames * 2);
    qint64 frames = 0;
    int binFill = kBinFrames;   // pun deo → sledeći frejm otvara nov
    qint64 nextReport = estimatedFrames / 10;
    for (;;) {
        if (interrupted()) return std::nullopt;
        const long n = decoder.read(buffer.data(), kReadFrames);
        if (n < 0) {
            qCDebug(lcPlayback, "waveform: %s: %s", qUtf8Printable(path), decoder.last_error().c_str());
            if (frames == 0) return std::nullopt;
            break;   // pokvaren kraj fajla: talas do tog mesta
        }
        if (n == 0) break;
        for (long i = 0; i < n; ++i) {
            if (binFill == kBinFrames) {
                peaks.push_back(0.0f);
                squares.push_back(0.0);
                counts.push_back(0);
                binFill = 0;
            }
            const float l = buffer[static_cast<std::size_t>(i) * 2];
            const float r = buffer[static_cast<std::size_t>(i) * 2 + 1];
            const float m = std::max(std::fabs(l), std::fabs(r));
            peaks.back() = std::max(peaks.back(), m);
            squares.back() += 0.5 * (static_cast<double>(l) * l + static_cast<double>(r) * r);
            ++counts.back();
            ++binFill;
        }
        frames += n;
        if (partial && estimatedFrames > 0 && frames >= nextReport && frames < estimatedFrames) {
            Waveform w = buildWaveform(uri, peaks, squares, counts, estimatedFrames, estimatedMs);
            w.progress = static_cast<double>(frames) / static_cast<double>(estimatedFrames);
            partial(w);
            nextReport += estimatedFrames / 10;
        }
    }
    if (frames == 0) return std::nullopt;
    const qint64 actualMs = frames * 1000 / kAnalysisRate;
    // Trajanje iz zaglavlja (isto koje prikazuje plejer) ako se slaže sa stvarnim; inače stvarno.
    const qint64 durationMs = estimatedMs > 0 && std::llabs(estimatedMs - actualMs) < 2000 ? estimatedMs : actualMs;
    Waveform w = buildWaveform(uri, peaks, squares, counts, frames, durationMs);
    w.progress = 1.0;
    return w;
}

WaveformShape waveformShape(const Waveform& waveform) {
    WaveformShape shape;
    if (!waveform.valid()) return shape;
    using S = WaveformShape;
    shape.body.assign(kWaveformBuckets, static_cast<float>(S::kMin));
    shape.peak.assign(kWaveformBuckets, static_cast<float>(S::kMin));
    // Dok analiza traje, ostatak je prazan i ne ulazi u statistiku.
    const int filled = waveform.progress >= 1.0
                           ? kWaveformBuckets
                           : std::clamp(static_cast<int>(waveform.progress * kWaveformBuckets), 0, kWaveformBuckets);
    const auto db = [](double linear) { return 20.0 * std::log10(std::max(linear, 0.5 / 255.0)); };

    std::vector<double> levels;
    levels.reserve(static_cast<std::size_t>(filled));
    for (int i = 0; i < filled; ++i) {
        if (waveform.rms.at(i) != 0) levels.push_back(db(waveform.rmsAt(i)));
    }
    if (levels.empty()) return shape;   // tišina
    std::sort(levels.begin(), levels.end());
    const auto percentile = [&levels](double q) {
        const auto index = static_cast<std::size_t>(std::lround(q * static_cast<double>(levels.size() - 1)));
        return levels[std::min(index, levels.size() - 1)];
    };
    // Vrh tela: skoro najglasniji deo (jedan pucanj ne spušta sve ostalo). Dno: tihi delovi pesme,
    // ali raspon ni premali (ujednačena pesma bi izgledala kao šum) ni preveliki.
    shape.ceilDb = percentile(0.995);
    double floor = std::max({percentile(0.05) - 3.0, shape.ceilDb - S::kRangeMaxDb, percentile(0.5) - S::kBelowMedianDb});
    if (shape.ceilDb - floor < S::kRangeMinDb) floor = shape.ceilDb - S::kRangeMinDb;
    shape.floorDb = floor;
    const double range = shape.ceilDb - floor;

    for (int i = 0; i < filled; ++i) {
        if (waveform.rms.at(i) == 0 && waveform.peaks.at(i) == 0) continue;   // digitalna tišina
        const double rmsDb = db(waveform.rmsAt(i));
        const double t = std::clamp((rmsDb - floor) / range, 0.0, 1.0);
        const double body = S::kMin + (S::kBodyTop - S::kMin) * std::pow(t, S::kCurve);
        // Obris: koliko su udarci jači od proseka; u tihim delovima manje (pucketanje nije muzika).
        const double crest = std::max(db(waveform.peakAt(i)) - rmsDb, 0.0);
        const double peak = body + (1.0 - body) * std::clamp(crest / S::kCrestFullDb, 0.0, 1.0) * (0.4 + 0.6 * t);
        shape.body[static_cast<std::size_t>(i)] = static_cast<float>(body);
        shape.peak[static_cast<std::size_t>(i)] = static_cast<float>(std::max(peak, body));
    }
    return shape;
}

QByteArray serializeWaveform(const Waveform& waveform) {
    QByteArray data;
    QDataStream out(&data, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_6_0);
    out << kMagic << kFormatVersion << static_cast<qint64>(waveform.durationMs) << waveform.peaks << waveform.rms;
    return data;
}

std::optional<Waveform> deserializeWaveform(const QByteArray& data, const QString& uri) {
    QDataStream in(data);
    in.setVersion(QDataStream::Qt_6_0);
    quint32 magic = 0;
    quint32 version = 0;
    Waveform w;
    w.uri = uri;
    qint64 duration = 0;
    in >> magic >> version >> duration >> w.peaks >> w.rms;
    if (in.status() != QDataStream::Ok || magic != kMagic || version != kFormatVersion) return std::nullopt;
    w.durationMs = duration;
    if (!w.valid()) return std::nullopt;
    return w;
}

QString waveformCacheKey(const QString& path) {
    const QFileInfo info(path);
    const QString key = info.absoluteFilePath() + u'\n' + QString::number(info.size()) + u'\n' +
                        QString::number(info.lastModified().toMSecsSinceEpoch());
    return QString::fromLatin1(QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha1).toHex());
}

// ---- WaveformService -------------------------------------------------------------

WaveformService::WaveformService(QString cacheDir, QObject* parent)
    : QObject(parent), cacheDir_(std::move(cacheDir)) {
    qRegisterMetaType<aw::Waveform>();
    pool_.setMaxThreadCount(1);
    pool_.setThreadPriority(QThread::LowPriority);   // muzika i prozor imaju prednost
}

WaveformService::~WaveformService() {
    cancel();
    pool_.waitForDone();
}

QString WaveformService::cacheFile(const QString& uri) const {
    if (cacheDir_.isEmpty()) return {};
    return cacheDir_ + u'/' + waveformCacheKey(localPath(uri)) + QStringLiteral(".awf");
}

std::optional<Waveform> WaveformService::cached(const QString& uri) const {
    const auto it = memory_.constFind(uri);
    if (it != memory_.cend()) return *it;
    return std::nullopt;
}

bool WaveformService::busy() const { return pool_.activeThreadCount() > 0; }

bool WaveformService::waitForIdle(int timeoutMs) {
    const bool done = pool_.waitForDone(timeoutMs);
    QCoreApplication::sendPostedEvents(this);
    return done;
}

void WaveformService::cancel() {
    if (cancel_) cancel_->store(true);
    cancel_.reset();
    running_.clear();
    ++job_;
}

void WaveformService::request(const QString& uri) {
    // Isti talas traži više mesta (progress bar, mini plejer): analiza koja već traje se nastavlja.
    if (!uri.isEmpty() && uri == running_ && cancel_) return;
    cancel();
    if (uri.isEmpty() || classifyUri(uri) == SourceKind::Stream) return;
    if (const auto hit = cached(uri)) {
        emit waveformReady(*hit);
        return;
    }
    const QString file = cacheFile(uri);
    if (!file.isEmpty()) {
        QFile f(file);
        if (f.open(QIODevice::ReadOnly)) {
            if (auto w = deserializeWaveform(f.readAll(), uri)) {
                finished(job_, w);
                return;
            }
        }
    }
    const quint64 job = job_;
    auto flag = std::make_shared<std::atomic<bool>>(false);
    cancel_ = flag;
    running_ = uri;
    QPointer<WaveformService> self(this);
    pool_.start([self, job, flag, uri, file] {
        const auto cancelled = [flag] { return flag->load(); };
        const auto partial = [self, job, flag](const Waveform& w) {
            if (flag->load()) return;
            QMetaObject::invokeMethod(
                self, [self, job, w] {
                    if (self && self->job_ == job) emit self->waveformProgress(w);
                },
                Qt::QueuedConnection);
        };
        std::optional<Waveform> result = analyzeWaveform(uri, cancelled, partial);
        if (flag->load()) return;
        if (result && !file.isEmpty()) {
            QDir().mkpath(QFileInfo(file).absolutePath());
            try {
                atomicWriteBytes(file, serializeWaveform(*result));
            } catch (const std::exception& error) {
                qCWarning(lcPlayback, "waveform cache: %s", error.what());
            }
        }
        QMetaObject::invokeMethod(
            self, [self, job, result] {
                if (self) self->finished(job, result);
            },
            Qt::QueuedConnection);
    });
}

void WaveformService::finished(quint64 job, const std::optional<Waveform>& result) {
    if (job != job_) return;
    running_.clear();
    cancel_.reset();
    if (!result) return;
    if (!memory_.contains(result->uri)) {
        order_.append(result->uri);
        while (order_.size() > kMemoryEntries) memory_.remove(order_.takeFirst());
    }
    memory_.insert(result->uri, *result);
    emit waveformReady(*result);
}

}  // namespace aw
