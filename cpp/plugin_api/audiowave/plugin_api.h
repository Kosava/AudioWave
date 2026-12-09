// cpp/plugin_api/audiowave/plugin_api.h
// Javni API za pluginove AudioWave (C++/Qt6) — jedino zaglavlje koje plugin treba da uključi.
//
//     #include <audiowave/plugin_api.h>
//
// API je samo od apstraktnih interfejsa i jednostavnih struktura (sve je u ovom zaglavlju), pa
// plugin ne zavisi od simbola aplikacije: dovoljni su mu Qt6 Core/Gui/Widgets. Sve što plugin
// registruje preko konteksta (stavke menija, paneli, pretplate, tajmeri, objekti čiji je roditelj
// `ctx.qobject()`) aplikacija sama uklanja kad se plugin isključi.
//
// Korisnički plugin je deljena biblioteka (.so) u folderu `~/.local/share/audiowave-next/plugins/<id>/`
// pored svog plugin.json; vidi examples/plugins/now-playing-file i README (odeljak o pluginovima).
#pragma once

#include <exception>
#include <functional>
#include <optional>
#include <stdexcept>
#include <type_traits>
#include <utility>

#include <QColor>
#include <QIcon>
#include <QJsonObject>
#include <QList>
#include <QLoggingCategory>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QtPlugin>

class QAction;
class QDockWidget;
class QMenu;
class QMimeData;
class QObject;
class QWidget;

namespace aw::plugin {

// Glavna verzija API-ja. Plugin sa drugačijim brojem u plugin.json se ne učitava.
// (API 1 je bio Python API starijih verzija AudioWave-a.)
inline constexpr int kApiVersion = 2;

// Plugin je baca kad ne može da radi; poruka se prikazuje korisniku u Plugin Manager-u.
class PluginError : public std::runtime_error {
public:
    explicit PluginError(const QString& message) : std::runtime_error(message.toStdString()), message_(message) {}
    QString message() const { return message_; }

private:
    QString message_;
};

struct Track {
    QString uri;      // putanja do fajla ili URL streama
    QString title;
    QString artist;
    QString album;
    std::optional<qint64> durationMs;

