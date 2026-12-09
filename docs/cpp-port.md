# Prelazak na čist C++ / Qt6

AudioWave je sa Python/PyQt6 prešao na čist C++20 i Qt6 (Qt Widgets). Prelazak je išao po
fazama; posle svake faze sve se gradilo i testiralo, a Python aplikacija je radila sve vreme dok
C++ verzija nije preuzela sve. Od verzije 2.0.0 (faza 4) Python kod je uklonjen.

| Faza | Šta | Stanje |
|---|---|---|
| 1 | Jezgro (`core/` i `app/` bez GUI-ja): plejliste, Undo/Redo, formati, red reprodukcije, gapless, sesija, podešavanja, biblioteka i keš, skeniranje, pretraga, jedna instanca, logovi; engine direktno, bez pybind11 | **gotovo** |
| 2 | Glavni prozor: plejlista (Model/View, Drag & Drop, filter), tabovi, player bar, omot, Up Next, teme | **gotovo** |
| 3 | Tray (StatusNotifierItem preko QtDBus-a), MPRIS, obaveštenja, Preferences, ekvilajzer, prečice | **gotovo** |
| 4 | Pluginovi (Lyrics, Radio Finder, Sleep Timer, Gamepad, Theme Creator, MPRIS, Notifications), PKGBUILD bez Pythona, uklanjanje Python koda | **gotovo** (2.0.0) |
| 5 | Zvuk i izgled posle prelaska: ReplayGain, crossfade, ExtraStereo, talas pesme i puls na progress baru | **gotovo** (2.1.0) |
| 6 | Mini mode (ugrađeni plugin) | **gotovo** (2.2.0) |
| 7 | Library (izvođači, albumi, žanrovi, omoti) | **gotovo** (2.3.0) |
| 8 | Windows (MSYS2 UCRT64, zip i instaler, GitHub Actions) | **radi** (0.4.0): gradi se i pokreće na Windowsu 11; deo testova još pada na Windowsu |

## Faza 8

Windows verzija (2.4.0). Isti kod, platformski delovi iza `#ifdef _WIN32` i CMake opcija.

- CMake: `AUDIOWAVE_WITH_DBUS` (podrazumevano samo na Linuxu/BSD-u; tada se grade SNI tray, MPRIS,
  obaveštenja i plugini `mpris`/`notifications`), `AUDIOWAVE_BUILD_CLI` (samo POSIX), gamepad samo
  na Linuxu (`AW_HAVE_GAMEPAD`), na Windowsu `NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE
  _USE_MATH_DEFINES`, program bez konzole sa ikonom i podacima o verziji
  (`packaging/windows/audiowave.rc.in`, `.ico`).
- `gui/platform/bus.h`: `BusConnection` (= `QDBusConnection` ili prazna zamena), pa prozor i testovi
  ne zavise od QtDBus-a.
- Jezgro: `util/file_stat.{h,cpp}` (veličina i vreme izmene u ns preko `GetFileAttributesExW` ili
  `stat`), skeniranje foldera preko `QDir` sa zaštitom od petlji, atomičan upis preko `QSaveFile`,
  putanje sa slovom diska i UNC u plejlistama, `file:///C:/…` URI, UTF-16 putanje za TagLib,
  named pipe za jednu instancu, `%APPDATA%`/`%LOCALAPPDATA%` (ili `AUDIOWAVE_HOME`).
- Pluginovi: `.dll` u manifestu; privremena kopija se briše posle izbacivanja (Windows ne da da se
  obriše učitan DLL), ostaci posle pada se brišu pri sledećem pregledu.
- Testovi: Linux-only testovi (D-Bus, evdev, POSIX soketi, dozvole, simbolički linkovi) se na
  Windowsu ne grade ili su iza `#ifndef _WIN32`; nove provere za `%APPDATA%` i `AUDIOWAVE_HOME`.
- Pakovanje: `packaging/windows/build-msys2.sh` (zavisnosti, gradnja, testovi, `windeployqt6`,
  DLL-ovi preko `ldd`, zip, Inno Setup), `audiowave.iss`, `.github/workflows/windows.yml`.
- Provereno u razvojnom okruženju: Linux build (GCC) i svi testovi, Linux build bez D-Bus-a
  (isti put kao Windows) i svi testovi, i provera sintakse celog koda (jezgro, GUI, pluginovi,
  testovi) MinGW-w64 kompajlerom za Windows. Linkovanje i pokretanje na Windowsu tek treba proveriti.

