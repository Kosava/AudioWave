#pragma once
#include <QString>
class QMainWindow;
class QMenu;
namespace aw {
class PlaybackController;
void installRadioTools(QMainWindow* window, QMenu* menu, PlaybackController* controller, const QString& path);
}
