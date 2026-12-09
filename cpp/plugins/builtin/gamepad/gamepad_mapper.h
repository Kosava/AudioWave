// cpp/plugins/builtin/gamepad/gamepad_mapper.h
// Od sirovih evdev događaja do „pritisnut je taster X“.
//
// - D-pad (kao osa ili kao tasteri) i leva palica daju „up/down/left/right“;
// - okidači (osa ili taster) daju „lt/rt“ kad se pritisnu više od pola;
// - zadržan taster se ponavlja (`pressed` sa repeat=true) dok god ga plugin traži (setRepeating),
//   npr. za kretanje kroz listu ili jačinu zvuka.
// Svi kontroleri dele isto stanje tastera, pa isti pritisak sa dva uređaja (npr. pravi kontroler i
// virtuelni koji pravi Steam) daje jednu radnju, ne dve.
#pragma once

#include <QHash>
#include <QObject>
#include <QSet>
#include <QStringList>

#include "gamepad/linux_input.h"

class QTimer;

namespace aw::builtin {

inline constexpr double kStickOn = 0.6;   // palica: koliko daleko je „pritisak“
inline constexpr double kStickOff = 0.4;  // … a koliko blizu sredini je „pušteno“ (histereza)
inline constexpr double kTriggerOn = 0.5;
inline constexpr double kTriggerOff = 0.3;
inline constexpr int kRepeatDelayMs = 380;
inline constexpr int kRepeatIntervalMs = 90;

const QStringList& gamepadButtonNames();

class GamepadMapper : public QObject {
    Q_OBJECT

public:
    explicit GamepadMapper(QObject* parent = nullptr);

    QSet<QString> held() const { return held_; }
    void setRepeating(const QSet<QString>& names) { repeating_ = names; }
    // Kontroler je izvučen: sve se pušta, ponavljanje staje.
    void reset();
    // Jedan događaj; `ranges` su opsezi osa uređaja koji ga je poslao (nullptr = podrazumevani).
    void handle(int type, int code, int value, const AxisRanges* ranges = nullptr);

signals:
    void pressed(const QString& name, bool repeat);
    void released(const QString& name);

private:
    void axis(int code, int value, const AxisRanges& ranges);
    void threshold(const QString& name, const QString& source, double amount, double on, double off);
    void set(const QString& name, const QString& source, bool down);
    void repeat();

    QSet<QString> held_;
    QHash<QString, QSet<QString>> sources_;   // taster → izvori koji ga drže (hat, stick, key, axis)
    QSet<QString> repeating_;
    QString repeatName_;
    QTimer* timer_;
};

}  // namespace aw::builtin