## Faza 7

Biblioteka (verzija 2.3.0).

- Jezgro: `library/library_catalog.{h,cpp}` (albumi, izvođači, žanrovi, kompilacije, diskovi u
  podfolderima, filter bez dijakritika, ređanje), `library/library_service.{h,cpp}` (muzički folderi,
  postepeno skeniranje u pozadini, brisanje nestalih fajlova, katalog), `LibraryDatabase::rowsUnder`
  (bez promene šeme `library.db`), `config.library` (folderi, skeniranje pri pokretanju, prikaz,
  redosled albuma).
- Interfejs: `gui/library/library_view.{h,cpp}` (Albums / Artists / Genres, mreža omota sa „play“
  dugmetom, stranica albuma, meniji, prevlačenje kao fajlovi, prazno stanje), View → Library
  (Ctrl+B), Preferences → Library, nova ikona `library.svg`, `CoverLoader` sa većim kešom i
  `cached()` (bez signala, za crtanje kartica).
- Glavni prozor: plejlista „Library“ za puštanje, Play Next, Add to Playlist, New Playlist.
- Testovi: `tests/core/test_library_catalog.cpp` (13), `tests/gui/test_library_view.cpp` (12).

## Faza 6

Mini Player kao ugrađeni plugin (`cpp/plugins/builtin/mini-player/`), izgled „A — Kapsula“
izabran sa skica.

- `MiniPlayerWindow`: prozor bez okvira (460×96 kapsula + prostor za senku, providna pozadina),
  omot zaobljenih ivica (bez omota: nota u bojama teme), `MarqueeLabel` (naslov klizi ~30 px/s
  sa pauzom; tajmer radi samo kad tekst ne staje i prozor se vidi), podnaslov, vreme, `SeekSlider`
  u izgledu talasa (podrazumevano stubići) i `PlayButton` (krug u boji teme sa sjajem).
- Dugmad se sakriju 0,45 s posle izlaska miša (osim kad ništa ne svira); prevlačenje preko
  `QWindow::startSystemMove()` (radi i na Wayland-u), točkić = jačina po koraku iz Preferences,
  dvoklik/Esc = veliki prozor, Space/←/→, desni klik = oblik talasa, uvek iznad, zatvaranje, izlaz.
- Plugin: stavka „Mini Player“ (Ctrl+M) u menijima View i Plugins; pamti oblik, „uvek iznad“,
  sakrivanje velikog prozora, mesto i da li je bio otvoren (otvara se ponovo pri pokretanju).
  Podešavanja u Plugin Manager-u, sa pravilom za labwc i dugmetom Copy.
- Deljenje sa velikim prozorom: `WaveformService` ne pokreće istu analizu dvaput (talas traži i
  mini plejer, i kad je glavni progress bar klasičan), a `PlaybackController::outputLevel()`
  isti uzorak nivoa daje svim čitaocima u roku od 25 ms (puls na oba mesta).
- Testovi: `tests/gui/test_mini_player.cpp` (otvaranje i povratak, prikaz pesme, dugmad, klik po
  talasu, sakrivanje dugmadi, točkić, talas uz klasičan progress bar, radio i puls, ponovno
  otvaranje pri pokretanju, podešavanja, klizanje naslova, boje teme, isključivanje plugina).

## Faza 5

Prve nove mogućnosti posle prelaska na C++ (verzija 2.1.0). Obrada zvuka je u engine-u, jer radi
u niti koja hrani zvučnu karticu; pluginovi zato ne mogu da je zamene.

### Šta je urađeno

- `cpp/engine/dsp.h` (novo): izbor ReplayGain vrednosti (album/pesma, preamp, zaštita od
  klipovanja), „equal power“ krive i mešanje za crossfade, ExtraStereo (mid/side) i merač nivoa
  bez zaključavanja. Sve su čiste funkcije, pa se testiraju bez zvučne kartice.
- `decoder.{h,cpp}`: čita REPLAYGAIN_* i Opus R128_* tagove (i FFmpeg side data kao rezervu).
- `engine.{h,cpp}`: ReplayGain po pesmi u radnoj niti (rampa pri promeni), automatski crossfade
  (preklapanje pre upisa u prsten, granica pesme kao kod gapless prelaza, premotavanje ga prekida),
  pretapanje pri ručnoj promeni pesme, ExtraStereo i merač nivoa u callback-u,
  `enqueue_next(…, allow_crossfade)`.
