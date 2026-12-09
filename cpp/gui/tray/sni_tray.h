// cpp/gui/tray/sni_tray.h
// Tray ikona po StatusNotifierItem specifikaciji (KDE Plasma, GNOME + AppIndicator, Waybar, …),
// preko QtDBus-a.
//
// Zašto sopstvena: Qt-ova QSystemTrayIcon na Linuxu radi isto preko StatusNotifierItem-a, ali poziv
// `Scroll` (točkić miša iznad ikone) samo odbaci, pa jačina ne može da se menja točkićem.
//
// Objekti na magistrali (servis org.kde.StatusNotifierItem-<pid>-1):
// - /StatusNotifierItem — org.kde.StatusNotifierItem: ikona (ime iz teme i slike u više veličina),
//   tooltip, Activate (levi klik), SecondaryActivate (srednji), Scroll (točkić), ContextMenu;
// - /MenuBar — com.canonical.dbusmenu: meni ikone, izveden iz istog QMenu-a kao kod Qt ikone, pa
//   stavke (Play/Pause, Stop After Current…) uvek pokazuju stanje plejera.
//
// Ikona se prijavljuje org.kde.StatusNotifierWatcher-u; kad se panel restartuje (watcher dobije
// novog vlasnika), prijava se ponavlja. Sakrivanje ikone = oslobađanje imena servisa.
//
// Smer točkića: specifikacija ne kaže šta znači pozitivan `delta`, pa ga paneli šalju različito.
// Qt paneli (Plasma, LXQt…) šalju Qt-ov angleDelta — gore pozitivno, 120 po zubu. GTK paneli
// (Waybar, swaybar, sfwbar, xfce4-panel… — uobičajeni na labwc, sway, Hyprland, niri) šalju GDK
// smer — dole pozitivno, ±1 po zubu. Zato se pri prvom točkiću pita magistrala koji proces je
// poslao poziv (GetConnectionUnixProcessID → /proc/<pid>/comm i cmdline): poznat panel ima poznat
// smer, a za nepoznat se zaključuje po veličini (±1 → GTK, ±120 → Qt). Ako i to promaši,
// AUDIOWAVE_TRAY_SCROLL=invert (ili up/down) zadaje smer ručno.
#pragma once

#include <functional>

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusVariant>
#include <QDBusVirtualObject>
#include <QHash>
#include <QList>
#include <QMetaType>
#include <QSet>
#include <QVariantMap>

#include "tray/tray.h"

namespace aw {

inline const QString kSniItemPath = QStringLiteral("/StatusNotifierItem");
inline const QString kSniMenuPath = QStringLiteral("/MenuBar");
inline const QString kSniItemIface = QStringLiteral("org.kde.StatusNotifierItem");
inline const QString kDBusMenuIface = QStringLiteral("com.canonical.dbusmenu");
inline const QString kSniWatcher = QStringLiteral("org.kde.StatusNotifierWatcher");
inline const QString kSniWatcherPath = QStringLiteral("/StatusNotifierWatcher");
inline const QString kHostQt = QStringLiteral("qt");     // pozitivno = gore, 120 po zubu
inline const QString kHostGtk = QStringLiteral("gtk");   // pozitivno = dole, ±1 po zubu
inline constexpr int kWheelStep = 120;    // jedan „zub“ točkića (Qt angleDelta)
inline constexpr int kSmallDelta = 8;     // manje od ovoga: panel šalje ±1 po zubu (GTK)
inline constexpr int kHostLookupMs = 500; // ako magistrala ne odgovori, ne čeka se dalje

// ---- D-Bus tipovi -------------------------------------------------------------------------

struct SniPixmap {   // (iiay): ARGB32 u mrežnom redosledu bajtova
    int width = 0;
    int height = 0;
    QByteArray data;
};
using SniPixmaps = QList<SniPixmap>;

struct SniToolTip {   // (sa(iiay)ss)
    QString iconName;
    SniPixmaps pixmaps;
    QString title;
    QString body;
};

struct DBusMenuItem {   // (ia{sv})
    int id = 0;
    QVariantMap properties;
};
using DBusMenuItems = QList<DBusMenuItem>;

struct DBusMenuLayout {   // (ia{sv}av)
    int id = 0;
    QVariantMap properties;
    QList<DBusMenuLayout> children;
};

struct DBusMenuEvent {   // (isvu)
    int id = 0;
    QString eventId;
    QDBusVariant data;
    uint timestamp = 0;
};
using DBusMenuEvents = QList<DBusMenuEvent>;

QDBusArgument& operator<<(QDBusArgument& argument, const SniPixmap& value);
const QDBusArgument& operator>>(const QDBusArgument& argument, SniPixmap& value);
QDBusArgument& operator<<(QDBusArgument& argument, const SniToolTip& value);
const QDBusArgument& operator>>(const QDBusArgument& argument, SniToolTip& value);
QDBusArgument& operator<<(QDBusArgument& argument, const DBusMenuItem& value);
const QDBusArgument& operator>>(const QDBusArgument& argument, DBusMenuItem& value);
QDBusArgument& operator<<(QDBusArgument& argument, const DBusMenuLayout& value);
const QDBusArgument& operator>>(const QDBusArgument& argument, DBusMenuLayout& value);
QDBusArgument& operator<<(QDBusArgument& argument, const DBusMenuEvent& value);
const QDBusArgument& operator>>(const QDBusArgument& argument, DBusMenuEvent& value);

// Registruje tipove iznad za QtDBus (poziva se pre prvog slanja; ponovni pozivi ne smetaju).
void registerTrayDBusTypes();

// ---- pomoćne funkcije (javne zbog testova) -------------------------------------------------

// Slike za `IconPixmap`: ARGB32 u mrežnom redosledu bajtova (A, R, G, B), kako traži specifikacija.
SniPixmaps iconPixmaps(const QIcon& icon);
QByteArray pngBytes(const QIcon& icon, int size = 16);
// Qt mnemonik (&Stop) u dbusmenu oblik (_Stop): „&&“ je znak &, a „_“ se udvaja.
QString menuLabel(const QString& text);
// Imena pod kojima je proces poznat: comm i osnovno ime argv[0] (i argv[1] za interpretere).
QStringList processNames(qint64 pid, const QString& proc = QStringLiteral("/proc"));
// kHostQt, kHostGtk ili "" kad nijedno ime nije poznat panel.
QString classifyHost(const QStringList& names);
// AUDIOWAVE_TRAY_SCROLL: auto (podrazumevano), invert, up (pozitivno = gore) ili down.
QString scrollModeFromEnv();
// Introspekcija oba objekta (ikona i meni).
QString sniIntrospection();

class SniTray;

// com.canonical.dbusmenu iz QMenu-a: id stavke = redni broj u meniju + 1 (0 je koren).
class DBusMenuExporter : public QDBusVirtualObject {
    Q_OBJECT

public:
    DBusMenuExporter(QDBusConnection bus, QMenu* menu, std::function<bool()> beforeShow, QObject* parent = nullptr);

