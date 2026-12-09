// cpp/core/app/single_instance.cpp
#include "single_instance.h"

#include <utility>

#ifndef _WIN32
#include <unistd.h>
#endif

#include <QRegularExpression>

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QSharedPointer>

#include "util/log.h"

namespace aw {

const QStringList& remoteCommands() {
    static const QStringList commands{QStringLiteral("play-pause"), QStringLiteral("play"), QStringLiteral("pause"),
                                      QStringLiteral("stop"),       QStringLiteral("next"), QStringLiteral("previous"),
                                      QStringLiteral("show")};
    return commands;
}

QString defaultSocketPath(const QString& appId) {
#ifdef _WIN32
    // Windows: ime named pipe-a (\\.\pipe\audiowave-<korisnik>), ne putanja.
    QString user = qEnvironmentVariable("USERNAME");
    user.remove(QRegularExpression(QStringLiteral("[^A-Za-z0-9_.-]")));
    return appId + u'-' + (user.isEmpty() ? QStringLiteral("user") : user);
#else
    const QString runtime = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (!runtime.isEmpty() && QFileInfo(runtime).isDir()) return runtime + u'/' + appId + QStringLiteral(".sock");
    return QDir::tempPath() + u'/' + appId + QStringLiteral("-%1.sock").arg(::getuid());
#endif
}

SingleInstance::SingleInstance(QString socketPath, QObject* parent) : QObject(parent), socketPath_(std::move(socketPath)) {}

SingleInstance::~SingleInstance() { close(); }

bool SingleInstance::sendToRunning(const QStringList& sources, const QString& command) {
    QLocalSocket socket;
    socket.connectToServer(socketPath_);
    if (!socket.waitForConnected(kConnectTimeoutMs)) return false;
    const QJsonObject message{{QStringLiteral("sources"), QJsonArray::fromStringList(sources)},
                              {QStringLiteral("command"), command}};
    socket.write(QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n');
    socket.flush();
    if (!socket.waitForBytesWritten(kConnectTimeoutMs) && socket.bytesToWrite()) return false;
    QByteArray reply;
    if (socket.waitForReadyRead(kConnectTimeoutMs * 3)) reply = socket.readAll().trimmed();
    socket.disconnectFromServer();
    return reply == "ok";
}

bool SingleInstance::listen() {
    auto* server = new QLocalServer(this);
    server->setSocketOptions(QLocalServer::UserAccessOption);
    if (!server->listen(socketPath_)) {
        // Ostatak srušene instance: niko se nije javio na sendToRunning, pa je soket mrtav.
        QLocalServer::removeServer(socketPath_);
        if (!server->listen(socketPath_)) {
            qCWarning(lcSingleInstance).noquote() << "single instance: cannot listen on" << socketPath_ + u':'
                                                  << server->errorString();
            delete server;
            return false;
        }
    }
    connect(server, &QLocalServer::newConnection, this, &SingleInstance::onConnection);
    server_ = server;
    return true;
}

void SingleInstance::close() {
    if (server_) {
        server_->close();
        server_->deleteLater();
        server_ = nullptr;
    }
}

void SingleInstance::onConnection() {
    if (!server_) return;
    while (server_->hasPendingConnections()) {
        QLocalSocket* socket = server_->nextPendingConnection();
        if (!socket) break;
        auto buffer = QSharedPointer<QByteArray>::create();
        const auto read = [this, socket, buffer] {
            buffer->append(socket->readAll());
            if (buffer->size() > kMaxMessageBytes) {
                socket->abort();
                return;
            }
            const qsizetype newline = buffer->indexOf('\n');
            if (newline < 0) return;
            QJsonParseError error{};
            const QJsonDocument doc = QJsonDocument::fromJson(buffer->left(newline), &error);
            if (error.error != QJsonParseError::NoError || !doc.isObject()) {
                socket->abort();
                return;
            }
            const QJsonObject message = doc.object();
            QStringList sources;
            for (const QJsonValue& v : message.value(QStringLiteral("sources")).toArray()) {
                if (v.isString()) sources.append(v.toString());
            }
            const QString command = message.value(QStringLiteral("command")).toString();
            buffer->clear();
            socket->write("ok\n");
            socket->flush();
            socket->disconnectFromServer();
            const bool known = remoteCommands().contains(command);
            if (known) emit commandReceived(command);
            if (!sources.isEmpty() || !known) emit sourcesReceived(sources);   // bez komande: podigni prozor
        };
        connect(socket, &QLocalSocket::readyRead, this, read);
        connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
        if (socket->bytesAvailable()) read();
    }
}

}  // namespace aw