- Jezgro: `playback/audio_effects.{h,cpp}` (režim „auto“, pravilo „isti album = gapless“),
  `PlaybackController::setReplayGain/setCrossfade/setStereoWidth/outputLevel`,
  `PlaylistPlayer` javlja engine-u da li sledeća pesma sme da se preklopi,
  `playback/waveform.{h,cpp}` (analiza talasa u pozadini, keš na disku, `WaveformService`).
- Podešavanja (`config.json`): nova sekcija `audio` (replaygain_*, crossfade_*),
  `equalizer.stereo_width`, `appearance.seek_bar`, `waveform_style`, `seek_bar_pulse`. Stari
  config.json bez ovih ključeva radi kao pre (sve isključeno).
- Interfejs: stranica Preferences → Sound, ExtraStereo klizač u ekvilajzeru, „Seek bar“ u
  Preferences → Appearance, `SeekSlider` crta talas (ogledalo, linija, stubići) i puls,
  ReplayGain redovi u Track Info.

### Testovi

- `tests/test_dsp.cpp` (novo, Catch2): parsiranje tagova, izbor vrednosti, krive, ExtraStereo,
  merač, čitanje tagova iz WAV-a sa ID3v2 delom.
- `tests/test_engine.cpp`: ReplayGain meren na izlazu (i promena dok pesma svira), fajlovi bez
  tagova, crossfade (ukupno trajanje, bez tišine na prelazu, bez Stopped), odbijen crossfade,
  premotavanje u toku preklapanja, ručna promena pesme bez reza, granice podešavanja, merač nivoa.
- `tests/core/test_audio_effects.cpp` (novo): pravila, kontroler, plejer (crossfade samo između
  albuma, ponovna prijava kad se podešavanje promeni), config, analiza talasa, keš i servis.
- `tests/gui/test_audio_ui.cpp` (novo): Preferences → Sound, ExtraStereo, talas na progress
  baru (boja odsviranog dela, klik, sva tri oblika), puls za radio i fajlove, nova pesma.

## Faza 4

### Šta je urađeno

Okvir za pluginove i svih sedam ugrađenih pluginova (≈ 5 700 linija Pythona) prevedeni su u
≈ 7 500 linija C++-a; testovi pluginova (≈ 2 400 linija Pythona) u ≈ 3 400 linija QtTest-a.
Python kod, Python testovi, `pyproject.toml` i pybind11 modul su uklonjeni, a resursi (ikone, teme)
premešteni iz `src/audiowave/resources/` u `resources/`. Program se sada zove `audiowave`
(ranije `audiowave-qt`).

| Python | C++ |
|---|---|
| `plugins/api.py`, `types.py` | `cpp/plugin_api/audiowave/plugin_api.h` — javni API, samo zaglavlje (apstraktni interfejsi `Context`, `Player`, `Playlists`, `Ui`, `Themes`, `Settings`, `Plugin`, `PluginFactory`) |
| `plugins/manifest.py` | `cpp/gui/plugins/manifest.h` |
| `plugins/context.py` | `cpp/gui/plugins/plugin_context.h` (`PluginContextImpl`) |
| `plugins/manager.py` | `cpp/gui/plugins/plugin_manager.h` (ugrađeni pluginovi + `.so` preko `QPluginLoader`) |
| `gui/dialogs/plugin_manager_dialog.py` | `cpp/gui/dialogs/plugin_manager_dialog.h` |
| `app/error_guard.py` | `cpp/gui/error_guard.h` (`GuardedApplication`) |
| `builtin/sleep-timer` | `cpp/plugins/builtin/sleep-timer/` |
| `builtin/mpris`, `builtin/notifications` | `cpp/plugins/builtin/desktop/` (omotači oko servisa iz faze 3) |
| `builtin/lyrics` (lrc, lrclib, store, panel) | `cpp/plugins/builtin/lyrics/` |
| `builtin/radio-finder` (stations, radio_api, favicons, favorites, station_info, panel) | `cpp/plugins/builtin/radio-finder/` |
| `builtin/gamepad` (linux_input, mapper) | `cpp/plugins/builtin/gamepad/` (evdev preko `<linux/input.h>`) |
| `builtin/theme-creator` (colormath, editor) | `cpp/plugins/builtin/theme-creator/` |
| `examples/plugins/now-playing-file/plugin.py` | `examples/plugins/now-playing-file/now_playing_file.cpp` + `CMakeLists.txt` |
| `packaging/arch/PKGBUILD` (pip, wheel, pytest) | isti fajl: `cmake`, `ctest`, `cmake --install` |

