#pragma once

#include <QObject>
#include <QThread>
#include <atomic>
#include <mutex>
#include "playback/controller.h"

namespace aw {
class RadioRecorder : public QObject {
    Q_OBJECT
public:
    explicit RadioRecorder(PlaybackController* controller, QObject* parent);
    ~RadioRecorder() override;
    bool start(const QString& directory, bool split);
    void stop();
    bool active() const { return worker_ != nullptr; }
signals:
    void changed(bool active);
    void error(const QString& message);
private:
    void writeStream(Engine* engine, int rate, const QString& directory, bool split);
    PlaybackController* controller_;
    Engine* engine_ = nullptr;
    QThread* worker_ = nullptr;
    std::atomic_bool stopping_{false};
    std::mutex mutex_;
    QString title_;
    QString failure_;
    quint64 request_ = 0;
};
}
