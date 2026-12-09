// cpp/plugins/builtin/gamepad/linux_input.cpp
#include "gamepad/linux_input.h"

#include <cerrno>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <system_error>

#include <fcntl.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <QFile>
#include <QLoggingCategory>
#include <QSocketNotifier>

Q_LOGGING_CATEGORY(lcGamepadInput, "audiowave.plugin.gamepad")

namespace aw::builtin {

QString buttonName(int code) {
    static const QHash<int, QString> names{
        {0x130, QStringLiteral("a")},    {0x131, QStringLiteral("b")},     {0x133, QStringLiteral("x")},
        {0x134, QStringLiteral("y")},    {0x136, QStringLiteral("lb")},    {0x137, QStringLiteral("rb")},
        // neki drajveri šalju okidače i kao tastere
        {0x138, QStringLiteral("lt")},   {0x139, QStringLiteral("rt")},    {0x13a, QStringLiteral("view")},
        {0x13b, QStringLiteral("menu")}, {0x13c, QStringLiteral("guide")}, {0x13d, QStringLiteral("ls")},
        {0x13e, QStringLiteral("rs")},
        // d-pad kao tasteri (bežični xpad)
        {0x220, QStringLiteral("up")},   {0x221, QStringLiteral("down")},  {0x222, QStringLiteral("left")},
        {0x223, QStringLiteral("right")},
    };
    return names.value(code);
}

unsigned long eviocgabs(int axis) {
    return EVIOCGABS(axis);
}

double AxisRange::normalize(int value, bool centered) const {
    const double span = static_cast<double>(maximum) - minimum;
    if (span <= 0) return 0.0;
    if (!centered) return std::clamp((value - minimum) / span, 0.0, 1.0);
    const double middle = (static_cast<double>(maximum) + minimum) / 2.0;
    const double offset = value - middle;
    if (std::abs(offset) <= flat) return 0.0;
    return std::clamp(offset / (span / 2.0), -1.0, 1.0);
}

const AxisRanges& defaultRanges() {
    static const AxisRanges ranges{
        {kAbsX, {-32768, 32767, 4000}}, {kAbsY, {-32768, 32767, 4000}}, {kAbsRx, {-32768, 32767, 4000}},
        {kAbsRy, {-32768, 32767, 4000}}, {kAbsZ, {0, 1023, 0}},          {kAbsRz, {0, 1023, 0}},
        {kAbsHat0X, {-1, 1, 0}},         {kAbsHat0Y, {-1, 1, 0}},
    };
    return ranges;
}

std::set<int> keyBits(const QString& words) {
    const QStringList parts = words.split(u' ', Qt::SkipEmptyParts);
    constexpr int width = static_cast<int>(sizeof(long) * 8);
    std::set<int> bits;
    for (qsizetype index = 0; index < parts.size(); ++index) {
        bool ok = false;
        const quint64 value = parts.at(parts.size() - 1 - index).toULongLong(&ok, 16);
        if (!ok) continue;
        for (int bit = 0; bit < width; ++bit) {
            if ((value >> bit) & 1U) bits.insert(static_cast<int>(index) * width + bit);
        }
    }
    return bits;
}

QList<InputDevice> findGamepads(const QString& devicesFile, const QString& devDir) {
    QFile file(devicesFile);
    if (!file.open(QIODevice::ReadOnly)) {
        qCDebug(lcGamepadInput, "cannot read %s: %s", qUtf8Printable(devicesFile), qUtf8Printable(file.errorString()));
        return {};
    }
    const QString text = QString::fromUtf8(file.readAll());
    QList<InputDevice> found;
    for (const QString& block : text.split(QStringLiteral("\n\n"))) {
        QString name;
        QStringList handlers;
        std::set<int> keys;
        for (const QString& line : block.split(u'\n')) {
            if (line.startsWith(QStringLiteral("N: Name="))) {
                name = line.mid(8).trimmed();
                while (name.startsWith(u'"')) name.remove(0, 1);
                while (name.endsWith(u'"')) name.chop(1);
            } else if (line.startsWith(QStringLiteral("H: Handlers="))) {
                handlers = line.mid(12).split(u' ', Qt::SkipEmptyParts);
            } else if (line.startsWith(QStringLiteral("B: KEY="))) {
                keys = keyBits(line.mid(7));
            }
        }
        QString event;
        for (const QString& h : handlers) {
            if (h.startsWith(QStringLiteral("event"))) {
                event = h;
                break;
            }
        }
        if (event.isEmpty()) continue;
        const bool joystick = std::any_of(handlers.begin(), handlers.end(), [](const QString& h) { return h.startsWith(QStringLiteral("js")); });
        if (joystick || keys.count(kBtnSouth) > 0) found.append({name.isEmpty() ? event : name, devDir + u'/' + event, handlers});
    }
    return found;
}

int openInputDevice(const QString& path) {
    return ::open(QFile::encodeName(path).constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
}

// ---- čitač -----------------------------------------------------------------------------------

EventReader::EventReader(const InputDevice& device, const OpenDevice& open, QObject* parent)
    : QObject(parent), device_(device), ranges_(defaultRanges()) {
    fd_ = open ? open(device.path) : openInputDevice(device.path);
    if (fd_ < 0) throw std::system_error(errno, std::generic_category(), device.path.toStdString());
    for (int axis : {kAbsX, kAbsY, kAbsZ, kAbsRx, kAbsRy, kAbsRz, kAbsHat0X, kAbsHat0Y}) {
        input_absinfo info{};
        if (::ioctl(fd_, EVIOCGABS(axis), &info) != 0) continue;   // nije evdev (testovi) ili osa ne postoji
        if (info.maximum > info.minimum) ranges_.insert(axis, {info.minimum, info.maximum, info.flat});
    }
    notifier_ = new QSocketNotifier(fd_, QSocketNotifier::Read, this);
    connect(notifier_, &QSocketNotifier::activated, this, &EventReader::read);
}

EventReader::~EventReader() {
    close();
}

void EventReader::close() {
    if (fd_ < 0) return;
    notifier_->setEnabled(false);
    ::close(fd_);
    fd_ = -1;
}

void EventReader::read() {
    if (fd_ < 0) return;
    char data[sizeof(input_event) * 64];
    const ssize_t count = ::read(fd_, data, sizeof(data));
    if (count < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) return;
        const QString reason = errno == ENODEV || errno == EIO ? QStringLiteral("disconnected")
                                                               : QString::fromLocal8Bit(std::strerror(errno));
        close();
        emit lost(reason);
        return;
    }
    if (count == 0) {   // kraj fajla: uređaj više ne postoji
        close();
        emit lost(QStringLiteral("disconnected"));
        return;
    }
    buffer_.append(data, count);
    const qsizetype usable = buffer_.size() - buffer_.size() % static_cast<qsizetype>(sizeof(input_event));
    QList<input_event> events;
    for (qsizetype offset = 0; offset < usable; offset += sizeof(input_event)) {
        input_event event{};
        std::memcpy(&event, buffer_.constData() + offset, sizeof(event));
        events.append(event);
    }
    buffer_.remove(0, usable);
    for (const input_event& event : events) {
        if (event.type == kEvKey || event.type == kEvAbs) emit received(event.type, event.code, event.value);
    }
}

}  // namespace aw::builtin
