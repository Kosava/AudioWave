// cpp/plugins/builtin/gamepad/linux_input.h
// Čitanje kontrolera direktno iz Linux evdev-a (/dev/input/event*), bez dodatnih biblioteka.
//
// - Kontroleri se pronalaze u /proc/bus/input/devices: uređaj sa „jsN“ rukovaocem ili sa dugmetom
//   BTN_SOUTH (A na Xbox kontroleru) je gamepad.
// - Događaji su `struct input_event`; čitaju se kad ih ima, preko QSocketNotifier-a, pa plugin ne
//   troši procesor dok se kontroler ne dira.
// - Opseg osa (palice, okidači) se čita ioctl-om EVIOCGABS; xpad, xpadneo, xone i hid-playstation
//   ga različito postavljaju, pa se vrednosti normalizuju.
#pragma once

#include <functional>
#include <set>

#include <QHash>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>

class QSocketNotifier;

namespace aw::builtin {

inline constexpr int kEvSyn = 0x00;
inline constexpr int kEvKey = 0x01;
inline constexpr int kEvAbs = 0x03;
inline constexpr int kBtnSouth = 0x130;
inline constexpr int kAbsX = 0x00;
inline constexpr int kAbsY = 0x01;
inline constexpr int kAbsZ = 0x02;
inline constexpr int kAbsRx = 0x03;
inline constexpr int kAbsRy = 0x04;
inline constexpr int kAbsRz = 0x05;
inline constexpr int kAbsHat0X = 0x10;
inline constexpr int kAbsHat0Y = 0x11;

// Linux kod tastera → ime u pluginu (Xbox raspored); prazno za nepoznat.
QString buttonName(int code);
// _IOR('E', 0x40 + axis, struct input_absinfo)
unsigned long eviocgabs(int axis);

struct AxisRange {
    int minimum = 0;
    int maximum = 0;
    int flat = 0;

    // Palica: -1..1 (sredina 0, mrtva zona `flat`); okidač: 0..1.
    double normalize(int value, bool centered) const;
};

using AxisRanges = QHash<int, AxisRange>;
const AxisRanges& defaultRanges();

struct InputDevice {
    QString name;
    QString path;
    QStringList handlers;
    bool operator==(const InputDevice&) const = default;
};

// „B: KEY=...“: heksadecimalne reči od najviših ka najnižim bitovima (po 64 ili 32 bita).
std::set<int> keyBits(const QString& words);
QList<InputDevice> findGamepads(const QString& devicesFile = QStringLiteral("/proc/bus/input/devices"),
                                const QString& devDir = QStringLiteral("/dev/input"));

// Otvara uređaj; vraća fd ili -1 (errno kaže zašto). Testovi ga zamenjuju.
using OpenDevice = std::function<int(const QString& path)>;
int openInputDevice(const QString& path);

// Čita jedan uređaj; `received` za svaki ulazni događaj, `lost` kad se uređaj izvuče.
class EventReader : public QObject {
    Q_OBJECT

public:
    // Baca std::system_error (sa errno) ako uređaj ne može da se otvori.
    EventReader(const InputDevice& device, const OpenDevice& open, QObject* parent = nullptr);
    ~EventReader() override;

    const InputDevice& device() const { return device_; }
    const AxisRanges& ranges() const { return ranges_; }
    bool isOpen() const { return fd_ >= 0; }
    void close();

signals:
    void received(int type, int code, int value);
    void lost(const QString& reason);

private:
    void read();

    InputDevice device_;
    AxisRanges ranges_;
    int fd_ = -1;
    QByteArray buffer_;
    QSocketNotifier* notifier_ = nullptr;
};

}  // namespace aw::builtin
