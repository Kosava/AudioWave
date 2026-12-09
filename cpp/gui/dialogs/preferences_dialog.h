// cpp/gui/dialogs/preferences_dialog.h
// Preferences (Edit → Preferences…, Ctrl+,): sva podešavanja plejera na jednom mestu.
//
// Stranice levo, sadržaj desno, kao u AIMP-u i Winampu. Svaka izmena važi odmah i čuva se u
// config.json pri izlasku, pa nema dugmadi OK/Cancel/Apply. Ista podešavanja menjaju se i na drugim
// mestima (meni View, desni klik na zaglavlje plejliste, prozor ekvilajzera); ova stranica tada sama
// osvežava prikaz.
//
// Stranica „Plugins“ otvara Plugin Manager i pokazuje koji pluginovi rade. Stranica „Sound“ ima
// ReplayGain i crossfade; ExtraStereo je uz ekvilajzer.
#pragma once

#include <QCheckBox>
#include <QRadioButton>
#include <QComboBox>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QHash>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QSpinBox>
#include <QStackedWidget>

#include "equalizer.h"
#include "playlist/playlist_model.h"
#include "settings/config.h"
#include "themes/theme_manager.h"

namespace aw {

class MainWindow;

// Kolone plejliste: štikliraj šta se vidi, prevuci ili pomeri dugmićima za redosled.
class ColumnEditor : public QWidget {
    Q_OBJECT

public:
    explicit ColumnEditor(MainWindow* window, QWidget* parent = nullptr);

    void refresh();
    QList<Column> columns() const;
    void move(int delta);

    QListWidget* list;
    QPushButton* up;
    QPushButton* down;
    QPushButton* reset;

private:
    void apply();
    void updateButtons();

    MainWindow* window_;
    bool updating_ = false;
};

class PreferencesDialog : public QDialog {
    Q_OBJECT

public:
    PreferencesDialog(MainWindow* window, AppConfig* config, ThemeManager* themes = nullptr);

    void showPage(const QString& key);
    QString currentPage() const;
    QStringList pageKeys() const;

    QListWidget* nav;
    QStackedWidget* stack;
    // General
    QCheckBox* trayIcon;
    QCheckBox* closeToTray;
    // Playback
    QComboBox* device;
    QSpinBox* volumeStep;
    QSpinBox* seekStep;
    // Sound (ReplayGain, crossfade)
    QComboBox* replayGainMode;
    QDoubleSpinBox* replayGainPreamp;
    QDoubleSpinBox* replayGainUntagged;
    QCheckBox* replayGainClipping;
    QCheckBox* crossfade;
    QDoubleSpinBox* crossfadeSeconds;
    QSpinBox* crossfadeManual;
    QCheckBox* crossfadeAlbum;
    // Playlist
    ColumnEditor* columns;
    QCheckBox* follow;
    QRadioButton* oneLine;      // raspored u jednom redu: „12. Artist - Naslov … 3:58“
    QRadioButton* inColumns;    // raspored u kolonama sa zaglavljem
    // Library
    QListWidget* libraryFolders = nullptr;
    QPushButton* libraryAdd = nullptr;
    QPushButton* libraryRemove = nullptr;
    QCheckBox* libraryScanOnStartup = nullptr;
    QPushButton* libraryRescan = nullptr;
    QLabel* libraryStatus = nullptr;
    // Equalizer
    EqualizerPanel* equalizer;
    // Appearance
    QComboBox* theme;
    QPushButton* themeCreator;
    QSpinBox* fontSize;
    QComboBox* seekBar;
    QComboBox* waveformStyle;
    QCheckBox* seekBarPulse;
    QCheckBox* customTitleBar;
    QComboBox* titleBarStyle;
    QCheckBox* showMenuBar;
    QCheckBox* menuButton;
    QPushButton* wmThemeWrite;
    QCheckBox* wmThemeSync;
    QLabel* wmThemeStatus;
    // Plugins
    QPushButton* pluginManager;
    QLabel* pluginSummary;

    void fillDevices();
    void syncTray();
    void syncPlugins();
    void syncLibrary();   // spisak foldera i stanje skeniranja
    // Theme Creator… : stavka plugina Theme Creator u meniju Plugins (ili stranica Plugins ako je isključen).
    void openThemeCreator();
    QAction* themeCreatorAction() const;

protected:
    void showEvent(QShowEvent* event) override;

private:
    QWidget* general();
    QWidget* playback();
    QWidget* sound();
    void storeSound();
    void syncSoundEnabled();
    void storeSeekBar();
    QWidget* playlist();
    QWidget* libraryPage();
    QWidget* equalizerPage();
    QWidget* appearance();
    QWidget* plugins();
    void syncTheme(const ThemePtr& theme);

    MainWindow* window_;
    AppConfig* config_;
    ThemeManager* themes_;
    bool pluginsWatched_ = false;
};

}  // namespace aw