### Pluginovi u C++-u

- **API 2.** `plugin.json` ima isti oblik; `"api": 2` i `"entry": "ime.so"` (biblioteka u folderu
  plugina). Ugrađeni imaju `"entry": "builtin"`. Python pluginovi (`"api": 1`, `"entry": "modul:Klasa"`)
  se i dalje prepoznaju i prikazuju kao „Incompatible“ sa objašnjenjem, umesto da nestanu.
- **Bez zavisnosti od aplikacije.** Plugin uključuje samo `plugin_api.h`; svi pozivi idu preko
  virtuelnih funkcija, pa biblioteka ne traži simbole iz programa (dovoljni su Qt6 Core/Gui/Widgets).
  Paket instalira zaglavlje u `/usr/include/audiowave-next/`.
- **Reload stvarno menja kod.** Pri isključivanju se brišu svi objekti plugina (i oni zakazani sa
  `deleteLater`), pa se biblioteka izbacuje (`QPluginLoader::unload`); sledeće uključivanje učitava
  novi fajl. Ako se plugin isključi iz sopstvenog povratnog poziva, izbacivanje se odlaže.
- **Greške.** Svaki povratni poziv kroz kontekst hvata `std::exception` (i ostalo); poruka ide u log i u
  Plugin Manager („Last error“), a plugin radi dalje. Greška u `activate()` daje status „Failed“ i
  uklanja sve što je plugin stigao da registruje.
- **Isti podaci.** Ključevi u `config.json` (`plugins.enabled`/`disabled`), podešavanja pluginova
  (`~/.config/audiowave-next/plugins/<id>.json`) i podaci (`plugin-data/<id>/`: omiljene stanice,
  keš tekstova sa istim sha1 imenima fajlova) su isti kao u Pythonu, što testovi proveravaju.
- **MPRIS i obaveštenja** su ponovo pluginovi (u fazi 3 su bili servisi u prozoru), pa se
  uključuju u Plugin Manager-u; stranica Preferences → Plugins otvara Plugin Manager i pokazuje
  aktivne pluginove, a dugme Theme Creator… na stranici Appearance sada radi.

### Ispravke posle prve gradnje na Arch-u (Qt 6.11)

- **Reload korisničkog plugina** je na Qt 6.11 dobijao staru verziju koda. Biblioteka se sada
  učitava iz privremene kopije sa jedinstvenim imenom u folderu plugina (briše se odmah posle
  učitavanja), pa ni Qt-ov keš po imenu fajla ni glibc (biblioteke sa GNU „unique“ simbolima se
  nikad ne izbacuju iz memorije) ne mogu da vrate stari kod. Test drži staru biblioteku
  učitanom i tako ponavlja grešku i na Qt 6.4.
- **Testovi ne zavise od računara:** ctest im daje sopstveni HOME/XDG, briše `AUDIOWAVE_TRAY`,
  `AUDIOWAVE_TRAY_SCROLL` i Qt teme/stilove okruženja (sa `AUDIOWAVE_TRAY_SCROLL=invert` u
  okruženju padala su dva testa točkića u test_desktop), a Gamepad u testovima ne čita prave
  kontrolere iz /dev/input.
- Test pluginovi i primer se grade sa `-fno-gnu-unique` (kad ga kompajler zna).

### Namerne razlike i ispravke

- Radio Finder: „Retry“ posle neuspelog „Load More“ ponovo traži istu stranicu (Python je
  preskakao stranicu).
- Gamepad i testovi: otvaranje uređaja i „prozor je aktivan“ mogu se zameniti u testu
  (`openDevice`, `windowActive`), umesto Pythonovog monkeypatch-a.
- Sleep Timer meri vreme monotonim satom (`QElapsedTimer`), kao `time.monotonic()`.

### Testovi

Novi QtTest programi u `cpp/tests/gui/`: `test_plugins` (manifest, pronalaženje, uključivanje uživo,
izolacija grešaka, prave `.so` biblioteke — dobra, ona koja pada u `activate()`, bez fabrike, oštećena —
Reload zamenjene biblioteke, Plugin Manager, Sleep Timer, primer iz README-a), `test_lyrics` (LRC,
LRCLIB naspram lažnog servera, keš kompatibilan sa Pythonom), `test_radio_finder` (lažni Radio
Browser, filteri, stranice, omiljene, logotipi, prevlačenje u plejlistu i na tab), `test_gamepad`
(FIFO umesto `/dev/input/eventN`), `test_theme_creator`, `test_radio_stream` (pravi engine i lokalni
ICY server u posebnim nitima: naslovi u cp1252, ponovno povezivanje, odustajanje, Stop, i ceo put od
Radio Finder-a do zvuka) i `test_error_guard`. Pomoćni: `http_support.h` (mali HTTP server u Qt
petlji), `icy_support.h`, `plugins/` (testni pluginovi).