    uint revision() const { return revision_; }
    QVariantMap itemProperties(int itemId, bool* ok = nullptr);
    DBusMenuLayout layout(int itemId, int depth, const QStringList& names);

    QString introspect(const QString& path) const override;
    bool handleMessage(const QDBusMessage& message, const QDBusConnection& connection) override;

private:
    QList<QAction*> actions() const;
    void watchActions();
    void emitLayout();
    void trigger(int itemId);

    QDBusConnection bus_;
    QPointer<QMenu> menu_;
    std::function<bool()> beforeShow_;
    uint revision_ = 1;
    QHash<int, std::pair<qint64, QByteArray>> icons_;   // id → (cacheKey ikone, PNG)
    QSet<QAction*> watched_;
    QTimer update_;
};

class SniTray : public TrayBase {
    Q_OBJECT

public:
    // nullptr (uz razlog u `why`) ako nema magistrale ili panela koji prikazuje ikone.
    static SniTray* create(const QIcon& icon, const QList<QAction*>& actions, QWidget* window,
                           WindowVisibleFn isWindowVisible, QObject* parent, const QDBusConnection& bus,
                           QString* why = nullptr);
    ~SniTray() override;

    QString backend() const override { return QStringLiteral("sni"); }
    void setVisible(bool visible) override;
    bool isVisible() const override { return wanted_ && bus_.isConnected(); }
    // Obaveštenje preko org.freedesktop.Notifications (ako ga nema, tiho se preskače).
    void notify(const QString& title, const QString& message) override;

    QString service() const { return service_; }
    bool registered() const { return registered_; }
    SniToolTip toolTip() const;
    QVariantMap itemProperties() const;
    // Točkić miša iznad ikone; pozitivni koraci = glasnije (vidi opis modula).
    void scroll(int delta, const QString& orientation, const QString& host = {});
    bool handleItem(const QDBusMessage& message);

    DBusMenuExporter* menuExporter = nullptr;
    QList<std::pair<int, QString>> scrollEvents;
    QString activationToken;
    QString scrollMode;
    QHash<QString, QString> scrollHosts;   // pošiljalac (:1.42) → kHostQt / kHostGtk / ""
    std::function<QStringList(qint64)> lookupProcessNames = [](qint64 pid) { return processNames(pid); };

protected:
    void tooltipChanged() override;
    void iconChanged() override;

private:
    SniTray(const QIcon& icon, const QList<QAction*>& actions, QWidget* window, WindowVisibleFn isWindowVisible,
            QObject* parent, const QDBusConnection& bus);
    void registerWithWatcher();
    void sendSignal(const QString& name);
    void onScroll(const QString& sender, int delta, const QString& orientation);
    void lookupHost(const QString& sender);
    void hostFound(const QString& sender, const QString& kind, const QString& name, qint64 pid);
    void popup(int x, int y);

    QDBusConnection bus_;
    QString service_;
    bool registered_ = false;
    bool wanted_ = false;
    bool ownsName_ = false;
    int wheel_ = 0;
    SniPixmaps pixmaps_;
    QString iconName_;
    QHash<QString, QList<std::pair<int, QString>>> scrollWaiting_;
    QDBusVirtualObject* itemObject_ = nullptr;
};

}  // namespace aw

Q_DECLARE_METATYPE(aw::SniPixmap)
Q_DECLARE_METATYPE(aw::SniToolTip)
Q_DECLARE_METATYPE(aw::DBusMenuItem)
Q_DECLARE_METATYPE(aw::DBusMenuLayout)
Q_DECLARE_METATYPE(aw::DBusMenuEvent)
