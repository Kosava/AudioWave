# AudioWave

Modularni desktop audio plejer inspirisan Winampom i AIMP-om, za Linux (Arch/CachyOS, X11 i Wayland) i, od verzije 0.4.0, Windows 10/11.
Ceo program je u C++20 i Qt6 (Qt Widgets): audio engine (miniaudio za izlaz, FFmpeg za dekodiranje), TagLib za tagove, SQLite za keš, QtDBus za tray, MPRIS i obaveštenja. Od verzije 2.0.0 Python više nije potreban.

![AudioWave — tema Midnight, Radio Finder i stanica koja svira](docs/screenshots/main-midnight.png)

## Mogućnosti

**Reprodukcija**
- Svi formati koje FFmpeg poznaje: MP3, FLAC, Ogg Vorbis, Opus, AAC/M4A, ALAC, WAV, APE, WavPack, WMA…, kao i HTTP streamovi.
- **Gapless:** sledeća pesma se priprema unapred, pa prelaz nema pauze.
- **Crossfade** (Preferences → Sound): pesme se pretapaju jedna u drugu (0,5–12 s, „equal power“ krive, pa jačina ne propada na sredini). Između uzastopnih pesama istog albuma podrazumevano ostaje gapless (živi albumi, miksevi). Po želji i kratko pretapanje kad sam promeniš pesmu, umesto oštrog reza.
- **ReplayGain** (Preferences → Sound): sve pesme jednako glasne, prema ReplayGain vrednostima u fajlovima (REPLAYGAIN_* tagovi, Opus R128). Režimi: pesma, album ili automatski (album dok slušaš redom, pesma u shuffle-u), preamp, jačina za fajlove bez vrednosti i zaštita od klipovanja. Track Info pokazuje koliko je pesma utišana ili pojačana.
- **ExtraStereo** (uz ekvilajzer): širina stereo slike, od mono (0 %) do 300 %, kao u Winamp-u.
- **Premotavanje:** klik bilo gde na progress bar, uz pregled vremena dok se prevlači.
- **Mini Player** (View → Mini Player, Ctrl+M): mali prozor u obliku kapsule — omot, naslov koji klizi kad je predugačak, talas pesme kao progress bar i tri dugmeta koja se pojave kad pređeš mišem. Prevlačenje pomera prozor, točkić menja jačinu, dvoklik (ili Esc) vraća veliki prozor, desni klik bira oblik talasa i „uvek iznad“. Ako je bio otvoren pri izlasku, otvara se i pri sledećem pokretanju. Na Wayland-u o tome koji prozor stoji iznad drugih odlučuje kompozitor; za labwc je pravilo ispod.
- **Talas pesme na progress baru** (Preferences → Appearance → Seek bar, podrazumevano isključeno): kao u AIMP-u, progress bar pokazuje tihe i glasne delove cele pesme, a odsvirani deo je u boji teme. Tri oblika (ogledalo, linija, stubići). Internet radio umesto talasa ima „puls“ koji teče u ritmu muzike, a po želji i fajlovi pulsiraju oko pozicije.
- **Ekvilajzer** (View → Equalizer, Ctrl+E): 10 opsega (31 Hz – 16 kHz) i preamp, 14 ugrađenih preseta i tvoji preseti, kriva odziva i „Prevent clipping“ (preamp se sam spušta da glasni delovi ne pucaju). Radi u C++ engine-u: izmena se čuje u sledećih ~10 ms, bez pucketanja.
- **Ostalo:** Stop After Current (Shift+V), izbor izlaznog uređaja i jačina sa glatkim prelazom (bez pucketanja).
- **Internet radio:** naslov pesme sa stanice (ICY/Shoutcast/Icecast i Ogg), ime stanice i automatsko ponovno povezivanje kad veza pukne.

**Plejliste**
- **Tabovi:** više plejlista u tabovima, sa premeštanjem, preimenovanjem na mestu i kontekstnim menijem.
- **Undo/Redo** po plejlisti (Ctrl+Z, Ctrl+Shift+Z/Ctrl+Y). Ceo uvezeni folder je jedan korak.
- **Prevlačenje** na tačno mesto, unutar liste, između tabova i iz file manager-a.
- **Formati:** M3U8, M3U (i stari cp1250), PLS i interni `.awpl`.
- **Sesija** pamti sve tabove, nesačuvane izmene, pesmu koja je svirala, Shuffle i Repeat.
- **Kolone:** podrazumevano Artist, Title, Duration. Šire se povlačenjem ivice (dvoklik na ivicu = po sadržaju), premeštaju prevlačenjem zaglavlja i biraju desnim klikom na zaglavlje ili u Preferences → Playlist. Na izbor su i #, Album, Album Artist, Genre, Year, Track, Format, File Name i Folder. Raspored važi za sve plejliste i pamti se.
- **Track Info** (Alt+Enter ili desni klik → Track Info…): tagovi, fajl, format, omot; za pesmu koja svira i ono što engine stvarno dekodira.

**Red reprodukcije**
- Muzika ne zavisi od prikazanog taba.
- Play Next / Add to Queue i panel Up Next.
- Shuffle koji ne ponavlja pesme i Repeat (Off → Playlist → Track).

**Biblioteka i pretraga**
- **Tagovi:** čitaju se u pozadini, uz SQLite keš.
- **Omot albuma:** ugrađen u fajl ili iz foldera.
- **Library** (View → Library, Ctrl+B): muzički folderi (Preferences → Library) složeni u albume (mreža omota), izvođače i žanrove. Klik na album otvara njegovu stranicu sa pesmama, okrugli „play“ na omotu ga odmah pušta, a dvoklik na pesmu pušta album od nje. Desni klik: Play, Play Next, Add to Playlist, New Playlist, Show in Folder; albumi i pesme se prevlače u plejlistu. Filter traži po albumu, izvođaču, žanru, godini i nazivima pesama („djordje“ nalazi „Đorđe“), a albumi se ređaju po izvođaču, nazivu, godini ili po tome kada su dodati. Pri pokretanju se u pozadini čitaju samo novi i izmenjeni fajlovi.
- **Pretraga dok kucaš** (Ctrl+F) bez razlike u slovima i dijakriticima: „djordje“ nalazi „Đorđe“. Podržava polja (`artist:queen year:1975`), a opseg „Library“ pretražuje sve pročitane fajlove.

**Podešavanja** (Edit → Preferences, Ctrl+,)
- **Stranice:** General (tray ikona), Playback (izlazni uređaj, korak jačine i premotavanja), Playlist (kolone, praćenje pesme koja svira), Equalizer, Appearance (tema, veličina slova u listi) i Plugins.
- **Bez OK/Cancel:** svaka izmena važi odmah, a meniji i ova stranica su uvek usklađeni.

**Izgled**
- **10 tema:** Midnight, Arctic Light, Graphite, AMOLED Black, Everforest, Catppuccin Mocha, Nord, Dracula, Solarized Light i Ayu Mirage.
- **Promena bez restarta**, a kontrast teksta svake teme proverava test.
- **Sopstvene teme** su JSON fajlovi i mogu da naslede ugrađenu, a **Theme Creator** ih pravi bez pisanja JSON-a: izmene se vide uživo u celom prozoru, a provera čitljivosti javlja (i ume da popravi) tekst koji se teško čita.