## Faza 3

### Šta je urađeno

Integracije sa desktopom, ekvilajzer i podešavanja (≈ 1 800 linija Pythona) prevedeni su u
≈ 3 300 linija C++-a. Ništa novo ne treba instalirati: QtDBus je deo `qt6-base`.

| Python | C++ |
|---|---|
| `gui/tray.py` | `cpp/gui/tray/tray.h` (zajednički deo i Qt-ova ikona) |
| `gui/sni_tray.py`, `gui/dbus_link.py` (jeepney) | `cpp/gui/tray/sni_tray.h` — StatusNotifierItem i dbusmenu direktno preko QtDBus-a (`QDBusVirtualObject`), bez jeepney-ja |
| `gui/equalizer.py` | `cpp/gui/equalizer.h` (kontroler, kriva odziva, panel, prozor) |
| `gui/dialogs/preferences_dialog.py` | `cpp/gui/dialogs/preferences_dialog.h` |
| plugin `mpris` | `cpp/gui/integration/mpris.h` (dva `QDBusAbstractAdaptor`-a, PropertiesChanged samo za promenjeno) |
| plugin `notifications` | `cpp/gui/integration/notifications.h` |
| `plugins/context.py` (PlayerAPI) | `cpp/core/playback/player_api.h` — isti API koji će koristiti pluginovi u fazi 4 |
| `plugins/context.py` (PluginSettings) | `cpp/core/settings/plugin_settings.h` — isti `~/.config/audiowave-next/plugins/<id>.json` |

Tray ikona radi isto kao u Python verziji, uključujući smer točkića: pri prvom točkiću sa nekog
panela pita se magistrala koji je to proces (`GetConnectionUnixProcessID` → `/proc/<pid>`), pa
Waybar/swaybar/sfwbar/xfce4-panel (GTK, pozitivno = dole) i Plasma/LXQt (Qt, pozitivno = gore)
rade ispravno, a `AUDIOWAVE_TRAY_SCROLL=invert|up|down` je rezerva. `AUDIOWAVE_TRAY=qt` bira
Qt-ovu ikonu. Ako nema panela koji prikazuje StatusNotifierItem ikone, koristi se Qt-ova ikona.

MPRIS i obaveštenja su u Python verziji ugrađeni pluginovi; u fazi 3 su bili ugrađeni servisi
(uključivali su se na stranici Preferences → Plugins), a od faze 4 su ponovo pluginovi.

### Namerne razlike

- Obaveštenja: dok servis ne vrati id prethodnog obaveštenja, sledeće čeka, pa nova pesma uvek
  zamenjuje staro obaveštenje (u Pythonu je brza promena pesama umela da napravi novo).
- Ime tray servisa i keš ikona su isti; razlika je samo u tome što jeepney više nije potreban.

### Testovi

`cpp/tests/gui/test_desktop.cpp`, 33 slučaja, sa pravim `dbus-daemon`-om (privremena magistrala za
svaki test) i lažnim panelom/servisom za obaveštenja u posebnoj niti (prevod
`tests/fake_sni_host.py`). MPRIS se proverava pravim `gdbus` klijentom, kao u Python testu. Pokriva:
prijavu ikone, tooltip (HTML), klikove, točkić (Qt i GTK paneli, touchpad, invert), dbusmenu
(GetLayout, Event, LayoutUpdated, GetGroupProperties, AboutToShow, Quit), sakrivanje ikone,
restart panela, Close to Tray sa obaveštenjem, povratak na Qt-ovu ikonu, MPRIS (svojstva, metode,
Set, tipovi u Metadata, radio, signali, isključivanje), obaveštenja (zamena, podešavanja, nema
servisa), ekvilajzer, sve stranice Preferences-a i jedinstvenost prečica.

Svih 45 ctest grupa prolazi (GCC i Clang, Debug i Release, i sa isključenim zastarelim Qt API-jem),
i pod AddressSanitizer-om + UBSan-om bez prijava.

## Faza 2

### Šta je urađeno

