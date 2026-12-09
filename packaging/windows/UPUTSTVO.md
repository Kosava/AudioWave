# AudioWave — Windows instaler, korak po korak

Ovo uputstvo pravi `AudioWave-<verzija>-setup.exe` na Windowsu 10/11.

## Šta treba (jednom)

| Šta | Odakle | Napomena |
|---|---|---|
| Slobodno mesto | — | bar **6 GB** na disku C: (alati ~2,5 GB, gradnja ~1,5 GB) |
| MSYS2 | https://www.msys2.org | instalira se u `C:\msys64` |
| Inno Setup 6 | https://jrsoftware.org/isdl.php | pravi instaler; bez njega dobiješ samo zip |

## 1. Instaliraj MSYS2 i Inno Setup

1. Pokreni `msys2-x86_64-….exe` → Next → Next → Finish (folder `C:\msys64`).
2. Pokreni `innosetup-6.x.x.exe` → sve podrazumevano.

## 2. Otvori pravi terminal

Start meni → ukucaj `UCRT64` → **MSYS2 UCRT64**.
Red u terminalu mora da sadrži `UCRT64` (npr. `keria@kokos UCRT64 ~`).
PowerShell i cmd ne rade za ovo.

## 3. Ažuriraj MSYS2 (samo prvi put)

```
pacman -Syu
```

Ako zatraži zatvaranje prozora: zatvori, ponovo otvori **MSYS2 UCRT64** i ponovo `pacman -Syu`.

## 4. Raspakuj izvorni kod

Raspakuj `audiowave-<verzija>.zip`, npr. u `C:\src`. Dobiješ `C:\src\audiowave-<verzija>\`
(u njemu su `CMakeLists.txt`, `README.md`, `cpp`, `packaging`…).

## 5. Uđi u folder

U MSYS2 se `C:\` piše `/c/`, a umesto `\` ide `/`:

```
cd /c/src/audiowave-0.4.0
```

Provera: `ls` treba da pokaže `CMakeLists.txt  LICENSE  README.md  cpp  packaging …`.

**Savet:** komande kucaj rukom i koristi taster **Tab** za dopunu imena. Kad se lepi iz
chata ili browsera, ponekad se zalepe nevidljivi znakovi (greška `$'\302\226': command not found`);
tada **Ctrl+U** obriše red, pa kucaj ponovo.

## 6. Gradnja i instaler

```
bash packaging/windows/build-msys2.sh
```

Prvi put traje dugo (skida ~1 GB i gradi sve). Skripta redom:
instalira alate → gradi → pokreće testove → pravi paket → zip → instaler.

Brže varijante (posle prve gradnje):

```
bash packaging/windows/build-msys2.sh --no-deps --no-tests
```

## 7. Rezultat

```
dist\
├── AudioWave-<verzija>-windows-x64\      program (audiowave.exe + DLL-ovi)
├── AudioWave-<verzija>-windows-x64.zip   prenosiva verzija
└── AudioWave-<verzija>-setup.exe         INSTALER
```

`setup.exe` se može dati bilo kome: ne traži MSYS2 ni administratorska prava.

## Kad nešto ne radi

| Poruka | Rešenje |
|---|---|
| `bash: command not found` (u PowerShell-u) | Otvori **MSYS2 UCRT64**, ne PowerShell |
| `cd: too many arguments` | Putanja sa `/` umesto `\`, i `/c/` umesto `C:\` |
| `not enough free disk space` | Oslobodi mesto (Disk Cleanup → Clean up system files) |
| `Inno Setup 6 nije pronađen` | Instaliraj Inno Setup, pa `--no-deps --no-tests` |
| program se ne otvara | U MSYS2: `dist/AudioWave-<verzija>-windows-x64/audiowave.exe --log-level DEBUG` i pošalji ispis |

Ceo ispis skripte je u `build-windows.log` (u glavnom folderu projekta).
Log programa: `%LOCALAPPDATA%\audiowave-next\state\logs\audiowave.log`.
