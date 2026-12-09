// cpp/tests/gui/icy_support.h
// Lokalni „internet radio“ za testove: MP3 stream bez kraja sa ICY metapodacima (Shoutcast/Icecast
// stil), u sopstvenim nitima (engine ga čita iz svoje niti). Prevod tests/icy_server.py.
//
// Server se kontroliše iz testa: `setTitle` menja naslov koji se šalje, `drop()` prekida sve veze,
// `refuse` odbija nove veze (503), a `connections` broji koliko puta se klijent povezao.
#pragma once

#include <atomic>
#include <chrono>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <QByteArray>
#include <QFile>
#include <QProcess>
#include <QStandardPaths>
#include <QString>

namespace aw::test {

inline constexpr int kIcyMetaInt = 4096;

// Sirovi MP3 okviri bez Xing/ID3 zaglavlja (inače FFmpeg zna trajanje, a radio ga nema).
// Prazno ako ffmpeg sa libmp3lame nije dostupan.
inline QByteArray makeMp3(const QString& path, double seconds = 4.0) {
    if (QStandardPaths::findExecutable(QStringLiteral("ffmpeg")).isEmpty()) return {};
    QProcess ffmpeg;
    ffmpeg.start(QStringLiteral("ffmpeg"),
                 {QStringLiteral("-v"), QStringLiteral("error"), QStringLiteral("-y"), QStringLiteral("-f"), QStringLiteral("lavfi"),
                  QStringLiteral("-i"), QStringLiteral("sine=frequency=440:duration=%1").arg(seconds), QStringLiteral("-ac"),
                  QStringLiteral("2"), QStringLiteral("-c:a"), QStringLiteral("libmp3lame"), QStringLiteral("-b:a"),
                  QStringLiteral("128k"), QStringLiteral("-write_xing"), QStringLiteral("0"), QStringLiteral("-id3v2_version"),
                  QStringLiteral("0"), QStringLiteral("-write_id3v1"), QStringLiteral("0"), QStringLiteral("-f"),
                  QStringLiteral("mp3"), path});
    if (!ffmpeg.waitForFinished(30000) || ffmpeg.exitCode() != 0) return {};
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

inline QByteArray icyMetadataBlock(const QByteArray& title) {
    const QByteArray payload = "StreamTitle='" + title + "';StreamUrl='';";
    const int blocks = static_cast<int>((payload.size() + 15) / 16);
    QByteArray out(1, static_cast<char>(blocks));
    out += payload;
    out.append(blocks * 16 - payload.size(), '\0');
    return out;
}

class IcyRadio {
public:
    IcyRadio(QByteArray mp3, std::string station = "Test FM", int bitrate = 128'000)
        : mp3_(std::move(mp3)), station_(std::move(station)), byteRate_(bitrate / 8) {
        listener_ = ::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
        const int yes = 1;
        ::setsockopt(listener_, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        address.sin_port = 0;
        ::bind(listener_, reinterpret_cast<sockaddr*>(&address), sizeof(address));
        ::listen(listener_, 16);
        socklen_t length = sizeof(address);
        ::getsockname(listener_, reinterpret_cast<sockaddr*>(&address), &length);
        port_ = ntohs(address.sin_port);
        acceptor_ = std::thread([this] { acceptLoop(); });
    }
    ~IcyRadio() { stop(); }

    QString url() const { return QStringLiteral("http://127.0.0.1:%1/live").arg(port_); }
    void setTitle(const QByteArray& title) {
        std::lock_guard<std::mutex> lock(mutex_);
        title_ = title;
    }
    // Prekida sve otvorene veze (kao kad stanica ili mreža pukne).
    void drop() { ++generation_; }
    void stop() {
        if (stopped_.exchange(true)) return;
        drop();
        ::shutdown(listener_, SHUT_RDWR);
        ::close(listener_);
        if (acceptor_.joinable()) acceptor_.join();
        std::vector<std::thread> clients;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            clients.swap(clients_);
        }
        for (std::thread& t : clients) t.join();
    }

    std::atomic<bool> refuse{false};
    std::atomic<int> connections{0};

private:
    void acceptLoop() {
        while (!stopped_) {
            pollfd fd{listener_, POLLIN, 0};
            if (::poll(&fd, 1, 100) <= 0) continue;
            const int client = ::accept4(listener_, nullptr, nullptr, SOCK_CLOEXEC);
            if (client < 0) continue;
            std::lock_guard<std::mutex> lock(mutex_);
            clients_.emplace_back([this, client] { serve(client); });
        }
    }

    bool sendAll(int fd, const char* data, size_t size) {
        while (size > 0) {
            const ssize_t sent = ::send(fd, data, size, MSG_NOSIGNAL);
            if (sent <= 0) return false;
            data += sent;
            size -= static_cast<size_t>(sent);
        }
        return true;
    }

    void serve(int fd) {
        ++connections;
        const int generation = generation_;
        std::string request;
        char buffer[2048];
        while (request.find("\r\n\r\n") == std::string::npos) {
            const ssize_t n = ::recv(fd, buffer, sizeof(buffer), 0);
            if (n <= 0) {
                ::close(fd);
                return;
            }
            request.append(buffer, static_cast<size_t>(n));
        }
        if (refuse) {
            const std::string body = "HTTP/1.0 503 Service Unavailable\r\nContent-Length: 0\r\n\r\n";
            sendAll(fd, body.data(), body.size());
            ::close(fd);
            return;
        }
        std::string lower = request;
        for (char& c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        const bool wantsMeta = lower.find("icy-metadata: 1") != std::string::npos;
        std::string head = "HTTP/1.0 200 OK\r\nContent-Type: audio/mpeg\r\nicy-name: " + station_ + "\r\nicy-genre: Test\r\n";
        if (wantsMeta) head += "icy-metaint: " + std::to_string(kIcyMetaInt) + "\r\n";
        head += "\r\n";
        if (!sendAll(fd, head.data(), head.size())) {
            ::close(fd);
            return;
        }
        qsizetype position = 0;
        qint64 sent = 0;
        const auto started = std::chrono::steady_clock::now();
        while (generation == generation_ && !stopped_) {
            QByteArray chunk;
            while (chunk.size() < kIcyMetaInt) {
                const QByteArray piece = mp3_.mid(position, kIcyMetaInt - chunk.size());
                chunk += piece;
                position = (position + piece.size()) % mp3_.size();
            }
            if (wantsMeta) {
                QByteArray title;
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    title = title_;
                }
                chunk += title.isEmpty() ? QByteArray(1, '\0') : icyMetadataBlock(title);
            }
            if (!sendAll(fd, chunk.constData(), static_cast<size_t>(chunk.size()))) break;
            sent += kIcyMetaInt;
            // Brže od realnog vremena na početku (napuni bafer), zatim u ritmu reprodukcije.
            const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
            const double ahead = static_cast<double>(sent) / byteRate_ - elapsed;
            if (ahead > 1.0) std::this_thread::sleep_for(std::chrono::duration<double>(std::min(ahead - 1.0, 0.2)));
        }
        ::shutdown(fd, SHUT_RDWR);
        ::close(fd);
    }

    QByteArray mp3_;
    std::string station_;
    int byteRate_;
    int listener_ = -1;
    int port_ = 0;
    std::mutex mutex_;
    QByteArray title_;
    std::atomic<int> generation_{0};
    std::atomic<bool> stopped_{false};
    std::thread acceptor_;
    std::vector<std::thread> clients_;
};

}  // namespace aw::test
