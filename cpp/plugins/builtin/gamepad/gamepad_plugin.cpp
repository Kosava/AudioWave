// cpp/plugins/builtin/gamepad/gamepad_plugin.cpp
#include "gamepad/gamepad_plugin.h"

#include <cerrno>
#include <cstring>
#include <system_error>

#include <QCheckBox>
#include <QDir>
#include <QFileSystemWatcher>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QJsonObject>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

namespace aw::builtin {

namespace {

const QHash<QString, QString>& buttonLabels() {
    static const QHash<QString, QString> labels{
        {QStringLiteral("a"), QStringLiteral("A")},
        {QStringLiteral("b"), QStringLiteral("B")},
        {QStringLiteral("x"), QStringLiteral("X")},
        {QStringLiteral("y"), QStringLiteral("Y")},
        {QStringLiteral("lb"), QStringLiteral("LB (left bumper)")},
        {QStringLiteral("rb"), QStringLiteral("RB (right bumper)")},
        {QStringLiteral("lt"), QStringLiteral("LT (left trigger)")},
        {QStringLiteral("rt"), QStringLiteral("RT (right trigger)")},
        {QStringLiteral("view"), QStringLiteral("View / Back / Select")},
        {QStringLiteral("menu"), QStringLiteral("Menu / Start")},
        {QStringLiteral("guide"), QStringLiteral("Xbox / Home")},
        {QStringLiteral("ls"), QStringLiteral("Left stick click")},
        {QStringLiteral("rs"), QStringLiteral("Right stick click")},
        {QStringLiteral("up"), QStringLiteral("Up (D-pad, left stick)")},
        {QStringLiteral("down"), QStringLiteral("Down (D-pad, left stick)")},
        {QStringLiteral("left"), QStringLiteral("Left (D-pad, left stick)")},
        {QStringLiteral("right"), QStringLiteral("Right (D-pad, left stick)")},
    };
    return labels;
}

const QSet<QString>& repeatingActions() {
    static const QSet<QString> actions{QStringLiteral("seek_forward"), QStringLiteral("seek_back"),
                                       QStringLiteral("volume_up"),    QStringLiteral("volume_down"),
                                       QStringLiteral("cursor_up"),    QStringLiteral("cursor_down"),
                                       QStringLiteral("page_up"),      QStringLiteral("page_down")};
    return actions;
}

bool knownAction(const QString& action) {
    for (const auto& [key, _] : gamepadActionLabels()) {
        if (key == action) return true;
    }
    return false;
}

}  // namespace

const QList<std::pair<QString, QString>>& gamepadActionLabels() {
    static const QList<std::pair<QString, QString>> labels{
        {QStringLiteral("none"), QStringLiteral("Nothing")},
        {QStringLiteral("play_selected"), QStringLiteral("Play selected track")},
        {QStringLiteral("play_pause"), QStringLiteral("Play / Pause")},
        {QStringLiteral("stop"), QStringLiteral("Stop")},
        {QStringLiteral("next"), QStringLiteral("Next track")},
        {QStringLiteral("previous"), QStringLiteral("Previous track")},
        {QStringLiteral("seek_forward"), QStringLiteral("Seek forward 5 s")},
        {QStringLiteral("seek_back"), QStringLiteral("Seek back 5 s")},
        {QStringLiteral("volume_up"), QStringLiteral("Volume up")},
        {QStringLiteral("volume_down"), QStringLiteral("Volume down")},
        {QStringLiteral("mute"), QStringLiteral("Mute")},
        {QStringLiteral("cursor_up"), QStringLiteral("Move up in playlist")},
        {QStringLiteral("cursor_down"), QStringLiteral("Move down in playlist")},
        {QStringLiteral("page_up"), QStringLiteral("Page up")},
        {QStringLiteral("page_down"), QStringLiteral("Page down")},
        {QStringLiteral("show_playing"), QStringLiteral("Go to playing track")},
        {QStringLiteral("next_playlist"), QStringLiteral("Next playlist")},
        {QStringLiteral("previous_playlist"), QStringLiteral("Previous playlist")},
        {QStringLiteral("shuffle"), QStringLiteral("Shuffle on/off")},
        {QStringLiteral("repeat"), QStringLiteral("Repeat mode")},
        {QStringLiteral("show_window"), QStringLiteral("Show window")},
    };
    return labels;
}

const QHash<QString, QString>& gamepadDefaultMapping() {
    static const QHash<QString, QString> mapping{
        {QStringLiteral("a"), QStringLiteral("play_selected")},  {QStringLiteral("b"), QStringLiteral("play_pause")},
        {QStringLiteral("x"), QStringLiteral("stop")},           {QStringLiteral("y"), QStringLiteral("show_playing")},
        {QStringLiteral("lb"), QStringLiteral("previous")},      {QStringLiteral("rb"), QStringLiteral("next")},
        {QStringLiteral("lt"), QStringLiteral("volume_down")},   {QStringLiteral("rt"), QStringLiteral("volume_up")},
        {QStringLiteral("view"), QStringLiteral("mute")},        {QStringLiteral("menu"), QStringLiteral("next_playlist")},
        {QStringLiteral("guide"), QStringLiteral("none")},       {QStringLiteral("ls"), QStringLiteral("shuffle")},
        {QStringLiteral("rs"), QStringLiteral("repeat")},        {QStringLiteral("up"), QStringLiteral("cursor_up")},
        {QStringLiteral("down"), QStringLiteral("cursor_down")}, {QStringLiteral("left"), QStringLiteral("seek_back")},
        {QStringLiteral("right"), QStringLiteral("seek_forward")},
    };
    return mapping;
}

void GamepadPlugin::activate(plugin::Context& ctx) {
    ctx_ = &ctx;
    // Putanje se mogu promeniti u podešavanjima (koriste ih testovi, sa lažnim uređajem).
    devicesFile_ = ctx.settings().stringValue(QStringLiteral("devices_file"));
    if (devicesFile_.isEmpty()) devicesFile_ = QStringLiteral("/proc/bus/input/devices");
    devDir_ = ctx.settings().stringValue(QStringLiteral("dev_dir"));
    if (devDir_.isEmpty()) devDir_ = QStringLiteral("/dev/input");
    if (!windowActive) windowActive = [&ctx] { return ctx.ui().windowActive(); };
    mapper_ = new GamepadMapper(ctx.qobject());
    QObject::connect(mapper_, &GamepadMapper::pressed, ctx.qobject(),
                     ctx.guard([this](const QString& button, bool repeat) { onPressed(button, repeat); }));
    updateRepeating();
    rescanTimer_ = new QTimer(ctx.qobject());
    rescanTimer_->setSingleShot(true);
    QObject::connect(rescanTimer_, &QTimer::timeout, ctx.qobject(), ctx.guard([this] { rescan(); }));
    watcher_ = new QFileSystemWatcher(ctx.qobject());
    if (QDir(devDir_).exists()) watcher_->addPath(devDir_);
    QObject::connect(watcher_, &QFileSystemWatcher::directoryChanged, ctx.qobject(),
                     [this] { rescanTimer_->start(kGamepadRescanDelayMs); });
    rescan();
}

void GamepadPlugin::deactivate() {
    if (rescanTimer_ != nullptr) rescanTimer_->stop();
    for (EventReader* reader : std::as_const(readers_)) reader->close();
    readers_.clear();   // objekte briše kontekst (roditelj je ctx.qobject())
    order_.clear();
    if (mapper_ != nullptr) mapper_->reset();
}

// ---- uređaji ---------------------------------------------------------------------------------

QList<InputDevice> GamepadPlugin::devices() const {
    QList<InputDevice> list;
    for (const QString& path : order_) list.append(readers_.value(path)->device());
    return list;
}

void GamepadPlugin::rescan() {
    const QList<InputDevice> found = findGamepads(devicesFile_, devDir_);
    QSet<QString> paths;
    for (const InputDevice& device : found) paths.insert(device.path);
    for (const QString& path : QStringList(order_)) {
        if (!paths.contains(path)) drop(path);
    }
    for (auto it = problems_.begin(); it != problems_.end();) {
        it = paths.contains(it.key()) ? std::next(it) : problems_.erase(it);
    }
    for (const InputDevice& device : found) {
        if (readers_.contains(device.path)) continue;
        EventReader* reader = nullptr;
        try {
            reader = new EventReader(device, openDevice, ctx_->qobject());
        } catch (const std::system_error& error) {
            if (error.code().value() == EACCES || error.code().value() == EPERM) {
                problems_.insert(device.path, QStringLiteral("No permission to read %1 (%2). Most systems allow this "
                                                             "automatically; otherwise add yourself to the “input” group "
                                                             "and log in again.")
                                                  .arg(device.path, device.name));
                qCWarning(ctx_->log(), "cannot open %s: permission denied", qUtf8Printable(device.path));
            } else {
                problems_.insert(device.path, QStringLiteral("Cannot open %1 (%2): %3")
                                                  .arg(device.path, device.name,
                                                       QString::fromLocal8Bit(std::strerror(error.code().value()))));
            }
            continue;
        }
        const QString path = device.path;
        QObject::connect(reader, &EventReader::received, ctx_->qobject(), ctx_->guard([this, reader](int type, int code, int value) {
            mapper_->handle(type, code, value, &reader->ranges());
        }));
        QObject::connect(reader, &EventReader::lost, ctx_->qobject(),
                         ctx_->guard([this, path](const QString& reason) { onLost(path, reason); }));
        readers_.insert(path, reader);
        order_.append(path);
        problems_.remove(path);
        qCInfo(ctx_->log(), "controller connected: %s (%s)", qUtf8Printable(device.name), qUtf8Printable(path));
        ctx_->showStatus(QStringLiteral("Controller connected: %1").arg(device.name));
    }
    refreshSettingsLabel();
}

void GamepadPlugin::drop(const QString& path) {
    EventReader* reader = readers_.take(path);
    order_.removeAll(path);
    if (reader != nullptr) {
        reader->close();
        reader->deleteLater();
        mapper_->reset();
    }
}

void GamepadPlugin::onLost(const QString& path, const QString& reason) {
    const EventReader* reader = readers_.value(path);
    const QString name = reader != nullptr ? reader->device().name : path;
    drop(path);
    ctx_->showStatus(QStringLiteral("Controller %1: %2").arg(reason, name));
    refreshSettingsLabel();
}

// ---- ulaz ------------------------------------------------------------------------------------

bool GamepadPlugin::onlyWhenActive() const {
    return ctx_->settings().boolValue(QStringLiteral("only_when_active"), true);
}

QHash<QString, QString> GamepadPlugin::mapping() const {
    QHash<QString, QString> result = gamepadDefaultMapping();
    const QJsonObject saved = ctx_->settings().value(QStringLiteral("mapping")).toObject();
    for (auto it = saved.begin(); it != saved.end(); ++it) {
        const QString action = it.value().toString();
        if (result.contains(it.key()) && knownAction(action)) result.insert(it.key(), action);
    }
    return result;
}

void GamepadPlugin::updateRepeating() {
    QSet<QString> buttons;
    const QHash<QString, QString> current = mapping();
    for (auto it = current.cbegin(); it != current.cend(); ++it) {
        if (repeatingActions().contains(it.value())) buttons.insert(it.key());
    }
    mapper_->setRepeating(buttons);
}

void GamepadPlugin::onPressed(const QString& button, bool repeat) {
    if (onlyWhenActive() && !windowActive()) return;
    const QString action = mapping().value(button, QStringLiteral("none"));
    if (action == u"none" || (repeat && !repeatingActions().contains(action))) return;
    handled.append(action);
    while (handled.size() > 50) handled.removeFirst();
    run(action);
}

void GamepadPlugin::run(const QString& action) {
    plugin::Player& p = ctx_->player();
    plugin::Ui& ui = ctx_->ui();
    if (action == u"play_selected") ui.playSelected();
    else if (action == u"play_pause") p.togglePlayPause();
    else if (action == u"stop") p.stop();
    else if (action == u"next") p.next();
    else if (action == u"previous") p.previous();
    else if (action == u"seek_forward") seek(kGamepadSeekStepMs);
    else if (action == u"seek_back") seek(-kGamepadSeekStepMs);
    else if (action == u"volume_up") p.setVolume(std::min(p.volume() + kGamepadVolumeStep, 1.0));
    else if (action == u"volume_down") p.setVolume(std::max(p.volume() - kGamepadVolumeStep, 0.0));
    else if (action == u"mute") p.setMuted(!p.muted());
    else if (action == u"cursor_up") ui.moveCursor(-1);
    else if (action == u"cursor_down") ui.moveCursor(1);
    else if (action == u"page_up") ui.moveCursor(-kGamepadPageRows);
    else if (action == u"page_down") ui.moveCursor(kGamepadPageRows);
    else if (action == u"show_playing") ui.showPlaying();
    else if (action == u"next_playlist") ui.switchPlaylist(1);
    else if (action == u"previous_playlist") ui.switchPlaylist(-1);
    else if (action == u"shuffle") p.setShuffle(!p.shuffle());
    else if (action == u"repeat") {
        const QStringList order{QStringLiteral("off"), QStringLiteral("playlist"), QStringLiteral("track")};
        const qsizetype index = order.indexOf(p.repeat());
        p.setRepeat(index < 0 ? QStringLiteral("off") : order.at((index + 1) % 3));
    } else if (action == u"show_window") ui.showWindow();
}

void GamepadPlugin::seek(qint64 delta) {
    plugin::Player& player = ctx_->player();
    if (!player.seekable()) return;
    const qint64 duration = player.durationMs().value_or(0);
    const qint64 target = std::max<qint64>(player.positionMs() + delta, 0);
    player.seek(duration > 500 ? std::min(target, duration - 500) : target);
}

// ---- podešavanja -----------------------------------------------------------------------------

QString GamepadPlugin::statusText() const {
    QStringList lines;
    for (const InputDevice& device : devices()) lines.append(QStringLiteral("Connected: ") + device.name);
    for (const QString& problem : problems_) lines.append(problem);
    return lines.isEmpty() ? QStringLiteral("No controller found. Connect one by cable or Bluetooth.") : lines.join(u'\n');
}

void GamepadPlugin::refreshSettingsLabel() {
    if (settingsLabel_) settingsLabel_->setText(statusText());
}

void GamepadPlugin::setButton(const QString& button, const QString& action) {
    QHash<QString, QString> current = mapping();
    current.insert(button, action);
    QJsonObject changed;   // pamte se samo izmene
    for (auto it = current.cbegin(); it != current.cend(); ++it) {
        if (gamepadDefaultMapping().value(it.key()) != it.value()) changed.insert(it.key(), it.value());
    }
    ctx_->settings().setValue(QStringLiteral("mapping"), changed);
    updateRepeating();
}

QWidget* GamepadPlugin::createSettingsWidget(QWidget* parent) {
    auto* widget = new QWidget(parent);
    widget->setObjectName(QStringLiteral("gamepadSettings"));
    auto* layout = new QVBoxLayout(widget);
    auto* status = new QLabel(statusText(), widget);
    status->setObjectName(QStringLiteral("gamepadStatus"));
    status->setWordWrap(true);
    settingsLabel_ = status;
    auto* active = new QCheckBox(QStringLiteral("Only while the AudioWave window is active"), widget);
    active->setToolTip(QStringLiteral("Leave this on so that playing a game with the controller doesn't change the music"));
    active->setChecked(onlyWhenActive());
    QObject::connect(active, &QCheckBox::toggled, widget,
                     [this](bool on) { ctx_->settings().setValue(QStringLiteral("only_when_active"), on); });
    auto* box = new QGroupBox(QStringLiteral("Buttons"), widget);
    auto* grid = new QGridLayout(box);
    settingsCombos.clear();
    const QHash<QString, QString> current = mapping();
    int row = 0;
    for (const QString& button : gamepadButtonNames()) {
        auto* combo = new QComboBox(box);
        for (const auto& [action, text] : gamepadActionLabels()) combo->addItem(text, action);
        combo->setCurrentIndex(combo->findData(current.value(button)));
        QObject::connect(combo, &QComboBox::currentIndexChanged, widget,
                         [this, button, combo](int) { setButton(button, combo->currentData().toString()); });
        settingsCombos.insert(button, combo);
        auto* caption = new QLabel(buttonLabels().value(button), box);
        caption->setBuddy(combo);
        grid->addWidget(caption, row, 0);
        grid->addWidget(combo, row, 1);
        ++row;
    }
    auto* reset = new QPushButton(QStringLiteral("Reset to Defaults"), widget);
    QObject::connect(reset, &QPushButton::clicked, widget, [this] {
        ctx_->settings().setValue(QStringLiteral("mapping"), QJsonObject());
        updateRepeating();
        for (auto it = settingsCombos.begin(); it != settingsCombos.end(); ++it) {
            if (!it.value()) continue;
            const bool blocked = it.value()->blockSignals(true);
            it.value()->setCurrentIndex(it.value()->findData(gamepadDefaultMapping().value(it.key())));
            it.value()->blockSignals(blocked);
        }
    });
    auto* look = new QPushButton(QStringLiteral("Look for Controllers"), widget);
    QObject::connect(look, &QPushButton::clicked, widget, ctx_->guard([this] { rescan(); }));
    auto* form = new QFormLayout;
    form->addRow(status);
    form->addRow(active);
    layout->addLayout(form);
    layout->addWidget(box);
    auto* buttons = new QGridLayout;
    buttons->addWidget(look, 0, 0);
    buttons->addWidget(reset, 0, 1);
    layout->addLayout(buttons);
    return widget;
}

}  // namespace aw::builtin
