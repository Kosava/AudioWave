// cpp/gui/platform/bus.h
// D-Bus veza (tray ikona, MPRIS, obaveštenja na Linux-u) ili prazna zamena gde D-Bus-a nema.
//
// Na Windows-u se program gradi bez QtDBus-a (AUDIOWAVE_WITH_DBUS=OFF): BusConnection je tada
// prazna klasa koja nikad nije povezana, pa ostatak koda (prozor, testovi) ostaje isti, a delovi
// koji stvarno koriste D-Bus se i ne grade.
#pragma once

#ifdef AW_HAVE_DBUS
#include <QDBusConnection>

namespace aw {
using BusConnection = QDBusConnection;
inline BusConnection sessionBus() { return QDBusConnection::sessionBus(); }
}  // namespace aw

#else
#include <QString>

namespace aw {
class BusConnection {
public:
    explicit BusConnection(const QString& name = {}) : name_(name) {}
    bool isConnected() const { return false; }
    QString name() const { return name_; }

private:
    QString name_;
};
inline BusConnection sessionBus() { return BusConnection(); }
}  // namespace aw
#endif