**Pluginovi** (Plugins → Plugin Manager)
- **Rad uživo:** uključivanje i isključivanje bez restarta. Greška plugina ne obara plejer, a sopstveni pluginovi se pišu uz javni API.
- **Internet Radio Finder** (Ctrl+Shift+R): pretraga više od 50 000 stanica iz [Radio Browser](https://www.radio-browser.info) direktorijuma po imenu, zemlji, žanru i formatu, sa omiljenim stanicama, sortiranjem klikom na zaglavlje i Station Info (desni klik): podaci iz direktorijuma i šta stanica stvarno šalje. Stanice se prevlače u plejlistu ili na njen tab, sa imenom stanice.
- **Lyrics** (Ctrl+Shift+L): tekst pesme u panelu. Sinhronizovan tekst prati muziku red po red, a klik na red premotava pesmu. Izvori: `.lrc`/`.txt` pored pesme, pa besplatna baza [LRCLIB](https://lrclib.net); radi i za internet radio. Nađen tekst se može sačuvati kao `.lrc` pored pesme.
- **Theme Creator** (Plugins → Theme Creator…): uređivač tema, vidi gore.
- **Gamepad Control:** plejer sa Xbox (ili bilo kojim) kontrolerom — kretanje kroz plejlistu, puštanje, pauza, preskakanje, premotavanje, jačina. Raspored tastera se menja u podešavanjima; bez dodatnih biblioteka.
- **Desktop Media Controls (MPRIS):** multimedijalni tasteri rade i kad prozor nije aktivan. KDE/GNOME widgeti, zaključan ekran, `playerctl` i Bluetooth slušalice vide pesmu i dugmad.
- **Sleep Timer:** utiša muziku i zaustavi je posle izabranog vremena.
- **Mini Player:** mali prozor-kapsula sa omotom, talasom pesme i dugmadima (Ctrl+M).
- **Desktop Notifications:** obaveštenje o novoj pesmi, i sa radija.

**Desktop**
- **Ikona u sistemskoj traci:** levi klik prikazuje/sakriva prozor, srednji je play/pauza, točkić miša menja jačinu (gore glasnije, dole tiše), a meni ima pesmu koja svira i osnovne komande. Opciono „Close to Tray“ (View meni): zatvaranje prozora ga samo sakriva.
- **Jedna instanca:** „Open with AudioWave“ dodaje pesme u plejer koji već radi.
- **Komande:** `audiowave --next`, `--play-pause`… Iste komande nudi i meni ikone u panelu i launcher-u.
- **XDG putanje**, atomično čuvanje i verzionisana podešavanja.

![Tema Arctic Light](docs/screenshots/main-arctic-light.png)

![Lyrics panel sa sinhronizovanim tekstom](docs/screenshots/lyrics.png)

![Theme Creator sa proverom čitljivosti](docs/screenshots/theme-creator.png)

![Ekvilajzer](docs/screenshots/equalizer.png)

![Talas pesme na progress baru (tema Midnight, oblik „ogledalo“)](docs/screenshots/seekbar-waveform.png)

![Internet radio pulsira u ritmu muzike (tema Dracula)](docs/screenshots/seekbar-radio.png)

![Mini Player (tema Midnight, miš iznad prozora)](docs/screenshots/mini-player.png)

![Library: albumi (tema Midnight)](docs/screenshots/library-albums.png)

![Library: stranica albuma (tema Arctic Light)](docs/screenshots/library-album.png)

![Preferences → Playlist](docs/screenshots/preferences.png)

---

## Instalacija na Arch Linux / CachyOS

### Paket (preporučeno)

```bash
cd audiowave/packaging/arch
./make-source.sh     # pravi izvornu arhivu iz projekta
makepkg -si          # gradi, pokreće sve testove i instalira paket
```

Paket instalira `audiowave` (i `audiowave-cli`, plejer u terminalu) u `/usr/bin`, ikonu, `.desktop` fajl (meni aplikacija, „Open with“ za audio fajlove i plejliste), zaglavlje za pisanje pluginova (`/usr/include/audiowave-next/audiowave/plugin_api.h`), licencu, README i primer plugina. Bez testova: `makepkg -si --nocheck`. Uklanjanje: `sudo pacman -R audiowave`. Tvoja podešavanja, sesija i omiljene stanice ostaju u home folderu.

### Iz izvora, za razvoj

```bash
sudo pacman -S --needed base-devel cmake ninja pkgconf ffmpeg taglib sqlite qt6-base qt6-svg \
    catch2 dbus glib2            # poslednja tri samo za testove

cd audiowave
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DAUDIOWAVE_BUILD_TESTS=ON
cmake --build build
./build/cpp/gui/audiowave          # pokretanje bez instalacije
ctest --test-dir build --output-on-failure
sudo cmake --install build --prefix /usr   # ili, bolje, paket (gore)
```

| Paket | Svrha |
|---|---|
| `qt6-base` | Qt Core/Gui/Widgets/Network/DBus (GUI, mreža, tray, MPRIS, obaveštenja) |
| `qt6-svg` | SVG ikone |
| `ffmpeg` | dekodiranje svih formata i HTTP streamova, omoti iz fajla |
| `taglib` | čitanje tagova i trajanja (TagLib 1.12+ i 2.x) |
| `sqlite` | keš metapodataka i pretraga biblioteke |
| `catch2` | testovi engine-a (opciono; bez njega se preskaču) |
| `dbus`, `glib2` | D-Bus testovi: privremeni `dbus-daemon` i `gdbus` klijent (opciono) |

miniaudio je jedan header u `cpp/third_party/` (public domain / MIT-0). Ima jednu izmenu, označenu sa „AudioWave patch“: na Windowsu `CoUninitialize()` samo posle uspešnog `CoInitializeEx()` (inače se pri otvaranju WASAPI izlaza rušio, jer je gasio Qt-ov COM). Audio sistem (PipeWire/PulseAudio, ALSA, JACK) bira se automatski pri pokretanju. Posle izmene koda `cmake --build build` prevodi samo izmenjene fajlove.

## Windows

Windows verzija se gradi u [MSYS2](https://www.msys2.org) (okruženje UCRT64, GCC) iz istog koda. Detaljno uputstvo korak po korak: [`packaging/windows/UPUTSTVO.md`](packaging/windows/UPUTSTVO.md).

1. Instaliraj MSYS2 (podrazumevani folder `C:\msys64`).
2. Raspakuj izvorni kod, npr. u `C:\src\audiowave` (putanja bez razmaka je najsigurnija).
3. Iz Start menija otvori **MSYS2 UCRT64** (ne „MSYS2 MSYS“) i pokreni:

   ```bash
   cd /c/src/audiowave-0.4.0
   bash packaging/windows/build-msys2.sh
   ```

Skripta instalira zavisnosti (pacman), gradi, pokreće testove i pravi prenosivu verziju
`dist/AudioWave-<verzija>-windows-x64/` (folder i `.zip`; `audiowave.exe` radi bez MSYS2).
Ako je instaliran [Inno Setup 6](https://jrsoftware.org/isdl.php), pravi i instaler
`dist/AudioWave-<verzija>-setup.exe` (bez administratorskih prava, prečica u Start meniju, po
izboru „Open with“ za audio fajlove). Ceo ispis ide i u `build-windows.log`. Opcije: `--no-tests`,
`--no-deps`. Isto radi i `.github/workflows/windows.yml` na GitHub-u.

Na Windowsu:

- zvuk ide preko WASAPI-ja (miniaudio), tray je Qt-ova ikona (`QSystemTrayIcon`); točkić miša iznad nje menja jačinu zvuka (Windows ga ikonama ne šalje, pa ga hvata globalni hook za miš u posebnom threadu);
- podešavanja su u `%APPDATA%\audiowave-next\`, a podaci, keš i logovi u
  `%LOCALAPPDATA%\audiowave-next\{data,cache,state}\`; promenljiva `AUDIOWAVE_HOME` (npr. za
  prenosivu verziju na USB-u) zamenjuje oba;
- korisnički pluginovi su `.dll` (manifest: `"entry": "my-plugin.dll"`), prevedeni istim MSYS2
  kompajlerom i Qt-om;
- za sada nema: MPRIS (Windowsov ekvivalent je SMTC), obaveštenja, globalnih media tastera,
  Gamepad Control (XInput) i `audiowave-cli`.

## Mini Player na labwc-u

Na Wayland-u program ne može sam da ostane iznad drugih prozora ni da izabere gde se otvara. Za labwc dodaj u `~/.config/labwc/rc.xml` (unutar `<labwc_config>`), pa pokreni `labwc --reconfigure`:

```xml
<windowRules>
  <windowRule title="AudioWave Mini" serverDecoration="no" skipTaskbar="yes" skipWindowSwitcher="yes">
    <action name="ToggleAlwaysOnTop"/>
  </windowRule>
</windowRules>
```

Isto pravilo, sa dugmetom Copy, je u Plugin Manager-u → Mini Player → Settings. Na X11 „Always on Top“ radi i bez toga.

## Komandna linija

```bash
audiowave
audiowave ~/Muzika/album/*.flac    # dodaje i pušta (u plejer koji već radi, ako radi)
audiowave http://primer.stream:8000/live
audiowave --play-pause             # i --play, --pause, --stop, --next, --previous, --show
audiowave --new-instance           # poseban plejer i kad jedan već radi
audiowave --backend null           # tihi izlaz, za testiranje bez zvučne kartice
audiowave --log-level DEBUG
```

`AUDIOWAVE_FFMPEG_LOG=1` uključuje FFmpeg poruke na stderr, za dijagnostiku problematičnih fajlova.

## Prečice

Kompletna i uvek tačna lista (uključujući prečice pluginova) je u **Help → Keyboard Shortcuts (F1)**.

| Prečica | Radnja |
|---|---|
| Ctrl+T / Ctrl+W / F2 | nova / zatvori / preimenuj plejlistu |
| Ctrl+O / Ctrl+Shift+O / Ctrl+U | dodaj fajlove / folder sa podfolderima / URL |
| Ctrl+L / Ctrl+S / Ctrl+Shift+S | otvori / sačuvaj / sačuvaj plejlistu kao |
| Ctrl+Z / Ctrl+Shift+Z (Ctrl+Y) | undo / redo |
| Delete, Alt+↑ / Alt+↓, Ctrl+A | ukloni, pomeri, selektuj sve |
| Ctrl+F | pretraga (Esc briše, Enter bira prvi rezultat, ↓ nazad na listu) |
| Enter / dvoklik | pusti pesmu |
| Space / V / Shift+V | play-pauza / stop / zaustavi posle trenutne |
| Z / B | prethodna / sledeća |
| Q / Shift+Q | dodaj u red / pusti sledeće |
| S / R | shuffle / repeat |
| ← / → | premotaj 5 s |
| Ctrl+↑ / Ctrl+↓ / M | jačina ±5 % / mute |
| Ctrl+Shift+U / Ctrl+Shift+R / Ctrl+Shift+L | panel Up Next / Radio Finder / Lyrics |
| Alt+Enter | Track Info |
| Ctrl+E / Ctrl+, | ekvilajzer / Preferences |
| Ctrl+B / Ctrl+M | Library / Mini Player |
| Ctrl+J | prikaži pesmu koja svira |
| F1 / Ctrl+Q | prečice / izlaz |

Multimedijalni tasteri rade i kad prozor nije aktivan (preko MPRIS-a), na KDE-u, GNOME-u i svuda gde radi `playerctl`.

### Gamepad (plugin Gamepad Control)

| Taster (Xbox) | Podrazumevana radnja |
|---|---|
| A / B / X / Y | pusti pesmu pod kursorom / play-pauza / stop / idi na pesmu koja svira |
| D-pad ili leva palica ↑ ↓ | kretanje kroz plejlistu (zadržano ponavlja) |
| D-pad ← → | premotaj 5 s |
| LB / RB | prethodna / sledeća pesma |
| LT / RT | tiše / glasnije (zadržano ponavlja) |
| View / Menu | mute / sledeća plejlista |
| klik leve / desne palice | shuffle / repeat |

Podrazumevano kontroler radi samo dok je prozor AudioWave-a aktivan, da igranje igre ne bi menjalo muziku (menja se u podešavanjima plugina). Kontroler se čita direktno iz `/dev/input/event*` (žično, Bluetooth, xpad/xpadneo/xone, DualSense…) i može se priključiti i izvući bilo kad. Na većini distribucija pristup kontroleru imaš automatski; ako Plugin Manager javi da nema dozvole, dodaj se u grupu `input` i prijavi se ponovo.

## Gde se čuvaju podaci (XDG)

| Šta | Putanja |
|---|---|
| Podešavanja | `~/.config/audiowave-next/config.json` (verzionisano, atomičan upis) |
| Logovi | `~/.local/state/audiowave-next/logs/audiowave.log` (rotira se; tu su i tracebackovi neočekivanih grešaka) |
| Sesija (otvorene plejliste) | `~/.local/share/audiowave-next/session/` |
| Pluginovi (tvoji) | `~/.local/share/audiowave-next/plugins/<id>/` |
| Podaci pluginova | `~/.local/share/audiowave-next/plugin-data/<id>/` (npr. omiljene stanice: `radio-finder/favorites.json`, keš tekstova: `lyrics/cache/`) |
| Podešavanja pluginova | `~/.config/audiowave-next/plugins/<id>.json` |
| Keš metapodataka | `~/.local/share/audiowave-next/library.db` (može se obrisati; ponovo se pravi) |
| Sopstvene teme | `~/.local/share/audiowave-next/themes/*.json` |
| Ikone u bojama teme | `~/.cache/audiowave-next/theme-assets/` (prave se same) |
| Soket za jednu instancu | `$XDG_RUNTIME_DIR/audiowave.sock` |

Sesija čuva plejlistu u sopstvenom fajlu, nezavisno od tvog M3U8 fajla. Zato zatvaranje aplikacije nikad ne gubi izmene, a tvoj fajl se menja samo kad ga sačuvaš. Ako ima nesačuvanih izmena, to se pamti i posle restarta (oznaka • u statusnoj traci).

Oštećen `config.json` se preimenuje u `config.json.broken-<vreme>`, a aplikacija se pokreće sa podrazumevanim vrednostima.

`AUDIOWAVE_FFMPEG_LOG=1` uključuje FFmpeg poruke na stderr, za dijagnostiku problematičnih fajlova.

## Performanse

Mereno na sandbox mašini, bez ekrana (`QT_QPA_PLATFORM=offscreen`) i sa tihim audio izlazom.

| Merenje | Rezultat |
|---|---|
| Pokretanje do prozora sa pluginovima, prazna sesija | 0,36 s, 101 MB RAM |
| Pokretanje sa sesijom od 20 000 / 50 000 pesama | 0,62 s / 1,07 s; 118 / 142 MB RAM |
| Učitavanje sesije od 50 000 pesama | 0,40 s (bilo 0,9 s pre optimizacije putanja u fazi 9) |
| Dodavanje foldera sa 20 000 fajlova | ~1,1 s, prozor nikad ne stoji duže od 30 ms |
| Tagovi za 5 000 MP3 fajlova | 0,3 s prvi put, 0,15 s iz keša |
| Pretraga u 50 000 pesama | ~0,35 s prvi put, < 0,1 s posle |
| Crtanje liste od 50 000 pesama | ~10 ms po kadru, sa temom i bez nje |
| Promena teme | ~0,1 s |
| CPU dok svira FLAC / MP3 | ~1,4 % jednog jezgra (ceo proces) |
| U mirovanju | ~0 % CPU, 4 buđenja u sekundi (bilo ~230 pre faze 9) |

Profilisanje u fazi 9 je našlo i popravilo tri stvari:
- worker engine-a se budio 100 puta u sekundi i kad ništa ne svira;
- progress bar se iscrtavao 30 puta u sekundi i kad se nije pomerio ni za piksel;
- učitavanje sesije je pola vremena trošilo na `pathlib`.

## Testovi

```bash
cmake -S . -B build/dev -G Ninja -DAUDIOWAVE_BUILD_TESTS=ON
cmake --build build/dev
ctest --test-dir build/dev --output-on-failure      # radi bez ekrana i zvučne kartice
```

Testovi su u `cpp/tests/`: engine (Catch2), jezgro (`core/`, QtTest) i GUI sa pluginovima (`gui/`, QtTest, `QT_QPA_PLATFORM=offscreen`). Nastali su prevodom ranijih Python testova i pokrivaju isto, plus testove samog okvira za C++ pluginove (prave `.so` biblioteke, Reload zamenjene biblioteke).

Šta je pokriveno:
- **Domen plejlista:** randomizovani test (nasumične izmene, undo i redo, poređenje sa referentnim modelom), svi formati plejlista i 50 000 pesama.
- **Engine** sa pravim kodecima i pravim stream serverima: lokalni ICY radio sa prekidima, lažni Radio Browser i lažni LRCLIB.
- **D-Bus** (tray, MPRIS i obaveštenja) preko privremene D-Bus sesije, lažnog panela i pravog `gdbus` klijenta. Testovi nikad ne diraju tvoju pravu D-Bus sesiju.
- **Prozor:** svaka tema, Plugin Manager, svi ugrađeni pluginovi, jedna instanca i provera da nijedna prečica nije dodeljena dvaput.
- **Kompatibilnost:** podešavanja, sesija, keš tagova, omiljene stanice i keš tekstova koje je napisala Python verzija 1.x čitaju se bez izmena.
- **Paket:** `makepkg check()` pokreće ceo `ctest`.

---

## Prelazak na C++ / Qt6

Aplikacija je u četiri faze prevedena sa Pythona/PyQt6 na čist C++20 i Qt6 (Qt Widgets): jezgro,
glavni prozor, desktop integracije i na kraju pluginovi. Verzija 2.0.0 je prva bez Pythona. Svi
fajlovi sa podacima ostali su isti, pa prelazak sa 1.x ne traži ništa. Jedina razlika za korisnika:
**Python pluginovi iz 1.x više ne rade** (Plugin Manager ih prikazuje kao „Incompatible“ sa
objašnjenjem); pluginovi se sada pišu u C++-u (vidi [Pisanje plugina](#pisanje-plugina)). Šta je
prevedeno u kojoj fazi i namerne razlike su u [`docs/cpp-port.md`](docs/cpp-port.md).

## Arhitektura

```
cpp/
├── engine/         engine.{h,cpp} (komande, worker nit, audio callback), decoder.{h,cpp} (FFmpeg, ICY),
│                   equalizer.{h,cpp}, ring_buffer.h, miniaudio_impl.c
├── metadata/       tag_reader.cpp (TagLib), cover_reader.cpp (FFmpeg)
├── core/           jezgro bez prozora (QtCore): 
│   ├── app/        logging (rotacija logova), single_instance (jedna instanca, daljinske komande)
│   ├── library/    folder_scan, scan_job, tag_data, library_database (SQLite), metadata_service, library_search
│   ├── model/      track (fajl ili stream, metapodaci), formats
│   ├── playback/   audio_engine (NativeAudioEngine), controller, queue, playlist_player, player_api, equalizer_curve
│   ├── playlist/   playlist, manager (tabovi), entry, commands, history, changes, sorting, search, availability
│   │   └── serializers/  m3u, pls, awpl, base, io
│   ├── session/    session_store
│   ├── settings/   paths (XDG), config (verzionisana konfiguracija + migracije), plugin_settings
│   └── util/       atomic_write, time_format, natural_sort, log
├── gui/            main_window, icons (SVG bojene po temi), equalizer, error_guard (neuhvaćene greške)
│   ├── dialogs/    playlist_dialogs, plugin_manager_dialog, preferences_dialog, shortcuts_dialog, track_info_dialog
│   ├── player/     player_bar, seek_slider, volume_control, track_text, up_next_panel, cover_art
│   ├── playlist/   playlist_area (tabovi + prikaz + pretraga), playlist_tab_bar, playlist_model, playlist_filter,
│   │               playlist_search, playlist_view, playlist_mime
│   ├── themes/     colors (kontrast, mešanje), theme (tokeni, JSON, pravila čitljivosti), palette, theme_manager
│   ├── tray/       tray (zajednički deo, Qt-ova ikona), sni_tray (StatusNotifierItem + dbusmenu)
│   ├── integration/ mpris, notifications
│   ├── plugins/    manifest (plugin.json), plugin_context (PluginContext), plugin_manager
│   └── widgets/    elided_label
├── plugin_api/     audiowave/plugin_api.h — javni API za pluginove (samo zaglavlje)
├── plugins/builtin/ gamepad/, lyrics/, radio-finder/, sleep-timer/, theme-creator/, desktop/ (mpris i
│                   notifications), builtin_plugins.cpp; svaki ima plugin.json kao i korisnički pluginovi
├── app/            gui_main.cpp (audiowave), cli_main.cpp (audiowave-cli)
├── tests/          Catch2 (engine), core/ i gui/ (QtTest), gui/plugins/ (testni .so pluginovi)
└── third_party/    miniaudio.h (v0.11.22)
resources/          audiowave.svg, icons/*.svg, themes/ (10 tema i base.qss); ugrađuju se u program
data/               audiowave.desktop
packaging/arch/     PKGBUILD, make-source.sh
examples/plugins/   now-playing-file/ (primer plugina u C++-u, sa sopstvenim CMakeLists.txt)
```

**Niti u engine-u.** GUI nit poziva samo neblokirajuće metode koje stavljaju komandu u red. Jedna radna nit izvršava komande, dekodira FFmpeg-om i puni lock-free ring buffer. Audio callback samo čita iz buffera i primenjuje jačinu sa glatkim prelazom: ne zaključava, ne alocira i ne poziva ostatak programa. Rezultati se vraćaju kao događaji, koje `PlaybackController` prazni QTimer-om (33 ms dok nešto svira, 250 ms u mirovanju) i pretvara u Qt signale.

**`request_id`.** Svaki `open` dobija jedinstven ID. Događaji starih zahteva se ignorišu. Novi `open` ili `stop` prekida otvaranje koje visi (npr. stream koji ne odgovara) za nekoliko milisekundi.

### Plejliste i Undo/Redo

**Bez prozora.** `core/playlist` koristi samo QtCore i testira se bez QApplication-a. Promene se objavljuju signalom sa nizom `PlaylistChange` operacija. Qt model se samo pretplaćuje na njih.

**`PlaylistEntry` i `entryId`.** Ista pesma može biti u plejlisti više puta. Zato se selekcija, premeštanje, Undo i „trenutno svira“ vezuju za `entryId` jednog pojavljivanja, a ne za putanju ili indeks. ID je jedinstven unutar plejliste i nikad se ne koristi ponovo.

**Undo/Redo (Command pattern).** Svaka izmena je komanda koja zna kojoj plejlisti pripada. Komanda čuva samo ono što joj treba za poništavanje, ne kopiju cele plejliste:

| Komanda | Šta čuva |
|---|---|
| `InsertEntries` | indeks i dodate unose |
| `RemoveEntries` | parove (originalni indeks, unos) |
| `MoveEntries` | odredište „ispred unosa X“ i originalne indekse premeštenih |
| `ReorderEntries` (sort, shuffle, reverse) | prethodni redosled ID-jeva |
| `ClearPlaylist` | listu unosa (reference, ne kopije pesama) |

- **Istorija:** svaka plejlista ima svoju istoriju, podrazumevano ograničenu na 500 koraka.
- **Spajanje koraka:** dodavanja iz istog skeniranja (isti `mergeKey`) spajaju se u jedan korak, pa jedan Ctrl+Z poništava ceo uvezeni folder.
- **Neizvršene komande:** komanda koja ništa ne menja (npr. premeštanje na isto mesto) ne ulazi u istoriju.
- **Nesačuvane izmene:** plejlista je „izmenjena“ dok se istorijom ne vrati tačno u sačuvano stanje ili dok se ne preimenuje.

**Promene za prikaz.** Posle svake komande, undo i redo, plejlista emituje niz operacija (`RowsInserted`, `RowsRemoved`, `LayoutChanged`) koje važe redom. Zajedno sa njima šalje i selekciju koju treba vratiti. Qt model tako ažurira samo izmenjene redove, bez resetovanja prikaza i gubitka skrola.

### Prikaz i reprodukcija

- **Model/View.** `PlaylistModel` drži svoju kopiju redova i menja je samo na osnovu promena koje plejlista emituje (begin/endInsertRows, begin/endRemoveRows, layoutChanged), bez resetovanja prikaza. Nijedan red nema svoj widget, pa i desetine hiljada pesama ostaju brze.
- **View ne menja plejlistu.** `PlaylistView` samo javlja namere (premesti, dodaj, ukloni, pusti), a prozor ih izvršava kroz komande. Zato je i prevlačenje poništivo.
- **Pravilo spuštanja.** Gornja polovina reda znači „ispred ovog“, donja „iza ovog“, a ispod poslednjeg reda „na kraj“. Isto pravilo koristi i Qt linija pozicije, pa se crtež i rezultat uvek poklapaju.
- **Prevlačenje iz plejliste** nosi samo ID-jeve unosa, ne i putanje fajlova. Zato prevlačenje u file manager nikad ne pomera prave muzičke fajlove.
- **Dodavanje.** `ScanJob` pronalazi fajlove u pozadinskoj niti i šalje ih u serijama. Serije se ubacuju ispred istog unosa i spajaju u jedan Undo korak. Redosled: u svakom folderu prvo fajlovi, pa podfolderi, oba prirodno sortirana („2“ pre „10“). Skriveni fajlovi se preskaču, a petlje simboličkih veza se prepoznaju.
- **Reprodukcija.** `PlaybackQueue` pamti plejlistu i unos koji svira. Promena prikazane plejliste ne prekida muziku. Ako se trenutna pesma ukloni, sledeća je ona koja je zauzela njeno mesto. `PlaylistPlayer` prelazi na sledeću pesmu, preskače neispravne i staje ako nijedna ne može da se pusti.

### Ekvilajzer

- **U C++ engine-u** (`cpp/engine/equalizer.cpp`): 10 peaking filtera po RBJ formulama (Q = √2, jedna oktava), u transponovanoj direktnoj formi II, posle čitanja iz prstena a pre jačine, u audio callback-u. Opsezi iznad Nyquist-a (16 kHz na 22,05 kHz) se preskaču.
- **Bez zaključavanja:** koeficijenti se računaju u niti koja menja podešavanje i predaju callback-u kroz trostruki bafer (`TripleBuffer`): pisac nikad ne čeka čitaoca, a čitalac uvek dobija celu, najnoviju vrednost. Test sa 200 000 predaja između dve niti i ThreadSanitizer to proveravaju.
- **Bez pucketanja:** pri svakoj izmeni stari i novi filteri rade jedan period (~10 ms) paralelno i pretapaju se; uključivanje i isključivanje se takođe pretapa, a preamp ide rampom. Test menja ekvilajzer svakih 0,1 s (i skokom sa +12 na −12 dB) i proverava da nema skoka u signalu.
- **Kriva i „Prevent clipping“** računaju se u jezgru (`cpp/core/playback/equalizer_curve.cpp`) istim formulama; test ih poredi sa engine-om.

### Zvuk: ReplayGain, crossfade, ExtraStereo, nivo

Redosled obrade: dekoder → ReplayGain (po pesmi) → crossfade → prsten → ekvilajzer → ExtraStereo → merač nivoa → jačina → zvučna kartica.

- **ReplayGain** se primenjuje u radnoj niti engine-a, pre prstena, pa svaka pesma ima svoju vrednost i na gapless/crossfade prelazu. Promena podešavanja se čuje posle zvuka koji je već u baferu (~0,5 s), uz rampu bez pucketanja. Vrednosti čita dekoder (FFmpeg metapodaci: Vorbis komentari, ID3v2 TXXX, APE, MP4; Opus R128 se preračunava na −18 LUFS). „Auto“ režim razrešava jezgro: album, osim u shuffle-u.
- **Crossfade** (`cpp/engine/engine.cpp`): kad do kraja pesme ostane koliko traje preklapanje, engine otvara sledeću i meša obe pre upisa u prsten (`dsp.h`, sin/cos krive). Sledeća pesma „počinje“ na početku preklapanja (događaji kao kod gapless prelaza). Pesma kraća od dva preklapanja se pretapa najviše preko svoje druge polovine. Premotavanje u toku preklapanja ga prekida. `PlaylistPlayer` za svaku sledeću pesmu javlja da li sme da se preklopi (ne za isti album, ni za radio).
- **Ručna promena pesme** (ako je uključena): nova pesma se prvo otvori, stara se vrati tačno na ono što se čulo, pa se jedna pretapa u drugu.
- **ExtraStereo:** mid/side obrada u audio callback-u; širina iznad 100 % se skalira sa 2/(1+širina), pa uobičajena muzika zadržava jačinu.
- **Merač nivoa:** callback pamti najveći uzorak (pre jačine zvuka) do sledećeg čitanja, bez zaključavanja. Na tome radi puls progress bara.
- **Talas pesme** (`cpp/core/playback/waveform.cpp`): fajl se u pozadinskoj niti niskog prioriteta dekodira na 11 025 Hz, za ~20 ms delove se pamte vrh i RMS i svode na 1024 vrednosti. Delimični rezultati stižu na svakih ~10 %, pa se talas iscrtava dok se analiza radi. Rezultat ide u `~/.cache/audiowave-next/waveforms/` (ključ: putanja, veličina, vreme izmene), pa je drugi put odmah tu. Nova pesma prekida analizu prethodne.

### Tabovi i red reprodukcije

- **`PlaylistManager`** drži otvorene plejliste, njihov redosled i aktivnu. Aktivna je samo ona koja je prikazana i ne utiče na reprodukciju.
- **`PlaylistArea`** sinhronizuje traku tabova sa menadžerom u oba smera. Koristi jedan prikaz liste kome se menja model, a za svaki tab pamti selekciju, trenutni red i skrol.
- **`PlaybackQueue`** odlučuje šta sledi, ovim redom:
  1. Up Next red, koji može sadržati pesme iz bilo koje plejliste; posle pesme iz reda nastavlja se iz njene plejliste;
  2. Repeat Track (samo za automatski prelaz; ručni Next ide dalje);
  3. plejlista koja svira, po živom redosledu ili po shuffle nizu;
  4. Repeat Playlist (u shuffle-u sa novim nasumičnim nizom).

  Shuffle niz čuva već puštene pesme i redosled preostalih, a nove pesme ubacuje na nasumična mesta. Prethodna pesma u shuffle-u dolazi iz istorije puštanja.
- **Gapless:** `PlaylistPlayer` posle početka svake pesme prijavljuje sledeću engine-u (`enqueueNext`). Na svaku promenu reda ili plejliste proverava da li se „sledeća“ promenila i po potrebi je zamenjuje. Engine prelazi bez ponovnog otvaranja i bez pauze, što test sa pravim engine-om proverava.

### Metapodaci

**`MetadataService`** obrađuje pesme u serijama od 64. Najviše dve serije su istovremeno u obradi, pa nova pesma u prikazanoj plejlisti brzo dolazi na red. Za svaku seriju:

1. `stat` pronalazi nepostojeće fajlove;
2. SQLite keš vraća podatke za nepromenjene fajlove;
3. ostali fajlovi se čitaju TagLib-om, paralelno u više niti, pa se upisuju u keš;
4. rezultat se u GUI niti upisuje u sve `Track` objekte sa istom putanjom, a prikaz se osvežava grupisano (najviše jednom na 150 ms).

Prazni tagovi ne brišu postojeće vrednosti (npr. naslov iz plejliste). Keš pamti i fajlove koji nisu mogli da se pročitaju, da se ne bi čitali pri svakom pokretanju. Oštećen `library.db` se sklanja u stranu i pravi se nov.

### Pretraga

- **Filter po tabu:** svaki tab ima `PlaylistModel` i iznad njega `PlaylistFilterModel` (QSortFilterProxyModel). Prikaz uvek radi kroz filter.
- **Kako filter proverava pesmu:** pitanje „da li red odgovara“ je jedna provera podniza nad keširanim, presavijenim tekstom pesme (`SearchIndex`). Keš se briše samo za pesme čiji se metapodaci promene.
- **Dinamičko filtriranje:** nove pesme koje odgovaraju upitu odmah se pojavljuju.
- **Pozicije u filtriranom prikazu:** sve se računa kroz `beforeIdForViewRow`. Ciljni red prikaza pretvara se u „ispred unosa X“ u plejlisti, a ispod poslednjeg vidljivog reda to je unos odmah posle njega. Zato premeštanje nikad ne prebacuje pesme preko skrivenih na pogrešno mesto.
- **Biblioteka:** upit se prevodi u SQL nad `library.db`, sa istim preslovljavanjem (funkcija registrovana u SQLite-u) i zaštitom specijalnih znakova `%` i `_`. Izvršava se u pozadinskoj niti, a rezultati starijih upita se odbacuju.

### Biblioteka

- **Folderi** su u `config.json` (`library.folders`). `LibraryService` (`cpp/core/library/library_service.cpp`) u jednoj pozadinskoj niti niskog prioriteta pronađe sve audio fajlove (isti obilazak kao dodavanje foldera), za nepromenjene fajlove (veličina i vreme izmene) uzme tagove iz `library.db`, a čita samo nove i izmenjene. Fajlovi koji su nestali iz foldera brišu se iz keša, osim kad folder nije dostupan (isključen disk ne briše biblioteku). Novo skeniranje prekida staro.
- **Katalog** (`library_catalog.cpp`) se pravi iz zapisa keša u folderima (`rowsUnder`: opseg po primarnom ključu, bez nove tabele, pa je `library.db` i dalje iste šeme). Album = naziv + izvođač albuma, a bez izvođača albuma naziv + folder (podfolderi „CD1“, „Disc 2“ pripadaju folderu albuma); bez naziva — ime foldera. Kompilacija (bez izvođača albuma, više izvođača pesama) je „Various Artists“ i vidi se i kod svakog izvođača. Grupisanje ne razlikuje velika slova i dijakritike; „The“ se pri ređanju preskače.
- **Katalog je nepromenljiv** (`std::shared_ptr<const LibraryCatalog>`): pozadinska nit napravi nov, a prikaz samo zameni pokazivač.
- **Prikaz** (`cpp/gui/library/library_view.cpp`): mreža albuma je `QListView` u režimu ikona sa ujednačenim veličinama i crtanjem kartica u delegatu, pa i hiljade albuma idu glatko. Omoti se učitavaju tek kad se kartica iscrta (poseban `CoverLoader`, 600 omota u memoriji); album bez omota dobija boju iz naziva i početno slovo.
- **Puštanje:** plejlista „Library“ dobija pesme albuma (zamena sadržaja je jedan Undo korak) i reprodukcija kreće; „Play Next“ ubacuje pesme iza one koja svira i stavlja ih u red; „Add to Playlist“ ide u prikazanu plejlistu. Pesme nose tagove iz biblioteke, pa se fajlovi ne čitaju ponovo.

### Teme

Tema je JSON sa 13 osnovnih tokena boja:

| Token | Gde se koristi |
|---|---|
| `window` | pozadina prozora, trake menija, statusne trake |
| `surface`, `surface_alt` | liste (naizmenični redovi), polja za unos |
| `raised` | plejer, zaglavlja kolona, meniji, dugmad |
| `border` | ivice i razdvajači |
| `text`, `text_muted` | osnovni i sporedni tekst; ikone |
| `accent` | progress bar, klizač jačine, fokus, aktivan tab |
| `selection`, `selection_text` | selektovani redovi i stavke menija |
| `error`, `warning`, `success` | poruke i stanja |

Izvedeni tokeni (mogu se zadati i ručno): `hover`, `pressed`, `accent_soft` (uključena dugmad Shuffle/Repeat, Play), `text_disabled`, `groove`, `scrollbar`, `scrollbar_hover`, `tooltip`, `playing`, `selection_inactive`.

Primer sopstvene teme (`~/.local/share/audiowave-next/themes/violet-nord.json`):

```json
{
  "schema": 1,
  "id": "violet-nord",
  "name": "Violet Nord",
  "base": "nord",
  "colors": { "accent": "#b48ead", "playing": "#d8b4d0" }
}
```

Isto se može napraviti i bez pisanja JSON-a, u Plugins → Theme Creator…: počinje se od bilo koje teme, izmene se odmah vide u celom prozoru (Cancel vraća staru temu), a lista „Readability“ pokazuje parove boja ispod pravila čitljivosti, sa dugmetom koje ih pomeri tek toliko da prođu. Sačuvana tema je običan JSON u folderu tema.

Bez `base` moraju se zadati svih 13 osnovnih tokena. Opcioni su i `"dark": true/false` (inače se određuje iz pozadine) i `"radius"` (zaobljenje ivica u pikselima, 0–12).

**Primena teme.** `ThemeManager` upisuje desetak malih SVG ikona u bojama teme (strelice, kvačice, × na tabu), jer ih stylesheet koristi kao fajlove. Zatim postavlja QPalette i stylesheet na celu aplikaciju, pa Qt sam ponovo iscrta sve prozore. Na kraju javlja promenu, da prozor ponovo oboji ikone akcija. Redovi plejliste namerno nemaju `::item` pravila u stylesheet-u: boje dolaze iz palete, pa je crtanje liste od 50 000 pesama jednako brzo kao bez teme (izmereno: ~10 ms po kadru u oba slučaja).

### Pluginovi

- **`PluginManager`** pronalazi ugrađene pluginove (prevedeni u program; `plugin.json` je u resursima) i korisničke u `~/.local/share/audiowave-next/plugins/<id>/`, čita `plugin.json`, proverava verziju API-ja i duplikate id-jeva, pa uključuje one koje je korisnik izabrao (`config.json` → `plugins.enabled` / `plugins.disabled`). Pluginovi se pokreću tek kad je prozor prikazan, pa spor plugin ne usporava otvaranje plejera. Plugin kome treba više od 200 ms dobija upozorenje u logu.
- **Učitavanje:** korisnički plugin je deljena biblioteka (`.so`) koju učitava `QPluginLoader`. Pri isključivanju se biblioteka izbacuje iz memorije (posle brisanja svih njenih objekata), a svako uključivanje je učitava iz sopstvene privremene kopije (`.<ime>.so.load-…`, briše se odmah), pa Reload uvek dobija novu verziju — i kad stara ostane u memoriji (GCC-ovi „unique“ simboli, keš Qt-a po imenu fajla). Primer plugina se gradi sa `-fno-gnu-unique`, da bi se stvarno izbacio iz memorije. Biblioteka zavisi samo od Qt-a i zaglavlja `plugin_api.h` (apstraktni interfejsi), ne od simbola aplikacije.
- **`PluginContext`** beleži sve što plugin registruje: stavke menija, podmenije, panele, prečice, pretplate na događaje, tajmere i druge QObject-e čiji je roditelj `ctx.qobject()`. Isključivanje sve to uklanja obrnutim redom, čak i kad plugin padne u `activate()` na pola posla.
- **Izolacija grešaka:** svaki povratni poziv kroz kontekst (meni, događaji, tajmeri, `ctx.guard()`) hvata izuzetke. Greška se upisuje u log i u Plugin Manager, a ne propada u Qt petlju.
- **Bezbednost:** plugin radi u istom procesu i sa istim pravima kao plejer. Polje `permissions` u `plugin.json` je zato samo izjava autora koja se prikazuje korisniku, a ne zaštita. Zato su tvoji pluginovi isključeni dok ih ne uključiš, uz upozorenje.

### Internet radio

- **Engine.** `Decoder::poll_stream_title()` čita poslednji ICY paket (`icy_metadata_packet` FFmpeg HTTP protokola) i Ogg/Opus izmene tagova. Worker ga poziva posle svakog punjenja bafera. Naslov se zapisuje sa pozicijom u baferu i šalje kao `STREAM_TITLE` događaj tek kad audio callback potroši taj deo. Ime stanice (`icy-name`) ide u `TrackTags.station`. Tekst koji nije ispravan UTF-8 tumači se kao Windows-1252, pa prikaz nikad ne dobija neispravan tekst.
- **Reconnect.** Za stream bez trajanja, EOF ili greška čitanja ne završavaju pesmu. Engine zatvara dekoder i posle pauze (1 s, pa dvostruko, najviše 15 s) otvara isti URL. Pokušaji ne blokiraju komande: novi Open, Stop ili izlaz ih prekidaju odmah. Za to vreme stanje ostaje Playing, a događaj `RECONNECTING` (pokušaj N, 0 = uspelo) ide do statusne trake. Broj pokušaja i pauze su u `EngineConfig`.
- **Testovi.** `cpp/tests/gui/icy_support.h` je mali Shoutcast server: MP3 bez kraja, `icy-metaint` blokovi, prekid veze i odbijanje (503) na komandu. Testovi proveravaju naslove (i u cp1252), oporavak posle prekida, odustajanje posle N pokušaja i trenutni Stop. Prolaze i sa engine-om izgrađenim pod ThreadSanitizer-om, bez upozorenja. Lažni Radio Browser u `test_radio_finder.cpp` vraća isti JSON kao pravi. Jedan test ide od pretrage u panelu do naslova pesme u plejeru, sa pravim engine-om.

### Desktop i stabilnost

- **Jedna instanca.** Pri pokretanju aplikacija prvo pokuša da se javi već pokrenutoj, preko lokalnog soketa u `$XDG_RUNTIME_DIR` (dostupan samo tom korisniku). Ako ona odgovori, predaje joj fajlove ili komandu (`--next`, `--play-pause`…) i završava se za ~0,2 s. Tako „Open with“ iz file manager-a i dvoklik na pesmu ne otvaraju drugi plejer koji bi pisao istu sesiju. Mrtav soket srušene instance se prepoznaje i uklanja.
- **MPRIS** (plugin `mpris`) izlaže `org.mpris.MediaPlayer2` i `…Player` preko QtDBus adaptora. Promene se javljaju signalom `PropertiesChanged`, i to samo za svojstva koja su se stvarno promenila. Tipovi prate specifikaciju (`mpris:length` je int64 u mikrosekundama, `xesam:artist` je niz stringova, `trackid` je object path), što test proverava pravim `gdbus` klijentom.
- **Tray ikona** (`cpp/gui/tray/sni_tray.h`) je sopstvena StatusNotifierItem implementacija (KDE Plasma, GNOME sa AppIndicator dodatkom, Waybar…), jer Qt-ova `QSystemTrayIcon` na Linuxu odbacuje poziv `Scroll`, pa točkić miša nad ikonom ne bi radio ([QTBUG-123859](https://bugreports.qt.io/browse/QTBUG-123859)). Meni se izvozi preko `com.canonical.dbusmenu` iz istog `QMenu`-a, pa stavke uvek prate stanje plejera. Ikona, tooltip i meni idu direktno preko QtDBus-a (`QDBusVirtualObject` i sopstveni tipovi za `a(iiay)` i dbusmenu strukture). Kad StatusNotifierItem nije dostupan (nema panela koji ga podržava ili nema D-Bus-a), koristi se Qt-ova ikona; `AUDIOWAVE_TRAY=qt` je bira uvek. Testovi pokreću privremeni `dbus-daemon` sa lažnim panelom (watcher, obaveštenja) i proveravaju prijavu, tooltip, klikove, točkić, meni i restart panela.
- **Neuhvaćene greške.** Izuzetak koji izađe iz obrade Qt događaja (slot, tajmer, klik) bi inače oborio program. `GuardedApplication` (`cpp/gui/error_guard.h`) ga umesto toga upisuje u log i prikazuje jedno nemodalno obaveštenje po grešci, a muzika ide dalje.
- **Mirovanje.** Kad ništa ne svira, worker nit engine-a spava dok ne stigne komanda (umesto da se budi na 10 ms). Posle 3 s tišine se zaustavlja i audio uređaj, a kontroler prazni red ređe. Proces se tada budi ~4 puta u sekundi umesto ~230, a zvučni server (PipeWire) nema šta da radi.

## Formati plejlista

| Format | Ekstenzija | Napomena |
|---|---|---|
| M3U8 | `.m3u8` | primarni format; `#EXTINF` i `#PLAYLIST`, relativne putanje kad je pesma u folderu plejliste (ili ispod), inače apsolutne |
| M3U | `.m3u` | čita i stare fajlove u cp1250 (č/ć/š/ž/đ), piše UTF-8 |
| PLS | `.pls` | verzija 2 |
| interni JSON | `.awpl` | verzionisana šema sa migracijama; čuva album, žanr, broj numere, godinu… |

Za reprodukciju je u M3U8 dovoljna linija sa lokacijom, pa fajlovi ostaju kompatibilni sa drugim plejerima. Čuvanje je atomično.

## Pisanje plugina

Plugin je deljena biblioteka napisana u C++-u (Qt6) protiv zaglavlja `<audiowave/plugin_api.h>`
(paket ga instalira u `/usr/include/audiowave-next/`). U folderu
`~/.local/share/audiowave-next/plugins/<id>/` stoje dva fajla: `plugin.json` i biblioteka.

`plugin.json`:

```json
{
  "schema": 1,
  "id": "now-playing-file",
  "name": "Now Playing to File",
  "version": "2.0.0",
  "api": 2,
  "entry": "now-playing-file.so",
  "description": "Writes the playing track to a text file.",
  "author": "Ime Prezime",
  "permissions": ["playback"]
}
```

`now_playing_file.cpp`:

```cpp
#include <QFile>
#include <QObject>
#include <audiowave/plugin_api.h>

using namespace aw::plugin;

class NowPlayingFile : public Plugin {
public:
    void activate(Context& ctx) override {
        ctx_ = &ctx;
        path_ = ctx.dataDir() + QStringLiteral("/now-playing.txt");
        ctx.onTrackChanged([this](const std::optional<Track>& track) { write(track); });
        ctx.onStateChanged([this](const QString& state) {
            write(state != QStringLiteral("stopped") ? ctx_->player().current() : std::nullopt);
        });
        ctx.addAction(QStringLiteral("Show Now Playing File"), [this] { ctx_->showStatus(path_); });
    }

private:
    void write(const std::optional<Track>& track) {
        QFile file(path_);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) throw PluginError(file.errorString());
        if (track) file.write((track->artist.isEmpty() ? track->title : track->artist + QStringLiteral(" — ") + track->title).toUtf8());
    }
    Context* ctx_ = nullptr;
    QString path_;
};

// Ulazna tačka biblioteke (Qt plugin).
class Factory : public QObject, public PluginFactory {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID AudioWavePluginFactory_iid)
    Q_INTERFACES(aw::plugin::PluginFactory)
public:
    Plugin* create() override { return new NowPlayingFile; }
};

#include "now_playing_file.moc"
```

Izgradnja i instalacija (ceo primer, sa `CMakeLists.txt`, je u `examples/plugins/now-playing-file/`;
paket ga instalira u `/usr/share/doc/audiowave-next/examples/`):

```bash
cd examples/plugins/now-playing-file
cmake -B build -G Ninja && cmake --build build
mkdir -p ~/.local/share/audiowave-next/plugins/now-playing-file
install -m644 plugin.json build/now-playing-file.so ~/.local/share/audiowave-next/plugins/now-playing-file/
```

Zatim Plugins → Plugin Manager → Rescan, pa uključi plugin. Posle izmene koda ponovo izgradi, instaliraj
(`install` zamenjuje fajl, pa plejer koji radi ne strada) i klikni Reload. Test proverava da primer radi.

**`plugin.json`:**
- `id`: 2–48 znakova, a-z, 0-9 i `-`.
- `entry`: ime biblioteke u folderu plugina, npr. `my-plugin.so`.
- `api`: mora biti `2` (API 1 je bio Python API verzije 1.x).
- `permissions` (izbor): `playback`, `playlists`, `network`, `notifications`, `filesystem`, `appearance`, `input`.

**`Context` (ctx):**

| Šta | Opis |
|---|---|
| `ctx.player()` | `state()` ("stopped"/"opening"/"playing"/"paused"), `current()` (Track), `format()` (Format: kodek, frekvencija, kanali, bitrate, ime stanice, opis), `streamTitle()` (pesma sa radija), `positionMs()`, `durationMs()`, `seekable()`, `shuffle()`/`setShuffle()`, `repeat()`/`setRepeat()` ("off"/"playlist"/"track"), `volume()`/`setVolume()`, `muted()`/`setMuted()`, `play()`, `pause()`, `togglePlayPause()`, `stop()`, `next()`, `previous()`, `seek(ms)`, `stopAfterCurrent()`/`setStopAfterCurrent()` |
| `ctx.playlists()` | `names()`, `activeName()`, `add(tracks, playlist = {}, play = false)`: dodaje na kraj prikazane ili imenovane plejliste (nepostojeća se pravi). Može da se poništi sa Ctrl+Z. `play(track, playlist = {})`: pušta, a ako plejlista već ima isti URI, pušta postojeću stavku. |
| `ctx.themes()` | `list()` (ThemeInfo), `selectedId()`, `document(id)` (JSON opis teme), `check(document)` → (ThemeInfo sa svim bojama, lista ContrastProblem), `preview(document)` / `endPreview()` (pregled bez čuvanja; završava se i sam kad se plugin isključi), `save(document)`, `apply(id)`, `deleteTheme(id)`, `requiredTokens()`, `optionalTokens()`, `describe(token)` |
| `ctx.ui()` | upravljanje bez miša: `moveCursor(delta)`, `playSelected()`, `showPlaying()`, `switchPlaylist(delta)`, `showWindow()`, `windowActive()` |
| `ctx.onTrackChanged(cb)` … | i `onTrackUpdated`, `onStateChanged`, `onStreamTitleChanged`, `onSeeked`, `onVolumeChanged`, `onModesChanged`, `onThemeChanged`; vraćaju funkciju za odjavu |
| `ctx.addAction(text, cb, options)` | stavka u meniju Plugins; `ActionOptions`: `shortcut`, `checkable`, `icon`, `menu`. Prečica koja je već zauzeta se ne dodeljuje (upozorenje u logu). |
| `ctx.addMenu(title, icon)` | podmeni u meniju Plugins |
| `ctx.addPanel(title, widget, options)` | panel u prozoru, sa stavkom (i prečicom) za prikaz u meniju Plugins; `PanelOptions`: `area` ("left"/"right"/"bottom"), `visible`, `shortcut`, `icon` |
| `ctx.showStatus(text)` | poruka u statusnoj traci |
| `ctx.settings()` | `value`/`setValue`/`boolValue`/`intValue`/`stringValue`… nad JSON-om u `~/.config/audiowave-next/plugins/<id>.json` (čuva se sam) |
| `ctx.dataDir()` | folder samo za ovaj plugin |
| `ctx.qobject()` | roditelj za QTimer, QNetworkAccessManager…; sve se gasi sa pluginom |
| `ctx.guard(cb)`, `ctx.singleShot(ms, cb)` | povratni poziv sa hvatanjem grešaka (npr. za `QObject::connect`); tajmer koji se poništava pri isključivanju |
| `ctx.trackDragData(tracks)` | sadržaj za `QDrag`: pesme ili stanice koje se prevlače u plejlistu ili na tab, sa naslovom |
| `ctx.window()`, `ctx.icon(name)`, `ctx.color(token)`, `ctx.theme()` | roditelj za dijaloge, ikone i boje aktivne teme |
| `ctx.log()` | kategorija logovanja `audiowave.plugin.<id>` (`qCWarning(ctx.log()) << …`) |
| `ctx.id()`, `ctx.name()`, `ctx.version()` | podaci iz `plugin.json` (npr. verzija za User-Agent) |

Plugin može da preklopi i `deactivate()` i `createSettingsWidget(parent)` (uz `hasSettings()` → `true`).
Ovaj drugi daje dugme Settings… u Plugin Manager-u, a izmene treba da važe odmah. Kad plugin ne može da
radi, treba da baci `PluginError(QStringLiteral("poruka za korisnika"))`. Plugin treba da koristi samo
`plugin_api.h`; ostatak programa je unutrašnji i može se menjati.

---

## Poznata ograničenja

- **Pakovanje.** PKGBUILD je proveren tako što su njegovi koraci (`build`, `check`, `package`) izvršeni ručno na Linuxu bez pacman-a. `makepkg` i `namcap` nisu pokrenuti, pa prvi pravi build na Arch-u vredi pogledati. Polje `url` je izostavljeno jer projekat još nema javnu adresu.
- **Pluginovi** nisu izolovani od aplikacije (isti proces, ista prava). Plugin koji zablokira glavnu nit ili se sruši (npr. pristup oslobođenoj memoriji) obara i plejer. Korisnički plugin mora biti preveden za istu glavnu verziju Qt-a (6) i istim kompajlerom/standardnom bibliotekom (GCC ili Clang sa libstdc++); posle većeg ažuriranja Qt-a vredi ga ponovo izgraditi. Pluginovi se instaliraju ručnim kopiranjem foldera. Python pluginovi iz verzije 1.x ne rade.
- **Lyrics** je testiran naspram lažnog LRCLIB servera istog JSON formata (pravi lrclib.net nije bio dostupan iz razvojnog okruženja). Tekst za radio zavisi od toga da li stanica šalje „Izvođač - Naslov“.
- **Tray ikona** je testirana naspram lažnog panela na pravoj D-Bus magistrali (isti pozivi kao Plasma), ali ne na pravom KDE/GNOME panelu. Ako se ikona ponaša čudno, `AUDIOWAVE_TRAY=qt audiowave` vraća Qt-ovu ikonu (bez točkića).
- **Gamepad** je testiran sa simuliranim uređajem koji šalje iste binarne događaje kao jezgro, ne sa pravim kontrolerom. Steam (Steam Input) ume da preuzme kontroler za sebe; tada ga plejer ne vidi dok je Steam pokrenut.
- **Provera na pravom desktopu.** MPRIS i obaveštenja testirani su na pravoj D-Bus sesiji, ali ne na pravom KDE/GNOME-u. Radio Finder je testiran naspram lažnog Radio Browser servera istog formata; pravi api.radio-browser.info iz razvojnog okruženja nije bio dostupan.
- **MPRIS** ne izlaže listu pesama (`TrackList`) ni brzinu reprodukcije. Omot ide samo kao slika iz foldera albuma, ne ugrađena u fajl.
- **Up Next red** i filter taba se ne pamte između pokretanja.
- **Oznaka reda** (npr. „7 [1]“) prikazuje se u koloni #, koja je od 1.2.0 podrazumevano isključena; red se uvek vidi u panelu Up Next (Ctrl+Shift+U).
- **Ekvilajzer, ReplayGain, crossfade i ExtraStereo** provereni su merenjem signala i nivoa izlaza (C++ testovi), ne slušanjem na pravim zvučnicima.
- **ReplayGain** samo čita vrednosti iz fajlova; plejer sam ne računa glasnoću (za to su rsgain, loudgain ili foobar2000). Crossfade ne radi za internet radio, a ni za pesme nepoznatog trajanja (tada je prelaz gapless).
- **Talas pesme** se pravi samo za lokalne fajlove; prvo puštanje dugačkog fajla kratko troši jedno jezgro procesora (u pozadini, niskim prioritetom).
- **Library** ne prati foldere uživo: nove pesme se pojave posle „Rescan“ ili pri sledećem pokretanju. Omot je ugrađena slika ili slika iz foldera albuma; omoti se ne preuzimaju sa interneta. Pretraga u plejlisti sa opsegom „Library“ i dalje pretražuje sve pročitane fajlove (i van muzičkih foldera).
- **Redosled puštanja** prati plejlistu, ne filter.
- **Teme** se primenjuju na Fusion stil. Sistemska tema (KDE/GTK) i automatsko prebacivanje svetla/tamna nisu podržani.
- **Radio:** za HLS stanice (`.m3u8` stream) se ne prikazuje naslov pesme. Ponovno povezivanje važi samo za stanice bez poznatog trajanja.
- **Izlazni uređaj:** isključivanje uređaja u toku rada (USB DAC) se ne detektuje automatski.
- **Mono** fajlovi se puštaju oko 3 dB tiše (FFmpeg downmix), a M3U/PLS čuvaju trajanje u celim sekundama.
- **Sleep Timer** proverava vreme jednom u sekundi.
- **Windows** verzija je za sada proverena prevođenjem celog koda MinGW-w64 kompajlerom i gradnjom Linux varijante bez D-Bus-a; prvu pravu gradnju i pokretanje na Windowsu tek treba proveriti. Na Windowsu nema MPRIS-a/SMTC-a, obaveštenja, media tastera, gamepada ni `audiowave-cli`.
- **Mini Player** na Wayland-u ne bira sam mesto na ekranu ni „uvek iznad“ (to radi kompozitor; za labwc vidi pravilo gore). Senka i zaobljeni uglovi traže kompozitor sa providnošću; bez njega uglovi ostaju tamni.

## Istorija razvoja

0. Engine (miniaudio + FFmpeg, lock-free ring buffer), kontroler, osnovni prozor.
1. Domen plejlista: Track/Entry/Playlist, Undo/Redo komande, M3U8/PLS/JSON.
2. Prikaz plejliste (Model/View), Drag & Drop.
3. Tabovi, red reprodukcije nezavisan od taba, sesija, gapless, Shuffle/Repeat.
4. Asinhrono skeniranje, TagLib, SQLite keš, omot albuma.
5. Pretraga ispod plejliste i u biblioteci.
6. Sistem tema (10 tema).
7. Plugin sistem i Plugin Manager.
8. Internet Radio Finder, ICY StreamTitle, ponovno povezivanje.
9. Poliranje i pakovanje: MPRIS, jedna instanca i komande, hvatanje grešaka, tih rad u mirovanju, profilisanje, prečice (F1), PKGBUILD, `.desktop`, ikona, verzija 1.0.0.
10. Verzija 1.1.0: ikona u sistemskoj traci, Track Info i Station Info, kolone plejliste (širenje, sakrivanje, nove kolone), sortiranje u Radio Finder-u, pluginovi Lyrics, Theme Creator i Gamepad Control.
11. Verzija 1.1.1: sopstvena tray ikona (StatusNotifierItem) sa jačinom na točkić miša.
12. Verzija 1.2.0: ekvilajzer u C++ engine-u, Preferences, kolone po izboru (podrazumevano Artist, Title, Duration), prevlačenje stanica iz Radio Finder-a.
13. Prelazak na C++/Qt6, faza 1: celo jezgro u C++ (`cpp/core`), 207 QtTest slučajeva, `audiowave-cli`; ispravljen smer točkića iznad tray ikone na GTK panelima (Waybar, sfwbar…).
14. Faza 2: glavni prozor u Qt Widgets (plejlista, tabovi, plejer, omot, Up Next, pretraga, teme).
15. Faza 3: tray ikona (StatusNotifierItem direktno preko QtDBus-a), MPRIS, obaveštenja, ekvilajzer, Preferences.
16. Faza 4, verzija 2.0.0: okvir za pluginove u C++-u (`plugin_api.h`, `.so` pluginovi, Reload), svi ugrađeni pluginovi prevedeni (Lyrics, Radio Finder, Sleep Timer, Gamepad, Theme Creator, MPRIS, obaveštenja), PKGBUILD bez Pythona, Python kod uklonjen.
17. 2.0.0-2 (PKGBUILD pkgrel=2): Reload korisničkog plugina radi i na Qt 6.11 (učitavanje iz privremene kopije); testovi ne zavise od računara (sopstveni HOME/XDG, bez `AUDIOWAVE_TRAY*` i Qt tema okruženja, Gamepad ne čita prave kontrolere).
18. Faza 5, verzija 2.1.0: ReplayGain, crossfade (i pretapanje pri ručnoj promeni pesme), ExtraStereo, talas pesme na progress baru (ogledalo, linija, stubići) i puls u ritmu muzike, ReplayGain u Track Info.
19. Faza 6, verzija 2.2.0: Mini Player (ugrađeni plugin, kapsula sa omotom, talasom i dugmadima; pravilo za labwc).
20. Faza 7, verzija 2.3.0: Library — muzički folderi, postepeno skeniranje, albumi (mreža omota), izvođači, žanrovi, stranica albuma, puštanje i dodavanje u plejliste, Preferences → Library.
21. Faza 8, verzija 2.4.0: Windows — gradnja u MSYS2 UCRT64, platformski delovi odvojeni (`BusConnection`, `file_stat`, putanje, named pipe, `.dll` pluginovi), zip i Inno Setup instaler, GitHub Actions.
22. Verzija 0.4.0 (numeracija od sada prati izdanja na GitHub-u, gde je prethodno bilo 0.3.5; interne oznake 2.x iznad su faze razvoja): prva provera na pravom Windowsu 11 — ispravljen pad pri otvaranju zvuka (WASAPI; miniaudio je gasio Qt-ov COM), točkić miša iznad tray ikone na Windowsu (jačina zvuka), ispravljeno pravljenje instalera (MSYS2 je menjao opcije za Inno Setup), uputstvo `packaging/windows/UPUTSTVO.md`.

## Licenca

MIT (vidi `LICENSE`). miniaudio: public domain / MIT-0.