Python GUI za glavni prozor (≈ 5 300 linija iz `src/audiowave/gui/` i `app/`) preveden je u C++/Qt Widgets
(≈ 6 600 linija u `cpp/gui/`), uz program `audiowave-qt` (`cpp/app/gui_main.cpp`):

| Python | C++ |
|---|---|
| `gui/themes/colors.py`, `theme.py`, `palette.py`, `theme_manager.py` | `cpp/gui/themes/` (isti tokeni, izvedene boje, pravila kontrasta, korisničke teme, pregled za uređivač tema) |
| `gui/icons.py` | `cpp/gui/icons.h` (SVG ikone bojene bojom teme) |
| `gui/playlist/*` | `cpp/gui/playlist/` (model, filter, prikaz sa Drag & Drop-om, MIME, tabovi, pretraga, PlaylistArea) |
| `gui/player/*` | `cpp/gui/player/` (player bar, progress bar, jačina, tekstovi pesme, omot, Up Next) |
| `gui/widgets/elided_label.py` | `cpp/gui/widgets/elided_label.h` |
| `gui/dialogs/playlist_dialogs.py`, `track_info_dialog.py`, `shortcuts_dialog.py` | `cpp/gui/dialogs/` |
| `gui/main_window.py` | `cpp/gui/main_window.h` (meniji, prečice, statusna traka, skeniranje u pozadini, sesija, pretraga biblioteke) |
| `app/application.py`, `app/error_guard.py` | `cpp/app/gui_main.cpp` (sklapanje zavisnosti, komandna linija, jedna instanca, Ctrl+C, greške ne ruše plejer) |

Ikone, teme i `base.qss` se ne kopiraju: CMake ih pakuje u Qt resurse direktno iz
`src/audiowave/resources/`, pa obe verzije koriste iste fajlove.

Kako je prevedeno:
- Prikaz liste uvek radi nad `PlaylistFilterModel`-om (i bez upita), pa view ima jedan put za sve.
- Model posle sortiranja/shuffle-a pomera i trajne indekse, pa selekcija prati pesmu i bez komande.
- Dijalozi (potvrda, čuvanje, otvaranje, URL, upozorenja) idu kroz `WindowDialogs`, pa ih testovi
  zamenjuju kao `monkeypatch` u Python testovima.
- Izvedene boje tema se računaju sa istim zaokruživanjem kao Python (`round` na paran broj), pa su
  boje svih 10 tema identične — to proverava test nad fajlom koji je napravio Python kod. I keš
  ikona za QSS dobija isto ime foldera (isti SHA-1 otisak).

### Šta tada još nije bilo u C++ verziji (urađeno u fazama 3 i 4)

Tray ikona, MPRIS, obaveštenja, Preferences, prozor ekvilajzera i pluginovi. Stavke
**Edit → Preferences** i **View → Equalizer** postoje, ali su onemogućene; podešavanja
ekvilajzera iz `config.json` se ipak primenjuju na zvuk. Meni **Plugins** je sakriven.

### Namerne razlike

- Točkić miša iznad jačine: mali koraci touchpad-a se sabiraju do jednog „zuba“ (120), pa gore i
  dole rade jednako (Python je zaokruživao naniže, pa je pola zuba nadole već smanjivalo jačinu).
- JSON korisničke teme sačuvane iz C++ verzije ima ključeve po abecedi i uvlačenje 4 (sadržaj isti).

### Pokretanje

```bash
cmake -S . -B build/cpp -G Ninja -DCMAKE_BUILD_TYPE=Release -DAUDIOWAVE_BUILD_TESTS=ON
cmake --build build/cpp
build/cpp/cpp/gui/audiowave                 # sa sesijom (do faze 4: audiowave-qt)
build/cpp/cpp/gui/audiowave ~/Muzika/Album  # dodaj i pusti
build/cpp/cpp/gui/audiowave --next          # komanda plejeru koji već radi
```

Potrebno još (pored faze 1): `qt6-svg`. Opcije: `--backend null` (bez zvuka), `--log-level DEBUG`,
`--new-instance`, `--play-pause`, `--play`, `--pause`, `--stop`, `--next`, `--previous`, `--show`.

(Dok je Python verzija postojala, obe su koristile isti protokol jedne instance, pa je druga samo
predavala fajlove prvoj.)

### Testovi

`cpp/tests/gui/` (QtTest, `QT_QPA_PLATFORM=offscreen`), prevod Python GUI testova, 139 slučajeva:

| Test | Šta pokriva |
|---|---|
| `test_themes` | boje i kontrast, 10 ugrađenih tema (čitljivost, iste boje kao u Pythonu), greške u JSON-u, nasleđivanje, primena uživo, QSS bez upozorenja, ikone za QSS, korisničke teme, pregled, čuvanje i brisanje |
| `test_playlist_view` | kolone i formati, inkrementalne promene modela (i 5 × 200 nasumičnih izmena uz filter), oznaka pesme koja svira i reda, MIME (i JSON iz Python verzije), cilj spuštanja (i u filtriranom prikazu), Drag & Drop, tastatura, dvoklik, tabovi (spuštanje, preimenovanje), raspored i širine kolona |
| `test_player` | progress bar, jačina (točkić, mute), tekstovi pesme i radija, opis formata, ikone, omot (ugrađen, iz foldera, keš, gašenje dok se učitava), Track Info, dijalog za čuvanje, prečice iz menija |
| `test_main_window` | ceo prozor sa lažnim engine-om: dodavanje (600 fajlova kao jedan Undo korak, spuštanje na prozor, dodavanje dok svira), uređivanje, sortiranje klikom na zaglavlje, puštanje, čuvanje i otvaranje, sesija i podešavanja pri zatvaranju, tabovi, red i Up Next, shuffle/repeat, metapodaci i omot, pretraga (i biblioteke), teme, Track Info |

Svih 44 ctest grupa prolazi (GCC i Clang, Debug i Release), i pod AddressSanitizer-om + UBSan-om
bez prijava. `AW_SCREENSHOT_DIR=/putanja test_main_window screenshots` snima prozor u četiri teme.

## Faza 1

### Šta je urađeno

Ceo Python `core/` (≈ 4 300 linija) i ne-GUI deo `app/` prevedeni su u C++ (≈ 6 900 linija
u `cpp/core/`), sa istim ponašanjem i istim formatima fajlova:

| Python | C++ |
|---|---|
| `core/model/track.py`, `formats.py` | `cpp/core/model/track.h`, `formats.h` |
| `core/util/*` | `cpp/core/util/` (atomic_write, natural_sort, time_format, log) |
| `core/settings/config.py`, `paths.py` | `cpp/core/settings/config.h`, `paths.h` |
| `core/playlist/*` | `cpp/core/playlist/` (playlist, commands, history, manager, sorting, search, availability) |
| `core/playlist/serializers/*` | `cpp/core/playlist/serializers/` (base, m3u, pls, awpl, io) |
| `core/playback/controller.py`, `queue.py`, `playlist_player.py`, `equalizer.py` | `cpp/core/playback/` (controller, queue, playlist_player, equalizer_curve) |
| `core/playback/cpp_engine.py`, `engine_protocol.py` | `cpp/core/playback/audio_engine.h`, `native_engine.cpp` — engine se poziva direktno |
| `core/session/session_store.py` | `cpp/core/session/session_store.h` |
| `core/library/*` | `cpp/core/library/` (tag_data, library_database, metadata_service, scan_job, folder_scan, library_search) |
| `app/bootstrap.py` (logovi), `single_instance.py` | `cpp/core/app/logging.h`, `single_instance.h` |

Kako je prevedeno:
- `Track` se deli preko `std::shared_ptr` (ista pesma u više plejlista, poređenje po identitetu).
- `Playlist` je `QObject` sa signalima `contentChanged` / `stateChanged` i deli se preko
  `shared_ptr`, pa red reprodukcije drži plejlistu živom i kad se njen tab zatvori.
- Komande (Undo/Redo) su klase sa `doIt` / `undo`; istorija ih drži preko `unique_ptr`.
- `PlaybackController` radi sa interfejsom `AudioEngine`. Pravi engine je `NativeAudioEngine`
  (aw::Engine), a testovi koriste lažni engine koji beleži pozive (kao `tests/fakes.py`).
- `library.db` koristi SQLite C API direktno (zbog funkcije `aw_fold` u pretrazi).
- cp1250 za stare M3U/PLS fajlove je ugrađena tabela, pa nema zavisnosti od ICU-a.

### Kompatibilnost sa Python verzijom

Obe verzije čitaju iste fajlove. To je provereno u oba smera, nad pravim Python kodom:

- `config.json` — isti ključevi i migracije (šema 2);
- sesija (`session.json` + `<uuid>.awpl`) — imena, veza ka fajlu, oznaka nesačuvanih izmena,
  aktivni tab i trenutna pesma;
