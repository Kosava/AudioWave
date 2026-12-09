// cpp/plugins/builtin/gamepad/gamepad_mapper.cpp
#include "gamepad/gamepad_mapper.h"

#include <QTimer>

namespace aw::builtin {

const QStringList& gamepadButtonNames() {
    static const QStringList names{QStringLiteral("a"),    QStringLiteral("b"),    QStringLiteral("x"),
                                   QStringLiteral("y"),    QStringLiteral("lb"),   QStringLiteral("rb"),
                                   QStringLiteral("lt"),   QStringLiteral("rt"),   QStringLiteral("view"),
                                   QStringLiteral("menu"), QStringLiteral("guide"), QStringLiteral("ls"),
                                   QStringLiteral("rs"),   QStringLiteral("up"),   QStringLiteral("down"),
                                   QStringLiteral("left"), QStringLiteral("right")};
    return names;
}

GamepadMapper::GamepadMapper(QObject* parent) : QObject(parent), timer_(new QTimer(this)) {
    timer_->setSingleShot(true);
    connect(timer_, &QTimer::timeout, this, &GamepadMapper::repeat);
}

void GamepadMapper::reset() {
    const QSet<QString> held = held_;
    for (const QString& name : held) {
        held_.remove(name);
        emit released(name);
    }
    sources_.clear();
    timer_->stop();
    repeatName_.clear();
}

void GamepadMapper::handle(int type, int code, int value, const AxisRanges* ranges) {
    if (type == kEvKey) {
        const QString name = buttonName(code);
        if (!name.isEmpty() && (value == 0 || value == 1)) set(name, QStringLiteral("key"), value == 1);   // 2 = autorepeat jezgra
    } else if (type == kEvAbs) {
        axis(code, value, ranges != nullptr ? *ranges : defaultRanges());
    }
}

void GamepadMapper::axis(int code, int value, const AxisRanges& ranges) {
    const auto it = ranges.constFind(code);
    if (it == ranges.cend()) return;
    const AxisRange& range = *it;
    if (code == kAbsHat0X || code == kAbsHat0Y) {
        const double position = range.normalize(value, true);
        const bool horizontal = code == kAbsHat0X;
        set(horizontal ? QStringLiteral("left") : QStringLiteral("up"), QStringLiteral("hat"), position < -0.5);
        set(horizontal ? QStringLiteral("right") : QStringLiteral("down"), QStringLiteral("hat"), position > 0.5);
    } else if (code == kAbsX || code == kAbsY) {
        const double position = range.normalize(value, true);
        const bool horizontal = code == kAbsX;
        threshold(horizontal ? QStringLiteral("left") : QStringLiteral("up"), QStringLiteral("stick"), -position, kStickOn, kStickOff);
        threshold(horizontal ? QStringLiteral("right") : QStringLiteral("down"), QStringLiteral("stick"), position, kStickOn, kStickOff);
    } else if (code == kAbsZ || code == kAbsRz) {
        const double position = range.normalize(value, false);
        threshold(code == kAbsZ ? QStringLiteral("lt") : QStringLiteral("rt"), QStringLiteral("axis"), position, kTriggerOn, kTriggerOff);
    }
}

void GamepadMapper::threshold(const QString& name, const QString& source, double amount, double on, double off) {
    const bool holding = sources_.value(name).contains(source);
    if (!holding && amount >= on) {
        set(name, source, true);
    } else if (holding && amount <= off) {
        set(name, source, false);
    }
}

void GamepadMapper::set(const QString& name, const QString& source, bool down) {
    QSet<QString>& sources = sources_[name];
    const bool was = !sources.isEmpty();
    if (down) {
        sources.insert(source);
    } else {
        sources.remove(source);
    }
    const bool now = !sources.isEmpty();
    if (now && !was) {
        held_.insert(name);
        emit pressed(name, false);
        if (repeating_.contains(name)) {
            repeatName_ = name;
            timer_->start(kRepeatDelayMs);
        }
    } else if (was && !now) {
        held_.remove(name);
        if (repeatName_ == name) {
            timer_->stop();
            repeatName_.clear();
        }
        emit released(name);
    }
}

void GamepadMapper::repeat() {
    const QString name = repeatName_;
    if (!name.isEmpty() && held_.contains(name)) {
        emit pressed(name, true);
        timer_->start(kRepeatIntervalMs);
    }
}

}  // namespace aw::builtin
