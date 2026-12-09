// cpp/tests/gui/http_support.h
// Mali HTTP/1.1 server za testove (lažni LRCLIB i Radio Browser): radi u Qt petlji testa, beleži
// zahteve i User-Agent, a odgovore daje funkcija testa. Prevod tests/fake_lrclib.py i
// tests/fake_radio_browser.py (deo sa serverom).
#pragma once

#include <functional>

#include <QHash>
#include <QPointer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>

namespace aw::test {

struct HttpRequest {
    QString method;
    QString path;      // bez upita
    QString target;    // ceo zahtev, npr. "/api/search?track_name=x"
    QHash<QString, QString> query;   // dekodovani parametri (i '+' kao razmak)
    QHash<QString, QString> headers;   // imena malim slovima
    QByteArray body;
};

struct HttpResponse {
    int status = 200;
    QByteArray body;
    QByteArray contentType = "application/json";
    QList<std::pair<QByteArray, QByteArray>> headers;
};

class FakeHttpServer : public QObject {
public:
    using Handler = std::function<HttpResponse(const HttpRequest&)>;

    explicit FakeHttpServer(Handler handler) : handler_(std::move(handler)) {
        server_.listen(QHostAddress::LocalHost, 0);
        connect(&server_, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket* socket = server_.nextPendingConnection()) {
                connect(socket, &QTcpSocket::readyRead, this, [this, socket] { onData(socket); });
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            }
        });
    }

    QString url() const { return QStringLiteral("http://127.0.0.1:%1").arg(server_.serverPort()); }
    QStringList paths() const {
        QStringList out;
        for (const HttpRequest& r : requests) out.append(r.path);
        return out;
    }

    QList<HttpRequest> requests;
    int fail = 0;   // toliko sledećih zahteva dobija 503
    int delayMs = 0;

private:
    void onData(QTcpSocket* socket) {
        QByteArray& buffer = buffers_[socket];
        buffer += socket->readAll();
        const qsizetype end = buffer.indexOf("\r\n\r\n");
        if (end < 0) return;
        const QList<QByteArray> head = buffer.left(end).split('\n');
        HttpRequest request;
        const QList<QByteArray> first = head.value(0).trimmed().split(' ');
        request.method = QString::fromLatin1(first.value(0));
        request.target = QString::fromLatin1(first.value(1));
        for (qsizetype i = 1; i < head.size(); ++i) {
            const QByteArray line = head.at(i).trimmed();
            const qsizetype colon = line.indexOf(':');
            if (colon > 0) {
                request.headers.insert(QString::fromLatin1(line.left(colon)).toLower(),
                                       QString::fromUtf8(line.mid(colon + 1).trimmed()));
            }
        }
        const qsizetype length = request.headers.value(QStringLiteral("content-length")).toLongLong();
        if (buffer.size() < end + 4 + length) return;
        request.body = buffer.mid(end + 4, length);
        buffers_.remove(socket);
        const QUrl url(request.target);
        request.path = url.path();
        QString rawQuery = url.query(QUrl::FullyEncoded);
        rawQuery.replace(u'+', QStringLiteral("%20"));
        for (const auto& [key, value] : QUrlQuery(rawQuery).queryItems(QUrl::FullyDecoded)) request.query.insert(key, value);
        requests.append(request);
        HttpResponse response;
        if (fail > 0) {
            --fail;
            response = {503, "{\"error\": \"unavailable\"}", "application/json", {}};
        } else {
            response = handler_(request);
        }
        QPointer<QTcpSocket> guarded = socket;
        auto send = [guarded, response] {
            if (!guarded) return;
            QByteArray out = "HTTP/1.1 " + QByteArray::number(response.status) + " X\r\nContent-Type: " +
                             response.contentType + "\r\nContent-Length: " + QByteArray::number(response.body.size()) +
                             "\r\nConnection: close\r\n";
            for (const auto& [name, value] : response.headers) out += name + ": " + value + "\r\n";
            out += "\r\n" + response.body;
            guarded->write(out);
            guarded->disconnectFromHost();
        };
        if (delayMs > 0) {
            QTimer::singleShot(delayMs, this, send);
        } else {
            send();
        }
    }

    Handler handler_;
    QTcpServer server_;
    QHash<QTcpSocket*, QByteArray> buffers_;
};

}  // namespace aw::test
