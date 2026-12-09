// cpp/tests/gui/dbus_support.h
// Lažni desktop za testove: privremena D-Bus magistrala (dbus-daemon), StatusNotifierWatcher (kao
// KDE Plasma) i servis za obaveštenja u posebnoj niti, plus pozivi kakve panel šalje ikoni.
// Prevod tests/fake_sni_host.py i tests/dbus_notification_server.py.
#pragma once

#include <atomic>
#include <memory>
#include <mutex>

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusVariant>
#include <QDBusVirtualObject>
#include <QElapsedTimer>
#include <QJsonObject>
#include <QProcess>
#include <QStandardPaths>
#include <QThread>
#include <QUuid>
#include <QVariantMap>

#include "test_support.h"

namespace aw::test {

// dbus-daemon samo za jedan test.
class PrivateBus {
public:
    PrivateBus() {
        if (QStandardPaths::findExecutable(QStringLiteral("dbus-daemon")).isEmpty()) return;
        process_.start(QStringLiteral("dbus-daemon"),
                       {QStringLiteral("--session"), QStringLiteral("--nofork"), QStringLiteral("--print-address=1")});
        if (!process_.waitForStarted(5000)) return;
        QElapsedTimer timer;
        timer.start();
        while (!process_.canReadLine() && timer.elapsed() < 5000) process_.waitForReadyRead(100);
        address = QString::fromUtf8(process_.readLine()).trimmed();
    }
    ~PrivateBus() {
        for (const QString& name : names_) QDBusConnection::disconnectFromBus(name);
        process_.terminate();
        process_.waitForFinished(5000);
    }
    bool ok() const { return !address.isEmpty(); }
    // Nova veza (svaka ima svoje jedinstveno ime na magistrali, kao novi proces).
    QDBusConnection connect() {
        const QString name = QStringLiteral("aw-test-") + QUuid::createUuid().toString(QUuid::Id128);
        names_.append(name);
        return QDBusConnection::connectToBus(address, name);
    }

    QString address;

private:
    QProcess process_;
    QStringList names_;
};

// Poziv bez blokiranja Qt petlje (ikona i servisi su u istom procesu i odgovaraju iz petlje).
inline QDBusMessage callAndWait(const QDBusConnection& bus, const QDBusMessage& message, int timeoutMs = 5000) {
    QDBusPendingCall pending = bus.asyncCall(message, timeoutMs);
    QElapsedTimer timer;
    timer.start();
    while (!pending.isFinished() && timer.elapsed() < timeoutMs + 500) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        QThread::msleep(1);
    }
    return pending.reply();
}

inline QDBusMessage method(const QString& service, const QString& path, const QString& iface, const QString& member,
                           const QVariantList& args = {}) {
    QDBusMessage message = QDBusMessage::createMethodCall(service, path, iface, member);
    message.setArguments(args);
    return message;
}

// org.kde.StatusNotifierWatcher + org.freedesktop.Notifications, u sopstvenoj niti i vezi.
class FakeDesktop : public QDBusVirtualObject {
    Q_OBJECT

public:
    struct Note {
        QString app;
        uint id = 0;
        QString summary;
        QString body;
        QStringList hints;
        int timeout = 0;
    };

    FakeDesktop(QString address, bool hostRegistered = true, bool notifications = true, bool watcher = true)
        : address_(std::move(address)), notifications_(notifications), watcher_(watcher) {
        this->hostRegistered = hostRegistered;
        thread_.start();
        moveToThread(&thread_);
        QMetaObject::invokeMethod(this, [this] { setup(); }, Qt::BlockingQueuedConnection);
    }
    ~FakeDesktop() override {
        QMetaObject::invokeMethod(this, [this] { teardown(); }, Qt::BlockingQueuedConnection);
        thread_.quit();
        thread_.wait();
    }

    QStringList items() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return items_;
    }
    QList<Note> notes() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return notes_;
    }

    std::atomic<bool> hostRegistered{true};

    QString introspect(const QString&) const override { return {}; }
    bool handleMessage(const QDBusMessage& message, const QDBusConnection& connection) override {
        const QString member = message.member();
        const QVariantList args = message.arguments();
        QVariantList reply;
        if (member == u"RegisterStatusNotifierItem") {
            std::lock_guard<std::mutex> lock(mutex_);
            items_.append(args.value(0).toString());
        } else if (member == u"Get") {
            reply = {QVariant::fromValue(QDBusVariant(hostRegistered.load()))};
        } else if (member == u"Notify") {
            std::lock_guard<std::mutex> lock(mutex_);
            uint id = args.value(1).toUInt();
            if (id == 0) id = ++nextId_;
            QStringList hints = args.value(6).toMap().keys();
            if (hints.isEmpty()) hints = qdbus_cast<QVariantMap>(args.value(6).value<QDBusArgument>()).keys();
            notes_.append({args.value(0).toString(), id, args.value(3).toString(), args.value(4).toString(), hints,
                           args.value(7).toInt()});
            reply = {id};
        }
        connection.send(message.createReply(reply));
        return true;
    }

private:
    void setup() {
        name_ = QStringLiteral("aw-fake-desktop-") + QUuid::createUuid().toString(QUuid::Id128);
        QDBusConnection bus = QDBusConnection::connectToBus(address_, name_);
        if (watcher_) {
            bus.registerVirtualObject(QStringLiteral("/StatusNotifierWatcher"), this);
            bus.registerService(QStringLiteral("org.kde.StatusNotifierWatcher"));
        }
        if (notifications_) {
            bus.registerVirtualObject(QStringLiteral("/org/freedesktop/Notifications"), this);
            bus.registerService(QStringLiteral("org.freedesktop.Notifications"));
        }
    }
    void teardown() {
        QDBusConnection bus(name_);
        bus.unregisterService(QStringLiteral("org.kde.StatusNotifierWatcher"));
        bus.unregisterService(QStringLiteral("org.freedesktop.Notifications"));
        bus.unregisterObject(QStringLiteral("/StatusNotifierWatcher"));
        bus.unregisterObject(QStringLiteral("/org/freedesktop/Notifications"));
        QDBusConnection::disconnectFromBus(name_);
        moveToThread(QCoreApplication::instance()->thread());
    }

    QString address_;
    QString name_;
    bool notifications_;
    bool watcher_;
    QThread thread_;
    mutable std::mutex mutex_;
    QStringList items_;
    QList<Note> notes_;
    uint nextId_ = 0;
};

// Pokreće komandu (npr. gdbus) bez blokiranja Qt petlje i vraća izlaz.
inline QString runTool(const QString& program, const QStringList& args, int timeoutMs = 10000) {
    QProcess process;
    process.setProcessChannelMode(QProcess::MergedChannels);
    process.start(program, args);
    QElapsedTimer timer;
    timer.start();
    while (process.state() != QProcess::NotRunning && timer.elapsed() < timeoutMs) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        process.waitForFinished(5);
    }
    if (process.state() != QProcess::NotRunning) process.kill();
    return QString::fromUtf8(process.readAll()).trimmed();
}

}  // namespace aw::test