- `library.db` — ista šema i isti ključ (putanja, veličina, mtime u ns), pa keš tagova koji
  je napravila jedna verzija važi i u drugoj;
- protokol jedne instance (soket u `$XDG_RUNTIME_DIR`).

Namerne razlike:
- Pretraga: „Ł“, „Ø“, „Æ“ (velika slova) se sada poklapaju sa „l“, „o“, „ae“, kao i mala
  (u Pythonu su se zamenjivala samo mala).
- JSON fajlovi se pišu sa uvlačenjem od 4 razmaka i ključevima po abecedi (sadržaj je isti).

### Gradnja i testovi

Potrebno (Arch / CachyOS): `cmake ninja qt6-base taglib ffmpeg sqlite`, za testove još `catch2`.

```bash
cmake -S . -B build/cpp -G Ninja -DCMAKE_BUILD_TYPE=Release -DAUDIOWAVE_BUILD_TESTS=ON
cmake --build build/cpp
ctest --test-dir build/cpp --output-on-failure
```

Do faze 4 su `pip`/`makepkg` gradili samo Python aplikaciju; od 2.0.0 PKGBUILD gradi C++ verziju
(`cmake`, `ctest`, `cmake --install`).

Testovi (`cpp/tests/core/`, QtTest) su prevod Python testova za portovane delove, ukupno
207 slučajeva:

| Test | Šta pokriva |
|---|---|
| `test_settings` | XDG putanje, atomičan upis, config (migracije, pogrešni tipovi, fajl iz Python verzije), formatiranje vremena, prirodno sortiranje |
| `test_playlist` | sve komande i Undo/Redo, istorija i „sačuvano stanje“, sortiranje po svim poljima, PlaylistManager, randomizovan test (25 × 300 izmena naspram referentnog modela, uz proveru svake emitovane promene), 50 000 pesama |
| `test_formats` | M3U8/M3U/PLS/AWPL čitanje i pisanje, relativne putanje, cp1250, `.awpl` iz Python verzije |
| `test_search` | preslovljavanje (đ → dj, č → c), upit sa navodnicima i `polje:vrednost`, keš, 50 000 pesama, pretraga biblioteke |
| `test_playback` | kontroler (zastareli događaji, seek, jačina, ekvilajzer, ritam čitanja), red (Up Next, shuffle sa istorijom, repeat), plejer (gapless, neispravni fajlovi, Stop After Current) |
| `test_library` | sesija (i iz Python verzije), skeniranje (redosled, petlje veza, otkazivanje), ScanJob, SQLite keš, MetadataService, TagLib čitač sa pravim tagovima i omotom |
| `test_integration` | pravi engine na tihom izlazu (kraj pesme, seek, greška, Unicode putanje, gapless bez zastoja), jedna instanca između dva procesa |

Uz to i dalje važe engine testovi (Catch2, 33 slučaja). Testovi prolaze i pod
AddressSanitizer-om + UBSan-om (bez curenja memorije). Pod ThreadSanitizer-om nema
prijava u kodu jezgra; prijave postoje samo za predaju podataka kroz Qt-ov red događaja,
jer sistemski Qt nije preveden sa TSan-om.

Brzina (Release): 50 000 pesama — dodavanje, premeštanje, brisanje, sort i 4 × undo za
70 ms; prva pretraga 50 000 pesama ~340 ms (gradi keš), sledeće ~20 ms.

### audiowave-cli

Plejer u terminalu nad C++ jezgrom. Služi da se faza 1 proveri na pravom sistemu, pre GUI-ja.
Sesiju samo čita i nikad je ne menja; `library.db` koristi kao i GUI.

```bash
build/cpp/cpp/audiowave-cli ~/Muzika/Album
build/cpp/cpp/audiowave-cli --shuffle --repeat playlist ~/Muzika
build/cpp/cpp/audiowave-cli http://stream.example/radio.mp3
build/cpp/cpp/audiowave-cli --session --list      # ispiši sesiju GUI-ja
build/cpp/cpp/audiowave-cli --session             # pusti aktivnu plejlistu od poslednje pesme
```

Tasteri: razmak pauza · `n`/`p` sledeća/prethodna · ←/→ ±5 s · ↑/↓ ili `+`/`-` jačina ·
`s` shuffle · `r` repeat · `q` kraj. Opcije: `--backend null` (bez zvuka), `--volume 0–100`,
`--log-level DEBUG`, `--no-cache`.