    bool isStream() const {
        return uri.contains(QStringLiteral("://")) && !uri.startsWith(QStringLiteral("file://"));
    }
    bool operator==(const Track&) const = default;
};

// Šta je engine stvarno otvorio (za pesmu koja svira).
struct Format {
    QString codec;          // npr. "mp3", "flac"
    int sampleRate = 0;     // Hz
    int channels = 0;
    int bitrateKbps = 0;    // 0 = nepoznato
    QString station;        // internet radio: ime koje stanica javlja (icy-name)
    QString description;    // npr. "MP3 · 44.1 kHz · Stereo · 128 kbps"
    bool operator==(const Format&) const = default;
};

struct ThemeInfo {
    QString id;
    QString name;
    bool dark = true;
    QMap<QString, QString> colors;   // token → "#rrggbb" (vidi README, odeljak o temama)
    bool builtin = false;            // ugrađena tema (ne može da se menja ni briše)
    bool operator==(const ThemeInfo&) const = default;
};

// Par boja koji je teško čitljiv (WCAG odnos kontrasta).
struct ContrastProblem {
    QString foreground;   // token, npr. "text_muted"
    QString background;   // token, npr. "raised"
    double ratio = 0;     // izmereni odnos, npr. 3.1
    double minimum = 0;   // potreban odnos, npr. 4.5
    QString purpose;      // čemu par služi, npr. "secondary text"
};

// Upravljanje reprodukcijom. Isto što i dugmad plejera, bez pristupa engine-u.
class Player {
public:
    virtual QString state() const = 0;                 // "stopped" | "opening" | "playing" | "paused"
    virtual std::optional<Track> current() const = 0;
    virtual std::optional<Format> format() const = 0;  // nullopt kad ništa ne svira
    virtual QString streamTitle() const = 0;           // internet radio: pesma koju stanica javlja
    virtual qint64 positionMs() const = 0;
    virtual std::optional<qint64> durationMs() const = 0;   // nullopt za radio i nepoznato
    virtual bool seekable() const = 0;
    virtual double volume() const = 0;                 // 0..1
    virtual void setVolume(double volume) = 0;
    virtual bool muted() const = 0;
    virtual void setMuted(bool muted) = 0;
    virtual void play() = 0;
    virtual void pause() = 0;
    virtual void togglePlayPause() = 0;
    virtual void stop() = 0;
    virtual bool next() = 0;
    virtual bool previous() = 0;
    virtual void seek(qint64 ms) = 0;
    virtual bool shuffle() const = 0;
    virtual void setShuffle(bool enabled) = 0;
    virtual QString repeat() const = 0;                // "off" | "playlist" | "track"
    virtual void setRepeat(const QString& mode) = 0;   // std::invalid_argument za nepoznat režim
    virtual bool stopAfterCurrent() const = 0;
    virtual void setStopAfterCurrent(bool enabled) = 0;

protected:
    ~Player() = default;
};

class Playlists {
public:
    virtual QStringList names() const = 0;
    virtual QString activeName() const = 0;
    // Pušta pesmu iz plejliste (prazno ime = prikazana); ako je već ima, pušta postojeću.
    virtual void play(const Track& track, const QString& playlist = {}) = 0;
    // Dodaje na kraj plejliste (prazno = prikazana; nepostojeće ime pravi novu). Može se poništiti.
    virtual int add(const QList<Track>& tracks, const QString& playlist = {}, bool play = false) = 0;
    // Logotip radio stanice (adresa slike) za prikaz u plejlisti; prazna adresa ga briše.
    // Dodato na kraj interfejsa (ABI): stariji pluginovi ga samo ne pozivaju.
    virtual void setStreamIcon(const QString& streamUri, const QString& iconUrl) = 0;

protected:
    ~Playlists() = default;
};

// Upravljanje prozorom bez miša i tastature (npr. gamepad).
class Ui {
public:
    virtual void moveCursor(int delta) = 0;       // kursor u plejlisti (negativno = gore)
    virtual void playSelected() = 0;              // kao Enter ili dvoklik
    virtual void showPlaying() = 0;               // plejlista i red pesme koja svira
    virtual void switchPlaylist(int delta) = 0;
    virtual void showWindow() = 0;
    virtual bool windowActive() const = 0;        // prozor AudioWave-a (ili njegov dijalog) je u fokusu

protected:
    ~Ui() = default;
};

// Teme: lista, pregled bez čuvanja, čuvanje korisničkih tema i provera čitljivosti. Teme se opisuju
// istim JSON-om kao fajlovi u folderu tema ({"id", "name", "dark", "radius", "colors": {…}}).
// Pregled koji je plugin pokrenuo automatski se završava kad se plugin isključi.
class Themes {
public:
    virtual bool available() const = 0;
    virtual QStringList requiredTokens() const = 0;
    virtual QStringList optionalTokens() const = 0;   // izvode se sami, a mogu i da se zadaju
    virtual QString describe(const QString& token) const = 0;
    virtual QList<ThemeInfo> list() const = 0;
    virtual QString selectedId() const = 0;           // tema koju je korisnik izabrao (ne pregled)
    virtual QString folder() const = 0;
    virtual QJsonObject document(const QString& themeId) const = 0;   // PluginError za nepoznatu
    // Sve boje teme (i izvedene) i teško čitljivi parovi; PluginError ako opis ne valja.
    virtual std::pair<ThemeInfo, QList<ContrastProblem>> check(const QJsonObject& document) const = 0;
    virtual void preview(const QJsonObject& document) = 0;
    virtual void endPreview() = 0;
    virtual bool previewing() const = 0;
    virtual ThemeInfo save(const QJsonObject& document, bool apply = true) = 0;
    virtual void apply(const QString& themeId) = 0;
    virtual void deleteTheme(const QString& themeId) = 0;

protected:
    ~Themes() = default;
};

// JSON rečnik plugina u `~/.config/audiowave-next/plugins/<id>.json`; čuva se pri isključivanju
// plugina i posle dijaloga sa podešavanjima (ili odmah, sa save()).
class Settings {
public:
    virtual QJsonValue value(const QString& key, const QJsonValue& fallback = {}) const = 0;
    virtual void setValue(const QString& key, const QJsonValue& value) = 0;
    virtual void remove(const QString& key) = 0;
    virtual bool contains(const QString& key) const = 0;
    virtual QStringList keys() const = 0;
    virtual void save() = 0;   // std::exception ako upis ne uspe

