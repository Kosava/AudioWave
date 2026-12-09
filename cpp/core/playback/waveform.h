// cpp/core/playback/waveform.h
// Talasni oblik pesme za progress bar (kao u AIMP-u).
//
// Fajl se jednom dekodira u pozadini (niska frekvencija odabiranja je dovoljna za obris), za
// svaki deo pesme se pamti vrh i RMS, a rezultat se čuva u kešu (`~/.cache/audiowave-next/
// waveforms/`), pa je drugi put odmah tu. Dok analiza traje, šalju se delimični rezultati, pa
// se talas „iscrtava“ sleva nadesno. Radio i ostali beskrajni streamovi nemaju talas.
#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include <QByteArray>
#include <QHash>
#include <QMetaType>
#include <QObject>
#include <QString>
#include <QThreadPool>

namespace aw {

inline constexpr int kWaveformBuckets = 1024;

struct Waveform {
    QString uri;
    qint64 durationMs = 0;
    QByteArray peaks;   // kWaveformBuckets vrednosti 0..255 (vrh |uzorka|, linearno)
    QByteArray rms;     // isto, RMS dela
    double progress = 1.0;   // 0..1; < 1 dok analiza traje (ostatak je prazan)

    bool valid() const { return durationMs > 0 && peaks.size() == kWaveformBuckets && rms.size() == kWaveformBuckets; }
    double peakAt(int bucket) const { return static_cast<quint8>(peaks.at(bucket)) / 255.0; }
    double rmsAt(int bucket) const { return static_cast<quint8>(rms.at(bucket)) / 255.0; }
};

// Visine za crtanje talasa (0..1 po delu), prilagođene svakoj pesmi:
//   body — glasnoća dela (RMS u decibelima), raspoređena između tihih i najglasnijih delova OVE
//          pesme. Zato i glasno izmasterisana pesma (vrhovi stalno do vrha) pokazuje razliku
//          između uvoda, strofe i refrena, a tiha pesma nije samo tanka linija.
//   peak — obris vrhova iznad tela: što je razlika vrh–RMS veća (jači udarci), obris je viši.
// Telo ide najviše do kBodyTop, pa obris uvek ima mesta iznad njega (nijanse se vide).
struct WaveformShape {
    static constexpr double kMin = 0.03;          // tišina i neanaliziran deo: tanka linija
    static constexpr double kBodyTop = 0.78;      // najglasniji deo pesme
    static constexpr double kRangeMinDb = 12.0;   // ujednačena pesma se ne „razvlači“ u šum
    static constexpr double kRangeMaxDb = 30.0;   // dinamična pesma ne gubi tihe delove
    static constexpr double kBelowMedianDb = 15.0;   // dno najviše toliko ispod tipične glasnoće pesme
    static constexpr double kCurve = 1.7;         // > 1: razlike pri vrhu (strofa / refren) su veće
    static constexpr double kCrestFullDb = 20.0;  // razlika vrh–RMS za obris do vrha

    std::vector<float> body;   // kWaveformBuckets vrednosti (prazno = nema talasa)
    std::vector<float> peak;
    double floorDb = -60.0;    // glasnoća na dnu tela
    double ceilDb = 0.0;       // glasnoća na vrhu tela
};
WaveformShape waveformShape(const Waveform& waveform);

// Analizira fajl (blokira; poziva se iz pozadinske niti). `cancel` prekida rad, `partial` dobija
// delimične rezultate otprilike na svakih 10 %. Vraća nullopt za stream, grešku ili prekid.
std::optional<Waveform> analyzeWaveform(const QString& uri, const std::function<bool()>& cancel = {},
                                        const std::function<void(const Waveform&)>& partial = {});

// Binarni oblik za keš (magični broj, verzija, trajanje, vrhovi, RMS).
QByteArray serializeWaveform(const Waveform& waveform);
std::optional<Waveform> deserializeWaveform(const QByteArray& data, const QString& uri);

// Ključ keša: putanja + veličina + vreme izmene (izmenjen fajl dobija nov talas).
QString waveformCacheKey(const QString& path);

// Daje talas za pesmu: iz memorije, iz keša ili posle analize u pozadini (jedna po jedna, nova
// zamenjuje staru). Signali stižu u niti servisa.
class WaveformService : public QObject {
    Q_OBJECT

public:
    explicit WaveformService(QString cacheDir, QObject* parent = nullptr);
    ~WaveformService() override;

    // Traži talas za `uri`; prazan uri ili stream samo prekida prethodnu analizu.
    void request(const QString& uri);
    void cancel();
    std::optional<Waveform> cached(const QString& uri) const;
    bool busy() const;
    // Za testove: čeka da se pozadinski posao završi.
    bool waitForIdle(int timeoutMs = 30000);

signals:
    void waveformReady(const aw::Waveform& waveform);    // potpun talas
    void waveformProgress(const aw::Waveform& waveform); // delimičan (progress < 1)

private:
    void finished(quint64 job, const std::optional<Waveform>& result);
    QString cacheFile(const QString& uri) const;

    QString cacheDir_;
    QThreadPool pool_;
    quint64 job_ = 0;
    std::shared_ptr<std::atomic<bool>> cancel_;
    QString running_;                   // pesma čija analiza upravo traje
    QHash<QString, Waveform> memory_;   // poslednjih nekoliko pesama
    QStringList order_;
};

}  // namespace aw

Q_DECLARE_METATYPE(aw::Waveform)
