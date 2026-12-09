# AudioWave

**Modularni desktop audio plejer inspirisan Winampom i AIMP-om**, za Linux (X11 i Wayland) i Windows 10/11: plejliste u tabovima, biblioteka albuma, internet radio sa preko 50 000 stanica, ekvilajzer, gapless i crossfade, tekstovi pesama, teme i pluginovi.

Ceo program je u C++20 i Qt6 (Qt Widgets): audio engine (miniaudio za izlaz, FFmpeg za dekodiranje), TagLib za tagove, SQLite za keš, QtDBus za tray, MPRIS i obaveštenja.

[English](README.md) · [Za programere](docs/DEVELOPMENT.sr.md) · Licenca: [MIT](LICENSE)

> Do verzije 0.4.1 program se zvao **AudioWave Next** (paket i komanda `audiowave-next`). Paket `audiowave` ga zamenjuje, a tvoja podešavanja, plejliste, biblioteka i pluginovi ostaju gde su bili (u `audiowave-next` folderima, v. [Gde se čuvaju podaci](#gde-se-čuvaju-podaci-xdg)). Stara Python verzija (0.3.x) je u istoriji repozitorijuma.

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

### AUR (preporučeno)

```bash
yay -S audiowave        # poslednje izdanje
yay -S audiowave-git    # poslednji main
```

(`paru` radi isto.) PKGBUILD-ovi su u [`packaging/aur/`](packaging/aur/).

### Paket iz izvornog koda

```bash
cd AudioWave/packaging/arch
./make-source.sh     # pravi izvornu arhivu iz projekta
makepkg -si          # gradi, pokreće sve testove i instalira paket
```

Paket instalira `audiowave` (i `audiowave-cli`, plejer u terminalu) u `/usr/bin`, ikonu, `.desktop` fajl (meni aplikacija, „Open with“ za audio fajlove i plejliste), zaglavlje za pisanje pluginova (`/usr/include/audiowave/audiowave/plugin_api.h`), licencu, README i primer plugina. Bez testova: `makepkg -si --nocheck`. Uklanjanje: `sudo pacman -R audiowave`. Tvoja podešavanja, sesija i omiljene stanice ostaju u home folderu.

### Iz izvora, za razvoj

```bash
sudo pacman -S --needed base-devel cmake ninja pkgconf ffmpeg taglib sqlite qt6-base qt6-svg \
    catch2 dbus glib2            # poslednja tri samo za testove

cd AudioWave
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
   cd /c/src/audiowave-0.4.1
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

## Poznata ograničenja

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

Testovi, arhitektura i pisanje sopstvenih pluginova: [docs/DEVELOPMENT.sr.md](docs/DEVELOPMENT.sr.md).

## Licenca

[MIT](LICENSE) © 2026 Alen. miniaudio (`cpp/third_party/`): public domain / MIT-0.