    bool boolValue(const QString& key, bool fallback) const {
        const QJsonValue v = value(key);
        return v.isBool() ? v.toBool() : fallback;
    }
    int intValue(const QString& key, int fallback) const {
        const QJsonValue v = value(key);
        return v.isDouble() && v.toDouble() == static_cast<double>(v.toInt()) ? v.toInt() : fallback;
    }
    QString stringValue(const QString& key, const QString& fallback = {}) const {
        const QJsonValue v = value(key);
        return v.isString() ? v.toString() : fallback;
    }

protected:
    ~Settings() = default;
};

// Primer: ctx.addAction("Custom…", f, plugin::ActionOptions::inMenu(menu)).
struct ActionOptions {
    QString shortcut;        // npr. "Ctrl+Shift+L"; zauzeta prečica se ne dodeljuje (upozorenje u logu)
    bool checkable = false;
    QString icon;            // ime ikone aplikacije (resources/icons), boji se bojom teme
    QMenu* menu = nullptr;   // podmeni iz addMenu; nullptr = meni Plugins

    static ActionOptions inMenu(QMenu* submenu) {
        ActionOptions options;
        options.menu = submenu;
        return options;
    }
};

struct PanelOptions {
    QString area = QStringLiteral("right");   // "left" | "right" | "bottom"
    bool visible = true;
    QString shortcut;
    QString icon;
};

// Odjava sa događaja (odjava je i automatska pri isključivanju plugina).
using Unsubscribe = std::function<void()>;

class Context {
public:
    // ---- osnovno ------------------------------------------------------
    virtual QString id() const = 0;
    virtual QString name() const = 0;
    virtual QString version() const = 0;
    virtual const QLoggingCategory& log() const = 0;   // qCWarning(ctx.log()) << …
    virtual QObject* qobject() const = 0;   // roditelj za tajmere, mrežu i ostale QObject-e plugina
    virtual QWidget* window() const = 0;    // glavni prozor; roditelj dijaloga
    virtual QString dataDir() = 0;          // folder samo za ovaj plugin; pravi se pri prvom pristupu
    virtual Settings& settings() = 0;
    virtual Player& player() = 0;
    virtual Playlists& playlists() = 0;
    virtual Ui& ui() = 0;
    virtual Themes& themes() = 0;
    virtual bool closed() const = 0;
    // Greška u radu: upisuje se u log i u Plugin Manager, plugin radi dalje.
    virtual void reportError(const QString& message) = 0;
    virtual void onCleanup(std::function<void()> cleanup) = 0;

    // Omotač koji grešku iz povratnog poziva prijavljuje umesto da je propusti u Qt petlju; posle
    // isključivanja plugina poziv se preskače. Primer: connect(timer, &QTimer::timeout, obj, ctx.guard(f)).
    // Argumenti signala se prosleđuju ako ih povratni poziv prima, inače se poziva bez argumenata.
    template <typename F>
    auto guard(F callback) {
        // `requires`: Qt (connect) proba poziv sa manje argumenata; nevažeći poziv mora biti „nevidljiv“.
        return [this, callback = std::move(callback)](auto&&... args) -> void
                   requires(std::is_invocable_v<const F&, decltype(args)...> || std::is_invocable_v<const F&>)
        {
            if (closed()) return;
            try {
                invokeFlexible(callback, std::forward<decltype(args)>(args)...);
            } catch (const std::exception& error) {
                reportError(QString::fromUtf8(error.what()));
            } catch (...) {
                reportError(QStringLiteral("unknown error"));
            }
        };
    }

