// cpp/gui/dialogs/plugin_manager_dialog.h
// Plugin Manager: lista pluginova sa uključivanjem uživo, detaljima, greškama i podešavanjima.
#pragma once

#include <functional>

#include <QDialog>

class QLabel;
class QListWidget;
class QListWidgetItem;
class QPushButton;

namespace aw {

class PluginManager;
struct PluginRecord;

inline const QString kPluginTrustNote = QStringLiteral(
    "Plugins run with the same rights as AudioWave. Enable plugins from your plugins folder only if you trust "
    "their author.");

// Pita pre uključivanja korisničkog plugina; true = uključi.
using ConfirmEnable = std::function<bool(QWidget*, const PluginRecord&)>;
bool confirmUntrusted(QWidget* parent, const PluginRecord& record);

class PluginManagerDialog : public QDialog {
    Q_OBJECT

public:
    explicit PluginManagerDialog(PluginManager* plugins, QWidget* parent = nullptr,
                                 ConfirmEnable confirmEnable = confirmUntrusted);

    void refresh();
    PluginRecord* selected() const;
    // Otvara dijalog sa podešavanjima izabranog plugina; `exec` zamenjuju testovi.
    void openSettings();
    std::function<void(QDialog*)> exec = [](QDialog* dialog) { dialog->exec(); };

    QListWidget* list;
    QLabel* title;
    QLabel* meta;
    QLabel* description;
    QLabel* permissions;
    QLabel* status;
    QLabel* folder;
    QPushButton* settingsButton;
    QPushButton* reloadButton;
    QPushButton* openButton;
    QPushButton* openUserDirButton;
    QPushButton* rescanButton;

private:
    void onItemChanged(QListWidgetItem* item);
    void showDetails();
    void reloadSelected();
    static void openDirectory(const QString& directory, bool create);

    PluginManager* plugins_;
    ConfirmEnable confirm_;
    bool refreshing_ = false;
};

}  // namespace aw
