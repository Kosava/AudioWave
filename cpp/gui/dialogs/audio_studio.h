#pragma once
#include <QDialog>
#include <QSettings>
#include "equalizer.h"
class QDoubleSpinBox;
class QCheckBox;
class QComboBox;
namespace aw {
class AudioMonitor;
class PlaybackController;
struct PlaybackSettings;
class AudioStudio : public QDialog {
    Q_OBJECT
  public:
    AudioStudio(PlaybackController *, PlaybackSettings *, const QString &path, QWidget *parent = nullptr);

  private:
    void apply();
    void load(const QVariantList &);
    void output(QWidget *, PlaybackSettings *);
    PlaybackController *controller_;
    QSettings store_;
    AudioMonitor *curve_;
    QCheckBox *enabled_;
    QList<QDoubleSpinBox *> fields_;
    bool loading_ = false;
};
} // namespace aw
