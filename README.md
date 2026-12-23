# AudioWave

**0.8.0 · Testing on main** — Open Audio Studio with **Ctrl+Shift+A**. All 24 configured Linux test groups passed. The separate Catch2 suite, physical DAC output and Windows playback still need verification. See the [test checklist and roadmap](TODO.md) (Serbian).

**A modular desktop audio player inspired by Winamp and AIMP**, for Linux (X11 and Wayland) and Windows 10/11:
tabbed playlists, an album library, internet radio with more than 50,000 stations, an equalizer, gapless playback
and crossfade, song lyrics, themes and plugins.

The whole program is C++20 and Qt6 (Qt Widgets): its own audio engine (miniaudio for output, FFmpeg for decoding),
TagLib for tags, SQLite for the cache, and QtDBus for the tray icon, MPRIS and notifications.

[Srpski](README.sr.md) · [For developers](docs/DEVELOPMENT.sr.md) (Serbian) · License: [MIT](LICENSE)

> Up to version 0.4.1 the program was called **AudioWave Next** (package and command `audiowave-next`). The
> `audiowave` package replaces it, and your settings, playlists, library and plugins stay where they were (in the
> `audiowave-next` folders, see [Where your data lives](#where-your-data-lives-xdg)). The old Python version
> (0.3.x) is in the repository history.

![AudioWave — Midnight theme, Radio Finder and a station playing](docs/screenshots/main-midnight.png)

## Features

**Audio Studio (0.8.0)**

Open **View → Audio Studio** with **Ctrl+Shift+A**. Choose spectrum, VU meters, waveform or stereo phase. The 10-band parametric EQ is independent of the graphic EQ. Save frequency, gain, Q and preamp settings as profiles.

Output settings apply after restart. Exclusive PCM16 uses ALSA hardware (for example `hw:0,0`) or WASAPI. Use stereo 16-bit PCM or FLAC matching the device rate. DSP is bypassed. Unchanged samples require unmuted 100% volume. Check amplifier gain first. Hardware processing is outside the player’s control.

**Radio and online services (0.7.0)**
- Play a station, choose Playback → Internet Radio → Record radio and select a folder. Stop with REC on the status bar. Stopping playback or switching stations also ends recording.
- Recordings are 16-bit stereo PCM WAV at the output device rate (about 690 MB per hour at 48 kHz), before EQ, volume and mute. Files roll over at approximately 2 GB. Existing recordings are never overwritten.
- Split recording by song (ICY) starts a file on each title change. Timing depends on the station. Without titles, recording continues in the same file.
- Playback → Internet Radio → Radio history lets you search or clear the latest 1,000 station names, timestamps and titles in local `radio-history.json`.
- Radio Finder → ⋯ imports and exports AudioWave favorites JSON. Existing station IDs and URLs are skipped.
- Playback → Music Services enables optional integrations for this session. For [Last.fm](https://www.last.fm/api/account/create), enter your application API key and shared secret, authorize in the browser, then choose Finish sign-in. For [ListenBrainz](https://listenbrainz.org/settings/), enter your user token and check Submit listens. Disconnect services clears the credentials. AudioWave does not save them to disk.
- Submissions contain artist, song, album when available and start time. Tracks over 30 seconds are submitted after half the duration or four minutes, whichever comes first. Radio requires four minutes with the same “Artist - Title” metadata. Failed submissions are not queued.
- Optional artwork lookup sends artist and title to MusicBrainz and requests release art from Cover Art Archive. The player shows the image without modifying audio files.

**Collection tools (0.6.0)**
- Select local playlist files and press Alt+T, or right-click an album or track in the library and choose Edit Tags. Saving edits the audio files. Only checked fields change across the listed files. An empty checked field removes its value.
- Choose cover embeds a front image (JPEG or PNG up to 16 MiB and 32 megapixels, TagLib 2). Format support varies. MP3 and FLAC have been tested.
- For a single file, Search MusicBrainz sends the title and artist to [MusicBrainz](https://musicbrainz.org/) on request. Choose a release, review the proposed fields and click Save.
- Each file is staged separately. AudioWave keeps a full original in the hidden `.audiowave-backups` folder beside the track and verifies it before replacement. Allow space for full copies. Restore backup works when the name and contents match an earlier edit. Cancelling a batch keeps completed edits. Backups are retained until manually removed.
- Edit → Find Duplicate Files compares library and active playlist files by size and SHA-256. Different tags or encodings count as different files. Double-click to open the folder. No files are deleted.
- The library watches music folders and subfolders. An additional scan every five minutes covers in-place edits and missed events.

**Listening and ratings (0.5.1)**
- View → Home (Alt+Home) shows up to 24 recent albums and stations with artwork. Double-click to play a library album, station or individual track outside the library.
- Use the heart on the player bar to toggle the current favorite. Right-click a playlist entry to favorite or rate it. Choose Unrated to remove a rating.
- In column mode, right-click the header to enable Rating, Plays and Last played. Click a star to set the rating.
- View → Listening History (Ctrl+H) searches the last 1,000 playback starts. Remove deletes one play. Counts and dates reflect the remaining history.
- Smart Playlists includes 4–5 star tracks, the 50 most played items and recent stations. Choose + New to combine title, artist or album text, minimum stars, play count, source and favorite status. All conditions must match. Rules cover history, rated items and favorites. Edit and Delete manage saved rules.
- Data stays in `listening.json` beside `library.db`, including paths and full station URLs. Clear history resets the log and play counts while preserving ratings and favorites.

**Playback**
- Every format FFmpeg knows: MP3, FLAC, Ogg Vorbis, Opus, AAC/M4A, ALAC, WAV, APE, WavPack, WMA… and HTTP streams.
- **Gapless:** the next song is prepared in advance, so there is no pause between songs.
- **Crossfade** (Preferences → Sound): songs blend into each other (0.5–12 s, equal-power curves, so the volume
  does not dip in the middle). Consecutive songs from the same album stay gapless by default (live albums,
  mixes). Optionally a short fade when you change the song yourself, instead of a hard cut.
- **ReplayGain** (Preferences → Sound): every song equally loud, from the ReplayGain values in the files
  (REPLAYGAIN_* tags, Opus R128). Modes: track, album or automatic (album while you listen in order, track in
  shuffle), preamp, a level for files without values, and clipping protection. Track Info shows how much a song
  was turned down or up.
- **ExtraStereo** (next to the equalizer): stereo width from mono (0 %) to 300 %, as in Winamp.
- **Seeking:** click anywhere on the progress bar, with a time preview while dragging.
- **Mini Player** (View → Mini Player, Ctrl+M): a small capsule-shaped window with the cover, a title that scrolls
  when it is too long, the song's waveform as the progress bar, and three buttons that appear on hover. Drag to
  move it, scroll to change the volume, double-click (or Esc) to return to the big window, right-click to choose
  the waveform style and "always on top". If it was open when you quit, it opens again next time. On Wayland the
  compositor decides which window stays on top; for labwc there is a rule [below](#mini-player-on-labwc).
- **Waveform on the progress bar** (Preferences → Appearance → Seek bar, off by default): as in AIMP, the progress
  bar shows the quiet and loud parts of the whole song, with the played part in the theme color. Three styles
  (mirror, line, bars). Internet radio gets a "pulse" that moves with the music instead, and files can pulse
  around the playing position too.
- **Equalizer** (View → Equalizer, Ctrl+E): 10 bands (31 Hz – 16 kHz) and preamp, 14 built-in presets and your
  own, a response curve and "Prevent clipping" (the preamp lowers itself so loud parts do not clip). It runs in
  the C++ engine: a change is heard within ~10 ms, without clicks.
- **Also:** Stop After Current (Shift+V), output device selection, and volume with smooth transitions (no clicks).
- **Internet radio:** the song title from the station (ICY/Shoutcast/Icecast and Ogg), the station name, and
  automatic reconnection when the stream drops.

**Playlists**
- **Tabs:** several playlists in tabs, with reordering, in-place renaming and a context menu.
- **Undo/Redo** per playlist (Ctrl+Z, Ctrl+Shift+Z/Ctrl+Y). A whole imported folder is one step.
- **Drag and drop** to the exact place, within a list, between tabs and from the file manager.
- **Formats:** M3U8, M3U (also old cp1250 files), PLS and the internal `.awpl`.
- **The session** remembers all tabs, unsaved changes, the song that was playing, Shuffle and Repeat.
- **Columns:** Artist, Title, Duration by default. Resize by dragging the edge (double-click the edge to fit the
  contents), reorder by dragging the header, and choose them by right-clicking the header or in
  Preferences → Playlist. Also available: #, Album, Album Artist, Genre, Year, Track, Format, File Name and Folder.
  The layout applies to all playlists and is remembered.
- **Track Info** (Alt+Enter or right-click → Track Info…): tags, file, format, cover; for the playing song also
  what the engine actually decodes.

**Play queue**
- The music does not depend on the tab you are looking at.
- Play Next / Add to Queue and the Up Next panel.
- Shuffle that does not repeat songs, and Repeat (Off → Playlist → Track).

**Library and search**
- **Tags** are read in the background, with an SQLite cache.
- **Album covers:** embedded in the file or from the folder.
- **Library** (View → Library, Ctrl+B): your music folders (Preferences → Library) arranged into albums (a grid of
  covers), artists and genres. Clicking an album opens its page with the songs, the round "play" button on the
  cover plays it right away, and double-clicking a song plays the album from there. Right-click: Play, Play Next,
  Add to Playlist, New Playlist, Show in Folder; albums and songs can be dragged into a playlist. The filter
  searches album, artist, genre, year and song titles ("djordje" finds "Đorđe"), and albums can be sorted by
  artist, title, year or when they were added. At startup only new and changed files are read, in the background.
- **Search as you type** (Ctrl+F), ignoring case and diacritics: "djordje" finds "Đorđe". Fields work too
  (`artist:queen year:1975`), and the "Library" scope searches every file that has been read.

**Preferences** (Edit → Preferences, Ctrl+,)
- **Pages:** General (tray icon), Playback (output device, volume and seek steps), Playlist (columns, following
  the playing song), Equalizer, Appearance (theme, list font size) and Plugins.
- **No OK/Cancel:** every change applies immediately, and the menus and this page always stay in sync.

**Look**
- **10 themes:** Midnight, Arctic Light, Graphite, AMOLED Black, Everforest, Catppuccin Mocha, Nord, Dracula,
  Solarized Light and Ayu Mirage.
- **Switch without restarting**; a test checks the text contrast of every theme.
- **Your own themes** are JSON files that can inherit a built-in one, and the **Theme Creator** makes them without
  writing JSON: changes show live in the whole window, and a readability check reports (and can fix) text that is
  hard to read.

**Plugins** (Plugins → Plugin Manager)
- **Live:** turn plugins on and off without restarting. You can write plugins using the public API.
  Native plugins run inside the player and can crash it.
- **Internet Radio Finder** (Ctrl+Shift+R): search more than 50,000 stations from the
  [Radio Browser](https://www.radio-browser.info) directory by name, country, genre and format, with favorites,
  sorting by clicking a column header, and Station Info (right-click): the directory's data and what the station
  actually sends. Drag stations into a playlist or onto its tab, with the station name.
- **Lyrics** (Ctrl+Shift+L): song lyrics in a panel. Synced lyrics follow the music line by line, and clicking a
  line seeks there. Sources: an `.lrc`/`.txt` next to the song, then the free [LRCLIB](https://lrclib.net)
  database; works for internet radio too. Found lyrics can be saved as an `.lrc` next to the song.
- **Theme Creator** (Plugins → Theme Creator…): the theme editor, see above.
- **Gamepad Control:** control the player with an Xbox (or any) controller — move through the playlist, play,
  pause, skip, seek, change the volume. The button layout can be changed in the settings; no extra libraries.
- **Desktop Media Controls (MPRIS):** media keys work even when the window is not focused. KDE/GNOME widgets, the
  lock screen, `playerctl` and Bluetooth headphones see the song and the buttons.
- **Sleep Timer:** fades the music out and stops it after the chosen time.
- **Mini Player:** the small capsule window with the cover, waveform and buttons (Ctrl+M).
- **Desktop Notifications:** a notification for each new song, also from the radio.

**Desktop**
- **Tray icon:** left click shows/hides the window, middle click is play/pause, the mouse wheel changes the volume
  (up is louder), and the menu has the playing song and the basic commands. Optional "Close to Tray" (View menu):
  closing the window only hides it.
- **Single instance:** "Open with AudioWave" adds songs to the player that is already running.
- **Commands:** `audiowave --next`, `--play-pause`… The same commands are in the panel icon's and the launcher's
  menu.
- **XDG paths**, atomic saving and versioned settings.

![Arctic Light theme](docs/screenshots/main-arctic-light.png)

![Lyrics panel with synced lyrics](docs/screenshots/lyrics.png)

![Theme Creator with the readability check](docs/screenshots/theme-creator.png)

![Equalizer](docs/screenshots/equalizer.png)

![Waveform on the progress bar (Midnight theme, "mirror" style)](docs/screenshots/seekbar-waveform.png)

![Internet radio pulsing with the music (Dracula theme)](docs/screenshots/seekbar-radio.png)

![Mini Player (Midnight theme, mouse over the window)](docs/screenshots/mini-player.png)

![Library: albums (Midnight theme)](docs/screenshots/library-albums.png)

![Library: album page (Arctic Light theme)](docs/screenshots/library-album.png)

![Preferences → Playlist](docs/screenshots/preferences.png)

---

## Installing on Arch Linux / CachyOS

### AUR (recommended)

```bash
yay -S audiowave        # latest release
yay -S audiowave-git    # latest main
```

(`paru` works the same way.) The PKGBUILDs are in [`packaging/aur/`](packaging/aur/).

### Package from the source code

```bash
cd AudioWave/packaging/arch
./make-source.sh     # makes a source archive from the project
makepkg -si          # builds, runs all tests and installs the package
```

The package installs `audiowave` (and `audiowave-cli`, a terminal player) in `/usr/bin`, the icon, the `.desktop`
file (application menu, "Open with" for audio files and playlists), the header for writing plugins
(`/usr/include/audiowave/audiowave/plugin_api.h`), the license, the README and an example plugin. Without tests:
`makepkg -si --nocheck`. To remove it: `sudo pacman -R audiowave`. Your settings, session and favorite stations
stay in your home folder.

### From source, for development

```bash
sudo pacman -S --needed base-devel cmake ninja pkgconf ffmpeg taglib sqlite qt6-base qt6-svg \
    catch2 dbus glib2            # the last three only for the tests

cd AudioWave
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DAUDIOWAVE_BUILD_TESTS=ON
cmake --build build
./build/cpp/gui/audiowave          # run without installing
ctest --test-dir build --output-on-failure
sudo cmake --install build --prefix /usr   # or, better, the package (above)
```

| Package | Used for |
|---|---|
| `qt6-base` | Qt Core/Gui/Widgets/Network/DBus (GUI, network, tray, MPRIS, notifications) |
| `qt6-svg` | SVG icons |
| `ffmpeg` | decoding every format and HTTP streams, covers from files |
| `taglib` | reading tags and durations (TagLib 1.12+ and 2.x) |
| `sqlite` | the metadata cache and library search |
| `catch2` | engine tests (optional; skipped without it) |
| `dbus`, `glib2` | D-Bus tests: a temporary `dbus-daemon` and the `gdbus` client (optional) |

miniaudio is a single header in `cpp/third_party/` (public domain / MIT-0). It has one change, marked
"AudioWave patch": on Windows `CoUninitialize()` runs only after a successful `CoInitializeEx()` (otherwise
opening the WASAPI output crashed, because it shut down Qt's COM). The audio system (PipeWire/PulseAudio, ALSA,
JACK) is chosen automatically at startup. After changing the code, `cmake --build build` recompiles only the
changed files.

## Windows

The Windows version is built in [MSYS2](https://www.msys2.org) (the UCRT64 environment, GCC) from the same code.
A step-by-step guide (in Serbian): [`packaging/windows/UPUTSTVO.md`](packaging/windows/UPUTSTVO.md).

1. Install MSYS2 (default folder `C:\msys64`).
2. Unpack the source code, e.g. into `C:\src\audiowave` (a path without spaces is safest).
3. From the Start menu open **MSYS2 UCRT64** (not "MSYS2 MSYS") and run:

   ```bash
   cd /c/src/audiowave-0.8.0
   bash packaging/windows/build-msys2.sh
   ```

The script installs the dependencies (pacman), builds, runs the tests and makes a portable version
`dist/AudioWave-<version>-windows-x64/` (a folder and a `.zip`; `audiowave.exe` runs without MSYS2). If
[Inno Setup 6](https://jrsoftware.org/isdl.php) is installed, it also makes an installer
`dist/AudioWave-<version>-setup.exe` (no administrator rights needed, a Start menu shortcut, optionally "Open
with" for audio files). The full output also goes to `build-windows.log`. Options: `--no-tests`, `--no-deps`.
`.github/workflows/windows.yml` does the same on GitHub.

On Windows:

- sound goes through WASAPI (miniaudio), and the tray icon is Qt's (`QSystemTrayIcon`); the mouse wheel over it
  changes the volume (Windows does not send wheel events to tray icons, so a global mouse hook in its own thread
  catches them);
- settings are in `%APPDATA%\audiowave-next\`, and data, cache and logs in
  `%LOCALAPPDATA%\audiowave-next\{data,cache,state}\`; the `AUDIOWAVE_HOME` variable (e.g. for a portable copy on
  a USB stick) replaces both;
- your own plugins are `.dll` files (manifest: `"entry": "my-plugin.dll"`), built with the same MSYS2 compiler and
  Qt;
- not there yet: MPRIS (the Windows equivalent is SMTC), notifications, global media keys, Gamepad Control
  (XInput) and `audiowave-cli`.

## Mini Player on labwc

On Wayland a program cannot keep itself above other windows or choose where it opens. For labwc, add this to
`~/.config/labwc/rc.xml` (inside `<labwc_config>`), then run `labwc --reconfigure`:

```xml
<windowRules>
  <windowRule title="AudioWave Mini" serverDecoration="no" skipTaskbar="yes" skipWindowSwitcher="yes">
    <action name="ToggleAlwaysOnTop"/>
  </windowRule>
</windowRules>
```

The same rule, with a Copy button, is in Plugin Manager → Mini Player → Settings. On X11 "Always on Top" works
without it.

## Command line

```bash
audiowave
audiowave ~/Music/album/*.flac     # adds and plays (in the running player, if there is one)
audiowave http://example.stream:8000/live
audiowave --play-pause             # also --play, --pause, --stop, --next, --previous, --show
audiowave --new-instance           # a separate player even when one is already running
audiowave --backend null           # silent output, for testing without a sound card
audiowave --log-level DEBUG
```

`AUDIOWAVE_FFMPEG_LOG=1` prints FFmpeg messages to stderr, to diagnose problem files.

## Keyboard shortcuts

The complete, always up-to-date list (plugin shortcuts included) is in **Help → Keyboard Shortcuts (F1)**.

| Shortcut | Action |
|---|---|
| Ctrl+T / Ctrl+W / F2 | new / close / rename playlist |
| Ctrl+O / Ctrl+Shift+O / Ctrl+U | add files / folder with subfolders / URL |
| Ctrl+L / Ctrl+S / Ctrl+Shift+S | open / save / save playlist as |
| Ctrl+Z / Ctrl+Shift+Z (Ctrl+Y) | undo / redo |
| Delete, Alt+↑ / Alt+↓, Ctrl+A | remove, move, select all |
| Ctrl+F | search (Esc clears, Enter picks the first result, ↓ back to the list) |
| Enter / double-click | play the song |
| Space / V / Shift+V | play-pause / stop / stop after current |
| Z / B | previous / next |
| Q / Shift+Q | add to queue / play next |
| S / R | shuffle / repeat |
| ← / → | seek 5 s |
| Ctrl+↑ / Ctrl+↓ / M | volume ±5 % / mute |
| Ctrl+Shift+U / Ctrl+Shift+R / Ctrl+Shift+L | Up Next panel / Radio Finder / Lyrics |
| Alt+Enter | Track Info |
| Ctrl+E / Ctrl+, | equalizer / Preferences |
| Ctrl+B / Ctrl+M | Library / Mini Player |
| Ctrl+J | show the playing song |
| F1 / Ctrl+Q | shortcuts / quit |

Media keys work even when the window is not focused (through MPRIS), on KDE, GNOME and anywhere `playerctl` works.

### Gamepad (Gamepad Control plugin)

| Button (Xbox) | Default action |
|---|---|
| A / B / X / Y | play the song under the cursor / play-pause / stop / go to the playing song |
| D-pad or left stick ↑ ↓ | move through the playlist (repeats while held) |
| D-pad ← → | seek 5 s |
| LB / RB | previous / next song |
| LT / RT | quieter / louder (repeats while held) |
| View / Menu | mute / next playlist |
| left / right stick click | shuffle / repeat |

By default the controller only works while the AudioWave window is focused, so playing a game does not change the
music (this can be changed in the plugin's settings). The controller is read directly from `/dev/input/event*`
(wired, Bluetooth, xpad/xpadneo/xone, DualSense…) and can be plugged in and out at any time. On most distributions
you have access to the controller automatically; if the Plugin Manager says there is no permission, add yourself
to the `input` group and log in again.

## Where your data lives (XDG)

The folders keep the name `audiowave-next` from before the rename, so nothing had to move.

| What | Path |
|---|---|
| Settings | `~/.config/audiowave-next/config.json` (versioned, written atomically) |
| Logs | `~/.local/state/audiowave-next/logs/audiowave.log` (rotated; also has the tracebacks of unexpected errors) |
| Session (open playlists) | `~/.local/share/audiowave-next/session/` |
| Your plugins | `~/.local/share/audiowave-next/plugins/<id>/` |
| Plugin data | `~/.local/share/audiowave-next/plugin-data/<id>/` (e.g. favorite stations: `radio-finder/favorites.json`, lyrics cache: `lyrics/cache/`) |
| Plugin settings | `~/.config/audiowave-next/plugins/<id>.json` |
| Metadata cache | `~/.local/share/audiowave-next/library.db` (safe to delete; it is rebuilt) |
| Your themes | `~/.local/share/audiowave-next/themes/*.json` |
| Icons in theme colors | `~/.cache/audiowave-next/theme-assets/` (made automatically) |
| Single-instance socket | `$XDG_RUNTIME_DIR/audiowave.sock` |

The session stores each playlist in a separate `.awpl` file. Your M3U8 file changes only when you save it.
The • mark in the status bar indicates unsaved changes across restarts.

**Automatic recovery.** If the index is missing or corrupt, AudioWave opens readable session
playlists in filename order and marks them as modified. The original tab order, current track
and links to external playlists cannot be inferred. Save recovered lists under new names.
A valid empty session stays empty. An unsupported index version skips automatic recovery.

Before replacing a damaged, unsupported or partially loaded index, AudioWave copies it to
`session-recovery-<uuid>.json`. If copying fails, session saving stops to protect the original.
For manual recovery, close the player, copy the session folder elsewhere and open the desired
`.awpl` files from the copy.

A damaged `config.json` is renamed to `config.json.broken-<time>`, and the app starts with default values.

## Known limitations

- **Plugins** are not isolated from the app (same process, same permissions). A plugin that blocks the main
  thread or crashes (e.g. uses freed memory) takes the player down with it. A plugin must be built for the same
  major Qt version (6) and with the same compiler/standard library (GCC or Clang with libstdc++); after a major Qt
  update it is worth rebuilding. Plugins are installed by copying their folder. Python plugins from version 1.x
  do not work.
- **Lyrics** was tested against a fake LRCLIB server with the same JSON format (the real lrclib.net was not
  reachable from the development environment). Lyrics for radio depend on the station sending "Artist - Title".
- **The tray icon** was tested against a fake panel on a real D-Bus bus (the same calls as Plasma), but not on a
  real KDE/GNOME panel. If the icon behaves strangely, `AUDIOWAVE_TRAY=qt audiowave` switches back to Qt's icon
  (without the mouse wheel).
- **Gamepad** was tested with a simulated device that sends the same binary events as the kernel, not with a
  real controller. Steam (Steam Input) can take the controller for itself; then the player does not see it while
  Steam is running.
- **Testing on a real desktop.** MPRIS and notifications were tested on a real D-Bus session, but not on real
  KDE/GNOME. Radio Finder was tested against a fake Radio Browser server with the same format; the real
  api.radio-browser.info was not reachable from the development environment.
- **MPRIS** does not expose the track list (`TrackList`) or the playback rate. The cover is only sent as an image
  from the album folder, not the one embedded in the file.
- **The Up Next queue** and the tab filter are not remembered between runs.
- **The queue mark** (e.g. "7 [1]") is shown in the # column, which is off by default since 1.2.0; the queue is
  always visible in the Up Next panel (Ctrl+Shift+U).
- **Equalizer, ReplayGain, crossfade and ExtraStereo** were checked by measuring the signal and output levels
  (C++ tests), not by listening on real speakers.
- **ReplayGain** only reads the values in the files; the player does not compute loudness itself (use rsgain,
  loudgain or foobar2000 for that). Crossfade does not work for internet radio, or for songs of unknown length
  (then the transition is gapless).
- **The waveform** is only made for local files; the first play of a long file briefly uses one CPU core (in the
  background, at low priority).
- **Library** does not watch folders live: new songs appear after "Rescan" or at the next start. The cover is the
  embedded image or the image in the album folder; covers are not downloaded from the internet. Searching a
  playlist with the "Library" scope still searches every file that has been read (also outside the music
  folders).
- **The play order** follows the playlist, not the filter.
- **Themes** are applied on top of the Fusion style. The system theme (KDE/GTK) and automatic light/dark switching
  are not supported.
- **Radio:** HLS stations (`.m3u8` streams) do not show the song title. Reconnecting only applies to stations
  without a known duration.
- **Output device:** unplugging the device while playing (a USB DAC) is not detected automatically.
- **Mono** files play about 3 dB quieter (FFmpeg downmix), and M3U/PLS store durations in whole seconds.
- **Sleep Timer** checks the time once per second.
- **Windows:** so far checked by compiling the whole code with the MinGW-w64 compiler and building the Linux
  variant without D-Bus; a first real build and run on Windows is still to be checked. Windows has no MPRIS/SMTC,
  notifications, media keys, gamepad or `audiowave-cli`.
- **Mini Player** on Wayland cannot choose its place on the screen or "always on top" by itself (the compositor
  does that; for labwc see the rule above). The shadow and rounded corners need a compositor with transparency;
  without one the corners stay dark.

Tests, architecture and writing your own plugins: [docs/DEVELOPMENT.sr.md](docs/DEVELOPMENT.sr.md) (Serbian).

## License

[MIT](LICENSE) © 2026 Alen. miniaudio (`cpp/third_party/`): public domain / MIT-0.