    // Poziva `callback` sa argumentima signala ako ih prima, inače bez njih (npr. QTimer::timeout
    // šalje i QPrivateSignal).
    template <typename C, typename... A>
    static void invokeFlexible(const C& callback, A&&... args) {
        if constexpr (std::is_invocable_v<const C&, A...>) {
            callback(std::forward<A>(args)...);
        } else {
            callback();
        }
    }

    // ---- događaji -----------------------------------------------------
    virtual Unsubscribe onTrackChanged(std::function<void(const std::optional<Track>&)> callback) = 0;
    virtual Unsubscribe onTrackUpdated(std::function<void(const Track&)> callback) = 0;   // stigli tagovi
    virtual Unsubscribe onStateChanged(std::function<void(const QString&)> callback) = 0;
    virtual Unsubscribe onStreamTitleChanged(std::function<void(const QString&)> callback) = 0;
    virtual Unsubscribe onSeeked(std::function<void(qint64)> callback) = 0;
    virtual Unsubscribe onVolumeChanged(std::function<void(double)> callback) = 0;
    virtual Unsubscribe onModesChanged(std::function<void(bool, const QString&)> callback) = 0;   // shuffle, repeat
    virtual Unsubscribe onThemeChanged(std::function<void(const ThemeInfo&)> callback) = 0;

    // ---- izgled -------------------------------------------------------
    virtual std::optional<ThemeInfo> theme() const = 0;
    virtual QColor color(const QString& token) const = 0;   // boja aktivne teme ("accent", "text_muted"…)
    virtual QIcon icon(const QString& name) const = 0;      // ikona aplikacije u boji teme

    // ---- interfejs ----------------------------------------------------
    virtual QAction* addAction(const QString& text, std::function<void()> callback, const ActionOptions& options = {}) = 0;
    virtual QMenu* addMenu(const QString& title, const QString& icon = {}) = 0;
    // Panel (dock) u glavnom prozoru, sa stavkom za prikaz/sakrivanje u meniju Plugins.
    virtual QDockWidget* addPanel(const QString& title, QWidget* widget, const PanelOptions& options = {}) = 0;
    virtual void showStatus(const QString& text, int timeoutMs = 5000) = 0;
    // Jednokratni tajmer koji se poništava ako se plugin u međuvremenu isključi.
    virtual void singleShot(int delayMs, std::function<void()> callback) = 0;
    // Sadržaj za QDrag: pesme ili stanice koje se mogu prevući u plejlistu (ili na njen tab).
    virtual QMimeData* trackDragData(const QList<Track>& tracks) const = 0;

protected:
    ~Context() = default;
};

// Osnovna klasa plugina. `activate` dobija kontekst koji važi do posle `deactivate`.
class Plugin {
public:
    virtual ~Plugin() = default;
    // Baca PluginError (ili bilo koji std::exception) kad plugin ne može da radi.
    virtual void activate(Context& ctx) = 0;
    // Poziva se pre isključivanja plugina i pri izlasku; čisti samo ono što nije napravljeno preko konteksta.
    virtual void deactivate() {}
    // Widget za podešavanja u Plugin Manager-u (izmene važe odmah); nullptr = nema podešavanja.
    virtual QWidget* createSettingsWidget(QWidget* parent) {
        (void)parent;
        return nullptr;
    }
    virtual bool hasSettings() const { return false; }
};

// Ulazna tačka deljene biblioteke: Qt plugin koji pravi primerak plugina, npr.
//
//     class Factory : public QObject, public aw::plugin::PluginFactory {
//         Q_OBJECT
//         Q_PLUGIN_METADATA(IID AudioWavePluginFactory_iid)
//         Q_INTERFACES(aw::plugin::PluginFactory)
//     public:
//         aw::plugin::Plugin* create() override { return new MyPlugin; }
//     };
class PluginFactory {
public:
    virtual ~PluginFactory() = default;
    virtual Plugin* create() = 0;   // vlasništvo prelazi na aplikaciju
};

}  // namespace aw::plugin

#define AudioWavePluginFactory_iid "org.audiowave-next.PluginFactory/2"
Q_DECLARE_INTERFACE(aw::plugin::PluginFactory, AudioWavePluginFactory_iid)
