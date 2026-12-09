// cpp/gui/dialogs/preferences_dialog.cpp
#include "dialogs/preferences_dialog.h"

#include <algorithm>
#include <iterator>

#include <QAction>
#include <QClipboard>
#include <QGuiApplication>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QScrollArea>
#include <QShowEvent>
#include <QVBoxLayout>

#include "main_window.h"
#include "plugins/plugin_manager.h"
#include "themes/wm_theme.h"

namespace aw {

namespace {

constexpr const char* kPages[][2] = {
    {"general", "General"},     {"playback", "Playback"},     {"sound", "Sound"},     {"playlist", "Playlist"},
    {"library", "Library"},     {"equalizer", "Equalizer"}, {"appearance", "Appearance"}, {"plugins", "Plugins"},
};
constexpr int kPageCount = static_cast<int>(std::size(kPages));

QDoubleSpinBox* dbSpin(QWidget* parent, double value) {
    auto* spin = new QDoubleSpinBox(parent);
    spin->setRange(-15.0, 15.0);
    spin->setDecimals(1);
    spin->setSingleStep(0.5);
    spin->setSuffix(QStringLiteral(" dB"));
    spin->setMaximumWidth(110);
    spin->setValue(value);
    return spin;
}

std::pair<QWidget*, QVBoxLayout*> makePage(QWidget* parent, const QString& title, const QString& note = {}) {
    auto* page = new QWidget(parent);
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(12, 4, 4, 4);
    auto* heading = new QLabel(title, page);
    QFont font = heading->font();
    font.setPointSizeF(font.pointSizeF() * 1.25);
    font.setBold(true);
    heading->setFont(font);
    layout->addWidget(heading);
    if (!note.isEmpty()) {
        auto* text = new QLabel(note, page);
        text->setWordWrap(true);
        layout->addWidget(text);
    }
    return {page, layout};
}

}  // namespace

// ======================================================================
// ColumnEditor
// ======================================================================

ColumnEditor::ColumnEditor(MainWindow* window, QWidget* parent) : QWidget(parent), window_(window) {
    list = new QListWidget(this);
    list->setObjectName(QStringLiteral("columnList"));
    list->setDragDropMode(QAbstractItemView::InternalMove);
    list->setDefaultDropAction(Qt::MoveAction);
    connect(list, &QListWidget::itemChanged, this, [this] { apply(); });
    connect(list->model(), &QAbstractItemModel::rowsMoved, this, [this] { apply(); });
    connect(list, &QListWidget::currentRowChanged, this, [this] { updateButtons(); });
    up = new QPushButton(QStringLiteral("Move Up"), this);
    connect(up, &QPushButton::clicked, this, [this] { move(-1); });
    down = new QPushButton(QStringLiteral("Move Down"), this);
    connect(down, &QPushButton::clicked, this, [this] { move(1); });
    reset = new QPushButton(QStringLiteral("Reset to Default"), this);
    reset->setToolTip(QStringLiteral("Artist, Title, Duration"));
    connect(reset, &QPushButton::clicked, window_->view(), &PlaylistView::resetColumns);
    auto* buttons = new QVBoxLayout;
    buttons->addWidget(up);
    buttons->addWidget(down);
    buttons->addStretch(1);
    buttons->addWidget(reset);
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(list, 1);
    layout->addLayout(buttons);
    connect(window_->view(), &PlaylistView::columnsChanged, this, &ColumnEditor::refresh);
    refresh();
}

void ColumnEditor::refresh() {
    const QList<Column> visible = window_->view()->columnLayout().first;
    const QListWidgetItem* current = list->currentItem();
    const QVariant selected = current != nullptr ? current->data(Qt::UserRole) : QVariant();
    updating_ = true;
    list->clear();
    QList<Column> order = visible;
    for (Column c : allColumns()) {
        if (!order.contains(c)) order.append(c);
    }
    for (Column c : order) {
        auto* item = new QListWidgetItem(columnHeader(c), list);
        item->setData(Qt::UserRole, static_cast<int>(c));
        Qt::ItemFlags flags = Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled;
        if (c != Column::Title) {
            flags |= Qt::ItemIsUserCheckable;
        } else {
            item->setToolTip(QStringLiteral("The title is always shown"));
        }
        item->setFlags(flags);
        item->setCheckState(visible.contains(c) ? Qt::Checked : Qt::Unchecked);
        if (selected.isValid() && selected.toInt() == static_cast<int>(c)) list->setCurrentItem(item);
    }
    updating_ = false;
    updateButtons();
}

QList<Column> ColumnEditor::columns() const {
    QList<Column> result;
    for (int row = 0; row < list->count(); ++row) {
        const QListWidgetItem* item = list->item(row);
        if (item->checkState() == Qt::Checked) result.append(static_cast<Column>(item->data(Qt::UserRole).toInt()));
    }
    return result;
}

void ColumnEditor::move(int delta) {
    const int row = list->currentRow();
    const int target = row + delta;
    if (row < 0 || target < 0 || target >= list->count()) return;
    updating_ = true;
    QListWidgetItem* item = list->takeItem(row);
    list->insertItem(target, item);
    list->setCurrentRow(target);
    updating_ = false;
    apply();
}

void ColumnEditor::apply() {
    if (updating_) return;
    PlaylistView* view = window_->view();
    view->setColumnLayout(columns());
    emit view->columnsChanged();
}

void ColumnEditor::updateButtons() {
    const int row = list->currentRow();
    up->setEnabled(row > 0);
    down->setEnabled(row >= 0 && row < list->count() - 1);
}

// ======================================================================
// PreferencesDialog
// ======================================================================

PreferencesDialog::PreferencesDialog(MainWindow* window, AppConfig* config, ThemeManager* themes)
    : QDialog(window), window_(window), config_(config), themes_(themes) {
    setObjectName(QStringLiteral("preferencesDialog"));
    setWindowTitle(QStringLiteral("Preferences"));
    setModal(false);
    resize(820, 560);

    nav = new QListWidget(this);
    nav->setObjectName(QStringLiteral("preferencesPages"));
    nav->setFixedWidth(160);
    stack = new QStackedWidget(this);
    const std::function<QWidget*()> builders[] = {[this] { return general(); },  [this] { return playback(); },
                                                  [this] { return sound(); },    [this] { return playlist(); },
                                                  [this] { return libraryPage(); },
                                                  [this] { return equalizerPage(); },
                                                  [this] { return appearance(); }, [this] { return plugins(); }};
    static_assert(std::size(builders) == std::size(kPages));
    for (int i = 0; i < kPageCount; ++i) {
        stack->addWidget(builders[i]());
        auto* item = new QListWidgetItem(QString::fromLatin1(kPages[i][1]), nav);
        item->setData(Qt::UserRole, QString::fromLatin1(kPages[i][0]));
    }
    connect(nav, &QListWidget::currentRowChanged, stack, &QStackedWidget::setCurrentIndex);
    nav->setCurrentRow(0);

    auto* close = new QPushButton(QStringLiteral("Close"), this);
    close->setDefault(true);
    connect(close, &QPushButton::clicked, this, &QDialog::close);
    auto* note = new QLabel(QStringLiteral("Changes take effect right away."), this);
    note->setEnabled(false);
    auto* bottom = new QHBoxLayout;
    bottom->addWidget(note);
    bottom->addStretch(1);
    bottom->addWidget(close);
    auto* body = new QHBoxLayout;
    body->addWidget(nav);
    body->addWidget(stack, 1);
    auto* layout = new QVBoxLayout(this);
    layout->addLayout(body, 1);
    layout->addLayout(bottom);
}

QStringList PreferencesDialog::pageKeys() const {
    QStringList keys;
    for (int row = 0; row < nav->count(); ++row) keys.append(nav->item(row)->data(Qt::UserRole).toString());
    return keys;
}

void PreferencesDialog::showPage(const QString& key) {
    const int row = static_cast<int>(pageKeys().indexOf(key));
    if (row >= 0) nav->setCurrentRow(row);
}

QString PreferencesDialog::currentPage() const {
    const QListWidgetItem* item = nav->currentItem();
    return item != nullptr ? item->data(Qt::UserRole).toString() : QString();
}

// ---- General --------------------------------------------------------------------------------

QWidget* PreferencesDialog::general() {
    MainWindow* w = window_;
    auto [page, layout] = makePage(this, QStringLiteral("General"));
    auto* tray = new QGroupBox(QStringLiteral("Tray icon"), page);
    auto* form = new QVBoxLayout(tray);
    trayIcon = new QCheckBox(QStringLiteral("Show the icon in the system tray"), tray);
    trayIcon->setToolTip(QStringLiteral("Left click shows or hides the window, middle click plays or pauses, "
                                        "the mouse wheel changes the volume"));
    closeToTray = new QCheckBox(QStringLiteral("Closing the window keeps the music playing in the tray"), tray);
    form->addWidget(trayIcon);
    form->addWidget(closeToTray);
    // Iste radnje kao u meniju View, pa su meni i ova stranica uvek usklađeni.
    syncTray();
    connect(trayIcon, &QCheckBox::toggled, w->actTray, &QAction::setChecked);
    connect(closeToTray, &QCheckBox::toggled, w->actCloseToTray, &QAction::setChecked);
    connect(w->actTray, &QAction::toggled, this, &PreferencesDialog::syncTray);
    connect(w->actCloseToTray, &QAction::toggled, this, &PreferencesDialog::syncTray);

    auto* keys = new QGroupBox(QStringLiteral("Keyboard"), page);
    auto* keysLayout = new QHBoxLayout(keys);
    keysLayout->addWidget(new QLabel(QStringLiteral("All shortcuts, including those of plugins:"), keys));
    keysLayout->addStretch(1);
    auto* shortcuts = new QPushButton(QStringLiteral("Keyboard Shortcuts…"), keys);
    connect(shortcuts, &QPushButton::clicked, w, &MainWindow::showShortcuts);
    keysLayout->addWidget(shortcuts);
    layout->addWidget(tray);
    layout->addWidget(keys);
    layout->addStretch(1);
    return page;
}

void PreferencesDialog::syncTray() {
    MainWindow* w = window_;
    const std::pair<QCheckBox*, QAction*> pairs[] = {{trayIcon, w->actTray}, {closeToTray, w->actCloseToTray}};
    for (const auto& [box, action] : pairs) {
        const bool blocked = box->blockSignals(true);
        box->setChecked(action->isChecked());
        box->setEnabled(action->isEnabled());
        box->blockSignals(blocked);
    }
}

// ---- Playback -------------------------------------------------------------------------------

QWidget* PreferencesDialog::playback() {
    MainWindow* w = window_;
    auto [page, layout] = makePage(this, QStringLiteral("Playback"));
    auto* output = new QGroupBox(QStringLiteral("Output"), page);
    auto* form = new QFormLayout(output);
    device = new QComboBox(output);
    device->setObjectName(QStringLiteral("outputDevice"));
    fillDevices();
    connect(device, &QComboBox::activated, this, [this, w] { w->selectOutputDevice(device->currentData().toString()); });
    auto* refresh = new QPushButton(QStringLiteral("Refresh"), output);
    refresh->setToolTip(QStringLiteral("Look for newly connected devices (USB DAC, Bluetooth headphones…)"));
    connect(refresh, &QPushButton::clicked, this, &PreferencesDialog::fillDevices);
    auto* row = new QHBoxLayout;
    row->addWidget(device, 1);
    row->addWidget(refresh);
    form->addRow(QStringLiteral("Output device:"), row);

    auto* steps = new QGroupBox(QStringLiteral("Steps"), page);
    auto* stepsForm = new QFormLayout(steps);
    volumeStep = new QSpinBox(steps);
    volumeStep->setRange(1, 20);
    volumeStep->setMaximumWidth(110);
    volumeStep->setSuffix(QStringLiteral(" %"));
    volumeStep->setValue(config_->playback.volumeStep);
    volumeStep->setToolTip(QStringLiteral("Ctrl+↑ / Ctrl+↓ and one notch of the mouse wheel over the tray icon"));
    connect(volumeStep, &QSpinBox::valueChanged, this, [this, w](int value) {
        config_->playback.volumeStep = value;
        w->applyStepSettings();
    });
    seekStep = new QSpinBox(steps);
    seekStep->setRange(1, 60);
    seekStep->setMaximumWidth(110);
    seekStep->setSuffix(QStringLiteral(" s"));
    seekStep->setValue(config_->playback.seekStep);
    seekStep->setToolTip(QStringLiteral("← / → in the playlist and Playback → Seek"));
    connect(seekStep, &QSpinBox::valueChanged, this, [this, w](int value) {
        config_->playback.seekStep = value;
        w->applyStepSettings();
    });
    stepsForm->addRow(QStringLiteral("Volume step:"), volumeStep);
    stepsForm->addRow(QStringLiteral("Seek step:"), seekStep);

    auto* sound = new QGroupBox(QStringLiteral("Sound"), page);
    auto* soundLayout = new QHBoxLayout(sound);
    soundLayout->addWidget(new QLabel(QStringLiteral("ReplayGain, crossfade, equalizer and ExtraStereo:"), sound));
    soundLayout->addStretch(1);
    auto* openSound = new QPushButton(QStringLiteral("ReplayGain && Crossfade…"), sound);
    connect(openSound, &QPushButton::clicked, this, [this] { showPage(QStringLiteral("sound")); });
    soundLayout->addWidget(openSound);
    auto* openEq = new QPushButton(QStringLiteral("Equalizer…"), sound);
    connect(openEq, &QPushButton::clicked, this, [this] { showPage(QStringLiteral("equalizer")); });
    soundLayout->addWidget(openEq);
    layout->addWidget(output);
    layout->addWidget(steps);
    layout->addWidget(sound);
    layout->addStretch(1);
    return page;
}

void PreferencesDialog::fillDevices() {
    const QString selected = config_->playback.outputDevice;
    device->clear();
    device->addItem(QStringLiteral("System default"), QString());
    for (const OutputDevice& d : window_->controller()->devices()) {
        device->addItem(d.name + (d.isDefault ? QStringLiteral("  (default)") : QString()), d.name);
    }
    int index = device->findData(selected);
    if (index < 0 && !selected.isEmpty()) {
        device->addItem(selected + QStringLiteral("  (not connected)"), selected);
        index = device->count() - 1;
    }
    device->setCurrentIndex(std::max(index, 0));
}

// ---- Sound --------------------------------------------------------------------------------

QWidget* PreferencesDialog::sound() {
    auto [page, layout] = makePage(this, QStringLiteral("Sound"),
                                   QStringLiteral("Changes are heard within a moment, also in the track that is playing."));
    const AudioSettings& a = config_->audio;

    auto* rg = new QGroupBox(QStringLiteral("ReplayGain"), page);
    auto* rgForm = new QFormLayout(rg);
    auto* rgNote = new QLabel(QStringLiteral("Plays every track equally loud, using the ReplayGain values stored in the "
                                             "files (by foobar2000, MusicBrainz Picard, rsgain, loudgain…)."),
                              rg);
    rgNote->setWordWrap(true);
    rgForm->addRow(rgNote);
    replayGainMode = new QComboBox(rg);
    replayGainMode->setObjectName(QStringLiteral("replayGainMode"));
    replayGainMode->addItem(QStringLiteral("Off"), QStringLiteral("off"));
    replayGainMode->addItem(QStringLiteral("Track gain"), QStringLiteral("track"));
    replayGainMode->addItem(QStringLiteral("Album gain"), QStringLiteral("album"));
    replayGainMode->addItem(QStringLiteral("Automatic (album, track gain in shuffle)"), QStringLiteral("auto"));
    replayGainMode->setCurrentIndex(std::max(replayGainMode->findData(a.replayGainMode), 0));
    replayGainMode->setToolTip(QStringLiteral("Album gain keeps the loud and quiet songs of an album as the artist "
                                              "meant them; track gain makes every song equally loud"));
    rgForm->addRow(QStringLiteral("Mode:"), replayGainMode);
    replayGainPreamp = dbSpin(rg, a.replayGainPreampDb);
    replayGainPreamp->setObjectName(QStringLiteral("replayGainPreamp"));
    replayGainPreamp->setToolTip(QStringLiteral("Added to the value of every file (ReplayGain makes music about "
                                                "as loud as -18 LUFS; +3 to +6 dB is common)"));
    rgForm->addRow(QStringLiteral("Preamp:"), replayGainPreamp);
    replayGainUntagged = dbSpin(rg, a.replayGainUntaggedDb);
    replayGainUntagged->setObjectName(QStringLiteral("replayGainUntagged"));
    replayGainUntagged->setToolTip(QStringLiteral("Files without ReplayGain values and internet radio"));
    rgForm->addRow(QStringLiteral("Files without ReplayGain:"), replayGainUntagged);
    replayGainClipping = new QCheckBox(QStringLiteral("Prevent clipping (never raise a track above its peak)"), rg);
    replayGainClipping->setChecked(a.replayGainPreventClipping);
    rgForm->addRow(replayGainClipping);

    auto* xf = new QGroupBox(QStringLiteral("Crossfade"), page);
    auto* xfForm = new QFormLayout(xf);
    crossfade = new QCheckBox(QStringLiteral("Fade one track into the next"), xf);
    crossfade->setObjectName(QStringLiteral("crossfade"));
    crossfade->setChecked(a.crossfade);
    crossfade->setToolTip(QStringLiteral("Off: tracks follow each other without a gap (gapless)"));
    xfForm->addRow(crossfade);
    crossfadeSeconds = new QDoubleSpinBox(xf);
    crossfadeSeconds->setObjectName(QStringLiteral("crossfadeSeconds"));
    crossfadeSeconds->setRange(0.5, 12.0);
    crossfadeSeconds->setDecimals(1);
    crossfadeSeconds->setSingleStep(0.5);
    crossfadeSeconds->setSuffix(QStringLiteral(" s"));
    crossfadeSeconds->setMaximumWidth(110);
    crossfadeSeconds->setValue(a.crossfadeSeconds);
    xfForm->addRow(QStringLiteral("Overlap:"), crossfadeSeconds);
    crossfadeAlbum = new QCheckBox(QStringLiteral("Also between tracks of the same album"), xf);
    crossfadeAlbum->setChecked(a.crossfadeSameAlbum);
    crossfadeAlbum->setToolTip(QStringLiteral("Usually off: live albums and DJ mixes are meant to flow without a fade"));
    xfForm->addRow(crossfadeAlbum);
    crossfadeManual = new QSpinBox(xf);
    crossfadeManual->setObjectName(QStringLiteral("crossfadeManual"));
    crossfadeManual->setRange(0, 3000);
    crossfadeManual->setSingleStep(100);
    crossfadeManual->setSuffix(QStringLiteral(" ms"));
    crossfadeManual->setSpecialValueText(QStringLiteral("Off"));
    crossfadeManual->setMaximumWidth(110);
    crossfadeManual->setValue(a.crossfadeManualMs);
    crossfadeManual->setToolTip(QStringLiteral("When you pick another track while one is playing, the two fade into "
                                               "each other instead of a hard cut"));
    xfForm->addRow(QStringLiteral("When changing tracks yourself:"), crossfadeManual);

    connect(replayGainMode, &QComboBox::activated, this, [this] { storeSound(); });
    for (QDoubleSpinBox* spin : {replayGainPreamp, replayGainUntagged, crossfadeSeconds}) {
        connect(spin, &QDoubleSpinBox::valueChanged, this, [this] { storeSound(); });
    }
    connect(crossfadeManual, &QSpinBox::valueChanged, this, [this] { storeSound(); });
    for (QCheckBox* box : {replayGainClipping, crossfade, crossfadeAlbum}) {
        connect(box, &QCheckBox::toggled, this, [this] { storeSound(); });
    }
    syncSoundEnabled();
    layout->addWidget(rg);
    layout->addWidget(xf);
    layout->addStretch(1);
    return page;
}

void PreferencesDialog::storeSound() {
    AudioSettings& a = config_->audio;
    a.replayGainMode = replayGainMode->currentData().toString();
    a.replayGainPreampDb = replayGainPreamp->value();
    a.replayGainUntaggedDb = replayGainUntagged->value();
    a.replayGainPreventClipping = replayGainClipping->isChecked();
    a.crossfade = crossfade->isChecked();
    a.crossfadeSeconds = crossfadeSeconds->value();
    a.crossfadeManualMs = crossfadeManual->value();
    a.crossfadeSameAlbum = crossfadeAlbum->isChecked();
    syncSoundEnabled();
    window_->applyAudioSettings();
}

void PreferencesDialog::syncSoundEnabled() {
    const bool rgOn = replayGainMode->currentData().toString() != u"off";
    for (QWidget* w : std::initializer_list<QWidget*>{replayGainPreamp, replayGainUntagged, replayGainClipping}) {
        w->setEnabled(rgOn);
    }
    crossfadeSeconds->setEnabled(crossfade->isChecked());
    crossfadeAlbum->setEnabled(crossfade->isChecked());
}

// ---- Playlist -------------------------------------------------------------------------------

QWidget* PreferencesDialog::playlist() {
    auto [page, layout] = makePage(this, QStringLiteral("Playlist"));
    auto* look = new QGroupBox(QStringLiteral("Layout"), page);
    auto* lookLayout = new QVBoxLayout(look);
    oneLine = new QRadioButton(QStringLiteral("One line: 12.  Artist - Title, the length on the right"), look);
    oneLine->setObjectName(QStringLiteral("playlistOneLine"));
    inColumns = new QRadioButton(QStringLiteral("Columns, with a header you can sort by"), look);
    inColumns->setObjectName(QStringLiteral("playlistColumns"));
    lookLayout->addWidget(oneLine);
    lookLayout->addWidget(inColumns);
    const bool compact = config_->playlist.layout != u"columns";
    oneLine->setChecked(compact);
    inColumns->setChecked(!compact);
    layout->addWidget(look);

    auto* columnsBox = new QGroupBox(QStringLiteral("Columns"), page);
    auto* columnsLayout = new QVBoxLayout(columnsBox);
    auto* columnsNote = new QLabel(QStringLiteral("Columns shown in every playlist, in this order. Drag a column or use "
                                                  "the buttons to move it; you can also drag the column headers and "
                                                  "right-click them in the playlist."),
                                   columnsBox);
    columnsNote->setWordWrap(true);
    columnsLayout->addWidget(columnsNote);
    columns = new ColumnEditor(window_, columnsBox);
    columnsLayout->addWidget(columns, 1);
    columnsBox->setVisible(!compact);   // kolone su bitne samo za raspored u kolonama
    layout->addWidget(columnsBox, 1);
    auto* filler = new QWidget(page);    // u jednom redu: prazno mesto umesto liste kolona
    filler->setVisible(compact);
    layout->addWidget(filler, 1);
    connect(inColumns, &QRadioButton::toggled, this, [this, columnsBox, filler](bool on) {
        config_->playlist.layout = on ? QStringLiteral("columns") : QStringLiteral("compact");
        columnsBox->setVisible(on);
        filler->setVisible(!on);
        window_->applyColumnSettings();
    });
    follow = new QCheckBox(QStringLiteral("Scroll to the playing track when a new track starts"), page);
    follow->setChecked(config_->playlist.followPlaying);
    connect(follow, &QCheckBox::toggled, this, [this](bool on) { config_->playlist.followPlaying = on; });
    layout->addWidget(follow);
    return page;
}

// ---- Library --------------------------------------------------------------------------------

QWidget* PreferencesDialog::libraryPage() {
    auto [page, layout] = makePage(this, QStringLiteral("Library"),
                                   QStringLiteral("Folders with your music. AudioWave reads their tags once and sorts the "
                                                  "music into albums, artists and genres (View → Library, Ctrl+B). Only "
                                                  "new and changed files are read again."));
    LibraryService* library = window_->library();
    libraryFolders = new QListWidget(page);
    libraryFolders->setObjectName(QStringLiteral("libraryFolders"));
    libraryFolders->setSelectionMode(QAbstractItemView::SingleSelection);
    libraryAdd = new QPushButton(QStringLiteral("Add Folder…"), page);
    libraryAdd->setObjectName(QStringLiteral("libraryAdd"));
    libraryRemove = new QPushButton(QStringLiteral("Remove"), page);
    libraryRemove->setObjectName(QStringLiteral("libraryRemove"));
    libraryRemove->setToolTip(QStringLiteral("The folder leaves the library; your files are not touched"));
    libraryRescan = new QPushButton(QStringLiteral("Rescan Now"), page);
    libraryRescan->setObjectName(QStringLiteral("libraryRescan"));
    auto* buttons = new QVBoxLayout;
    buttons->addWidget(libraryAdd);
    buttons->addWidget(libraryRemove);
    buttons->addSpacing(12);
    buttons->addWidget(libraryRescan);
    buttons->addStretch(1);
    auto* row = new QHBoxLayout;
    row->addWidget(libraryFolders, 1);
    row->addLayout(buttons);
    layout->addLayout(row, 1);
    libraryScanOnStartup = new QCheckBox(QStringLiteral("Look for new and changed files when AudioWave starts"), page);
    libraryScanOnStartup->setChecked(config_->library.scanOnStartup);
    layout->addWidget(libraryScanOnStartup);
    libraryStatus = new QLabel(page);
    libraryStatus->setObjectName(QStringLiteral("libraryStatus"));
    libraryStatus->setForegroundRole(QPalette::PlaceholderText);
    layout->addWidget(libraryStatus);

    connect(libraryAdd, &QPushButton::clicked, window_, &MainWindow::addLibraryFolder);
    connect(libraryRemove, &QPushButton::clicked, this, [this] {
        QListWidgetItem* item = libraryFolders->currentItem();
        if (!item) return;
        config_->library.folders.removeAll(item->text());
        window_->applyLibraryFolders();
        syncLibrary();
    });
    connect(libraryFolders, &QListWidget::currentRowChanged, this, [this] { syncLibrary(); });
    connect(libraryScanOnStartup, &QCheckBox::toggled, this, [this](bool on) { config_->library.scanOnStartup = on; });
    if (library != nullptr) {
        connect(libraryRescan, &QPushButton::clicked, library, &LibraryService::rescan);
        connect(library, &LibraryService::scanStarted, this, &PreferencesDialog::syncLibrary);
        connect(library, &LibraryService::scanFinished, this, &PreferencesDialog::syncLibrary);
        connect(library, &LibraryService::catalogChanged, this, &PreferencesDialog::syncLibrary);
        connect(library, &LibraryService::scanProgress, this, [this](int found, int read, int toRead) {
            libraryStatus->setText(toRead > 0 ? QStringLiteral("Reading tags: %1 of %2…").arg(read).arg(toRead)
                                              : QStringLiteral("Scanning: %1 files found…").arg(found));
        });
    } else {
        page->setEnabled(false);
    }
    syncLibrary();
    return page;
}

void PreferencesDialog::syncLibrary() {
    if (!libraryFolders) return;
    const QString selected = libraryFolders->currentItem() ? libraryFolders->currentItem()->text() : QString();
    const bool blocked = libraryFolders->blockSignals(true);
    libraryFolders->clear();
    for (const QString& f : config_->library.folders) {
        auto* item = new QListWidgetItem(f, libraryFolders);
        item->setIcon(window_->icon(QStringLiteral("folder-open")));
        if (!QFileInfo(f).isDir()) item->setToolTip(QStringLiteral("Not reachable right now (disk not connected?)"));
        if (f == selected) libraryFolders->setCurrentItem(item);
    }
    libraryFolders->blockSignals(blocked);
    libraryRemove->setEnabled(libraryFolders->currentItem() != nullptr);
    LibraryService* library = window_->library();
    libraryRescan->setEnabled(library && !config_->library.folders.isEmpty() && !library->scanning());
    if (!library) {
        libraryStatus->setText(QStringLiteral("The library is not available."));
    } else if (library->scanning()) {
        libraryStatus->setText(QStringLiteral("Scanning…"));
    } else if (config_->library.folders.isEmpty()) {
        libraryStatus->setText(QStringLiteral("No folders yet."));
    } else {
        const CatalogPtr c = library->catalog();
        libraryStatus->setText(QStringLiteral("%1 tracks in %2 albums, %3 artists.")
                                   .arg(c->tracks().size())
                                   .arg(c->albums().size())
                                   .arg(c->artists().size()));
    }
}

// ---- Equalizer ------------------------------------------------------------------------------

QWidget* PreferencesDialog::equalizerPage() {
    auto [page, layout] = makePage(this, QStringLiteral("Equalizer"),
                                   QStringLiteral("The same equalizer is in View → Equalizer (Ctrl+E). "
                                                  "Changes are heard immediately."));
    equalizer = new EqualizerPanel(window_->equalizer(), page);
    layout->addWidget(equalizer, 1);
    return page;
}

// ---- Appearance -----------------------------------------------------------------------------

QWidget* PreferencesDialog::appearance() {
    auto [page, layout] = makePage(this, QStringLiteral("Appearance"));
    auto* box = new QGroupBox(QStringLiteral("Theme"), page);
    auto* form = new QFormLayout(box);
    theme = new QComboBox(box);
    theme->setObjectName(QStringLiteral("themeChoice"));
    if (themes_ != nullptr) {
        for (const ThemePtr& t : themes_->themes()) {
            theme->addItem(t->builtin ? t->name : t->name + QStringLiteral("  (yours)"), t->id);
        }
        theme->setCurrentIndex(std::max(theme->findData(config_->appearance.theme), 0));
        connect(theme, &QComboBox::activated, this, [this] { window_->setTheme(theme->currentData().toString()); });
        connect(themes_, &ThemeManager::themeChanged, this, &PreferencesDialog::syncTheme);
    } else {
        theme->setEnabled(false);
    }
    form->addRow(QStringLiteral("Theme:"), theme);
    themeCreator = new QPushButton(QStringLiteral("Theme Creator…"), box);
    themeCreator->setToolTip(QStringLiteral("Make your own theme (Theme Creator plugin)"));
    connect(themeCreator, &QPushButton::clicked, this, &PreferencesDialog::openThemeCreator);
    auto* creatorRow = new QHBoxLayout;
    creatorRow->addWidget(themeCreator);
    creatorRow->addStretch(1);
    form->addRow(QString(), creatorRow);

    auto* text = new QGroupBox(QStringLiteral("Playlist text"), page);
    auto* textForm = new QFormLayout(text);
    fontSize = new QSpinBox(text);
    fontSize->setRange(6, 24);
    fontSize->setMaximumWidth(110);
    fontSize->setSpecialValueText(QStringLiteral("System"));
    fontSize->setSuffix(QStringLiteral(" pt"));
    fontSize->setValue(config_->playlist.fontSize > 0 ? config_->playlist.fontSize : 6);
    fontSize->setToolTip(QStringLiteral("Bigger text is easier to read from the sofa"));
    connect(fontSize, &QSpinBox::valueChanged, this, [this](int value) {
        config_->playlist.fontSize = value <= 6 ? 0 : value;
        window_->applyPlaylistFont();
    });
    textForm->addRow(QStringLiteral("Text size:"), fontSize);

    auto* bar = new QGroupBox(QStringLiteral("Seek bar"), page);
    auto* barForm = new QFormLayout(bar);
    seekBar = new QComboBox(bar);
    seekBar->setObjectName(QStringLiteral("seekBarLook"));
    seekBar->addItem(QStringLiteral("Classic"), QStringLiteral("classic"));
    seekBar->addItem(QStringLiteral("Waveform of the track"), QStringLiteral("waveform"));
    seekBar->setCurrentIndex(std::max(seekBar->findData(config_->appearance.seekBar), 0));
    seekBar->setToolTip(QStringLiteral("Waveform: the seek bar shows the loud and quiet parts of the whole track; "
                                       "internet radio pulses with the music"));
    barForm->addRow(QStringLiteral("Look:"), seekBar);
    waveformStyle = new QComboBox(bar);
    waveformStyle->setObjectName(QStringLiteral("waveformStyle"));
    waveformStyle->addItem(QStringLiteral("Mirror"), QStringLiteral("mirror"));
    waveformStyle->addItem(QStringLiteral("Line"), QStringLiteral("line"));
    waveformStyle->addItem(QStringLiteral("Bars"), QStringLiteral("bars"));
    waveformStyle->setCurrentIndex(std::max(waveformStyle->findData(config_->appearance.waveformStyle), 0));
    barForm->addRow(QStringLiteral("Waveform style:"), waveformStyle);
    seekBarPulse = new QCheckBox(QStringLiteral("Pulse with the music (files too, not only radio)"), bar);
    seekBarPulse->setObjectName(QStringLiteral("seekBarPulse"));
    seekBarPulse->setChecked(config_->appearance.seekBarPulse);
    barForm->addRow(seekBarPulse);
    connect(seekBar, &QComboBox::activated, this, [this] { storeSeekBar(); });
    connect(waveformStyle, &QComboBox::activated, this, [this] { storeSeekBar(); });
    connect(seekBarPulse, &QCheckBox::toggled, this, [this] { storeSeekBar(); });
    const bool wave = config_->appearance.seekBar == u"waveform";
    waveformStyle->setEnabled(wave);
    seekBarPulse->setEnabled(wave);

    auto* frame = new QGroupBox(QStringLiteral("Window"), page);
    auto* frameLayout = new QVBoxLayout(frame);
    customTitleBar = new QCheckBox(QStringLiteral("Use the AudioWave title bar (no window frame from the desktop)"), frame);
    customTitleBar->setObjectName(QStringLiteral("customTitleBar"));
    customTitleBar->setToolTip(QStringLiteral("Off: the desktop draws the window frame and the menus are in a menu bar"));
    customTitleBar->setChecked(config_->window.customTitleBar);
    frameLayout->addWidget(customTitleBar);
    auto* styleRow = new QHBoxLayout;
    styleRow->setContentsMargins(24, 0, 0, 0);
    auto* styleLabel = new QLabel(QStringLiteral("Title bar style:"), frame);
    titleBarStyle = new QComboBox(frame);
    titleBarStyle->setObjectName(QStringLiteral("titleBarStyle"));
    titleBarStyle->addItem(QStringLiteral("Classic — like a Linux window manager"), QStringLiteral("classic"));
    titleBarStyle->addItem(QStringLiteral("Modern — menus beside the title"), QStringLiteral("modern"));
    titleBarStyle->setToolTip(QStringLiteral("Classic: the title in the theme colors and the buttons on the right, like labwc or "
                                             "Openbox; the menus are in ☰. Modern: one row with the menus, as in the Python version."));
    titleBarStyle->setCurrentIndex(std::max(titleBarStyle->findData(config_->window.titleBarStyle), 0));
    styleRow->addWidget(styleLabel);
    styleRow->addWidget(titleBarStyle, 1);
    frameLayout->addLayout(styleRow);
    showMenuBar = new QCheckBox(QStringLiteral("Always show the menu bar (otherwise: ☰, a click on the icon, a right click on "
                                               "the title bar or Alt)"),
                                frame);
    showMenuBar->setObjectName(QStringLiteral("showMenuBar"));
    showMenuBar->setChecked(config_->window.showMenuBar);
    auto* menuBarRow = new QHBoxLayout;
    menuBarRow->setContentsMargins(24, 0, 0, 0);
    menuBarRow->addWidget(showMenuBar, 1);
    frameLayout->addLayout(menuBarRow);
    menuButton = new QCheckBox(QStringLiteral("Show the ☰ menu button (without it, a click on the app icon opens the menu)"), frame);
    menuButton->setObjectName(QStringLiteral("menuButton"));
    menuButton->setChecked(config_->window.menuButton);
    auto* menuButtonRow = new QHBoxLayout;
    menuButtonRow->setContentsMargins(24, 0, 0, 0);
    menuButtonRow->addWidget(menuButton, 1);
    frameLayout->addLayout(menuButtonRow);
    connect(menuButton, &QCheckBox::toggled, this, [this](bool on) {
        config_->window.menuButton = on;
        window_->applyTitleBar();
    });
    connect(showMenuBar, &QCheckBox::toggled, this, [this](bool on) { window_->actMenuBar->setChecked(on); });
    connect(window_->actMenuBar, &QAction::toggled, showMenuBar, [this](bool on) {
        const QSignalBlocker block(showMenuBar);
        showMenuBar->setChecked(on);
    });
    const auto syncStyle = [this, styleLabel] {
        titleBarStyle->setEnabled(customTitleBar->isChecked());
        styleLabel->setEnabled(customTitleBar->isChecked());
        const bool classic = customTitleBar->isChecked() && titleBarStyle->currentData().toString() == u"classic";
        showMenuBar->setEnabled(classic);
        menuButton->setEnabled(classic);
    };
    syncStyle();
    connect(customTitleBar, &QCheckBox::toggled, this, [this, syncStyle](bool on) {
        config_->window.customTitleBar = on;
        window_->applyTitleBar();
        syncStyle();
    });
    connect(titleBarStyle, &QComboBox::activated, this, [this, syncStyle] {
        config_->window.titleBarStyle = titleBarStyle->currentData().toString();
        window_->applyTitleBar();
        syncStyle();
    });

    // Tema za labwc/Openbox: naslovne trake svih prozora u bojama AudioWave teme.
    auto* wm = new QGroupBox(QStringLiteral("Window manager theme (labwc, Openbox)"), page);
    auto* wmLayout = new QVBoxLayout(wm);
    auto* wmText = new QLabel(QStringLiteral("A labwc/Openbox theme named “AudioWave” in the current colors, so the title bars "
                                             "of all windows match the player. Turn it on once in ~/.config/labwc/rc.xml:"),
                              wm);
    wmText->setWordWrap(true);
    wmText->setTextFormat(Qt::PlainText);   // „<labwc_config>“ nije HTML
    wmLayout->addWidget(wmText);
    auto* snippet = new QLabel(wm);
    snippet->setObjectName(QStringLiteral("wmThemeSnippet"));
    snippet->setTextFormat(Qt::PlainText);
    snippet->setText(wmtheme::labwcSnippet());
    snippet->setTextInteractionFlags(Qt::TextSelectableByMouse);
    QFont mono = snippet->font();
    mono.setStyleHint(QFont::Monospace);
    mono.setFamilies(mono.families() << QStringLiteral("monospace"));
    snippet->setFont(mono);
    auto* copySnippet = new QPushButton(QStringLiteral("Copy"), wm);
    copySnippet->setObjectName(QStringLiteral("wmThemeCopy"));
    connect(copySnippet, &QPushButton::clicked, this, [] { QGuiApplication::clipboard()->setText(wmtheme::labwcSnippet()); });
    auto* snippetRow = new QHBoxLayout;
    snippetRow->addWidget(snippet, 1);
    snippetRow->addWidget(copySnippet, 0, Qt::AlignBottom);
    wmLayout->addLayout(snippetRow);
    wmThemeSync = new QCheckBox(QStringLiteral("Update it whenever the AudioWave theme changes"), wm);
    wmThemeSync->setObjectName(QStringLiteral("wmThemeSync"));
    wmThemeSync->setToolTip(QStringLiteral("labwc reloads it by itself; Openbox after “openbox --reconfigure”"));
    wmThemeSync->setChecked(config_->window.wmThemeSync);
    wmThemeWrite = new QPushButton(QStringLiteral("Write Theme Now"), wm);
    wmThemeWrite->setObjectName(QStringLiteral("wmThemeWrite"));
    auto* wmRow = new QHBoxLayout;
    wmRow->addWidget(wmThemeSync, 1);
    wmRow->addWidget(wmThemeWrite);
    wmLayout->addLayout(wmRow);
    wmThemeStatus = new QLabel(wm);
    wmThemeStatus->setObjectName(QStringLiteral("wmThemeStatus"));
    wmThemeStatus->setWordWrap(true);
    wmThemeStatus->setForegroundRole(QPalette::PlaceholderText);
    wmLayout->addWidget(wmThemeStatus);
    const auto writeWm = [this] {
        QString error;
        const QString path = window_->writeWmTheme(&error);
        if (path.isEmpty()) {
            wmThemeStatus->setText(QStringLiteral("Not written: %1").arg(error));
            return;
        }
        const bool reloaded = wmtheme::reloadLabwc();
        wmThemeStatus->setText(reloaded ? QStringLiteral("Written to %1 and labwc reloaded.").arg(path)
                                        : QStringLiteral("Written to %1.").arg(path));
    };
    connect(wmThemeWrite, &QPushButton::clicked, this, writeWm);
    connect(wmThemeSync, &QCheckBox::toggled, this, [this, writeWm](bool on) {
        config_->window.wmThemeSync = on;
        if (on) writeWm();
    });
    if (themes_ == nullptr) wm->setEnabled(false);

    layout->addWidget(box);
    layout->addWidget(text);
    layout->addWidget(bar);
    layout->addWidget(frame);
    layout->addWidget(wm);
    layout->addStretch(1);
    // Stranica je viša od prozora na manjim ekranima: pomera se, umesto da razvlači dijalog.
    auto* scroll = new QScrollArea(this);
    scroll->setObjectName(QStringLiteral("appearanceScroll"));
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->viewport()->setAutoFillBackground(false);
    page->setAutoFillBackground(false);
    scroll->setWidget(page);
    return scroll;
}

void PreferencesDialog::storeSeekBar() {
    AppearanceSettings& a = config_->appearance;
    a.seekBar = seekBar->currentData().toString();
    a.waveformStyle = waveformStyle->currentData().toString();
    a.seekBarPulse = seekBarPulse->isChecked();
    const bool wave = a.seekBar == u"waveform";
    waveformStyle->setEnabled(wave);
    seekBarPulse->setEnabled(wave);
    window_->applySeekBarSettings();
}

void PreferencesDialog::syncTheme(const ThemePtr& current) {
    if (themes_ == nullptr || themes_->previewing() || !current) return;
    int index = theme->findData(current->id);
    if (index < 0) {   // nova korisnička tema
        theme->addItem(current->name + QStringLiteral("  (yours)"), current->id);
        index = theme->count() - 1;
    }
    theme->setCurrentIndex(index);
}

// ---- Plugins -----------------------------------------------------------------------------------

QWidget* PreferencesDialog::plugins() {
    auto [page, layout] = makePage(
        this, QStringLiteral("Plugins"),
        QStringLiteral("Plugins add features such as Radio Finder, Lyrics, Sleep Timer, desktop media controls and "
                       "gamepad control. Turn them on or off, change their settings or add your own in the Plugin "
                       "Manager."));
    pluginManager = new QPushButton(QStringLiteral("Plugin Manager…"), page);
    connect(pluginManager, &QPushButton::clicked, this, [this] { window_->showPluginManager(); });
    auto* row = new QHBoxLayout;
    row->addWidget(pluginManager);
    row->addStretch(1);
    layout->addLayout(row);
    pluginSummary = new QLabel(page);
    pluginSummary->setWordWrap(true);
    layout->addWidget(pluginSummary);
    layout->addStretch(1);
    syncPlugins();
    return page;
}

void PreferencesDialog::syncPlugins() {
    PluginManager* manager = window_->plugins();
    pluginManager->setEnabled(manager != nullptr);
    if (manager == nullptr) {
        pluginSummary->clear();
        return;
    }
    if (!pluginsWatched_) {
        pluginsWatched_ = true;
        connect(manager, &PluginManager::changed, this, &PreferencesDialog::syncPlugins);
    }
    QStringList active;
    for (const PluginRecord* record : manager->records()) {
        if (record->active() && record->manifest) active.append(record->manifest->name);
    }
    std::sort(active.begin(), active.end(), [](const QString& a, const QString& b) {
        return QString::compare(a, b, Qt::CaseInsensitive) < 0;
    });
    pluginSummary->setText(QStringLiteral("Active: ") + (active.isEmpty() ? QStringLiteral("none") : active.join(QStringLiteral(", "))));
}

QAction* PreferencesDialog::themeCreatorAction() const {
    if (window_->pluginsMenu == nullptr) return nullptr;
    for (QAction* action : window_->pluginsMenu->actions()) {
        if (action->text() == u"Theme Creator…") return action;
    }
    return nullptr;
}

void PreferencesDialog::openThemeCreator() {
    if (QAction* action = themeCreatorAction()) {
        action->trigger();
    } else {
        showPage(QStringLiteral("plugins"));
    }
}

void PreferencesDialog::showEvent(QShowEvent* event) {
    QDialog::showEvent(event);
    syncTray();
    syncPlugins();
    if (themes_ != nullptr) theme->setCurrentIndex(std::max(theme->findData(config_->appearance.theme), 0));
}

}  // namespace aw
