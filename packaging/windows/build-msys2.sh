#!/usr/bin/env bash
# packaging/windows/build-msys2.sh
# Gradi AudioWave za Windows u MSYS2 (okruženje UCRT64) i pravi prenosivu verziju (.zip),
# a ako je instaliran Inno Setup 6, i instaler (.exe).
#
# Pokretanje (iz „MSYS2 UCRT64“ terminala, u folderu sa izvornim kodom):
#     bash packaging/windows/build-msys2.sh            # zavisnosti, gradnja, testovi, paket
#     bash packaging/windows/build-msys2.sh --no-tests # bez testova (brže)
#     bash packaging/windows/build-msys2.sh --no-deps  # bez pacman-a (zavisnosti su već tu)
#
# Sve što se ispiše ide i u build-windows.log (pošalji ga ako nešto ne radi).
# Rezultat: dist/AudioWave-<verzija>-windows-x64/ (folder), .zip pored njega i, sa Inno
# Setup-om, dist/AudioWave-<verzija>-setup.exe.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$ROOT"
LOG="$ROOT/build-windows.log"
exec > >(tee "$LOG") 2>&1

RUN_TESTS=1
INSTALL_DEPS=1
for arg in "$@"; do
    case "$arg" in
        --no-tests) RUN_TESTS=0 ;;
        --no-deps) INSTALL_DEPS=0 ;;
        *) echo "nepoznata opcija: $arg" >&2; exit 2 ;;
    esac
done

step() { printf '\n==== %s ====\n' "$*"; }

if [[ "${MSYSTEM:-}" != "UCRT64" ]]; then
    echo "Pokreni ovo iz terminala „MSYS2 UCRT64“ (sada je MSYSTEM=${MSYSTEM:-nije postavljen})." >&2
    exit 1
fi

step "sistem"
date
uname -a
echo "folder: $ROOT"

if (( INSTALL_DEPS )); then
    step "zavisnosti (pacman)"
    P=mingw-w64-ucrt-x86_64
    pacman -S --needed --noconfirm \
        $P-gcc $P-cmake $P-ninja $P-pkgconf \
        $P-qt6-base $P-qt6-svg $P-qt6-tools \
        $P-ffmpeg $P-taglib $P-sqlite3 $P-catch \
        zip
fi

step "alati"
gcc --version | head -1
cmake --version | head -1
qtpaths6 --qt-version 2>/dev/null || qmake6 -query QT_VERSION
pkg-config --modversion libavformat taglib sqlite3

VERSION="$(sed -n 's/^project(audiowave VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)"
BUILD="$ROOT/build-windows"
NAME="AudioWave-$VERSION-windows-x64"
DIST="$ROOT/dist"
APPDIR="$DIST/$NAME"

step "cmake (verzija $VERSION)"
TESTS=OFF
(( RUN_TESTS )) && TESTS=ON
cmake -S . -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE=Release -DAUDIOWAVE_BUILD_TESTS=$TESTS

step "gradnja"
cmake --build "$BUILD"

if (( RUN_TESTS )); then
    step "testovi"
    # Testovi ne smeju da prekinu pravljenje paketa: rezultat se samo upiše u log.
    if ctest --test-dir "$BUILD" --output-on-failure -j"$(nproc)" --timeout 180; then
        echo "TESTOVI: svi prošli"
    else
        echo "TESTOVI: neki nisu prošli (vidi gore)"
    fi
fi

step "paket: $APPDIR"
rm -rf "$APPDIR"
mkdir -p "$APPDIR"
cp "$BUILD/cpp/gui/audiowave.exe" "$APPDIR/"
strip "$APPDIR/audiowave.exe"

# Qt biblioteke i Qt pluginovi (platforma, stilovi, slike, TLS za radio i tekstove pesama).
DEPLOYQT=""
for candidate in windeployqt6 windeployqt /ucrt64/share/qt6/bin/windeployqt /ucrt64/share/qt6/bin/windeployqt.exe; do
    if command -v "$candidate" >/dev/null 2>&1; then DEPLOYQT="$(command -v "$candidate")"; break; fi
done
if [[ -z "$DEPLOYQT" ]]; then
    echo "windeployqt nije pronađen (paket mingw-w64-ucrt-x86_64-qt6-tools)" >&2
    exit 1
fi
echo "windeployqt: $DEPLOYQT"
"$DEPLOYQT" --release --no-translations --no-system-d3d-compiler --no-opengl-sw \
    --dir "$APPDIR" "$APPDIR/audiowave.exe"

# Ostali DLL-ovi iz MSYS2 (FFmpeg, TagLib, SQLite, GCC runtime…): ldd za program i sve DLL-ove u
# paketu, dok god se pojavljuju novi.
copy_deps() {
    local changed=1
    while (( changed )); do
        changed=0
        while IFS= read -r dll; do
            local base
            base="$(basename "$dll")"
            if [[ ! -e "$APPDIR/$base" ]]; then
                cp "$dll" "$APPDIR/"
                changed=1
            fi
        done < <(find "$APPDIR" -name '*.exe' -o -name '*.dll' | while read -r f; do
                     ldd "$f" 2>/dev/null | awk '{print $3}' | grep -i '^/ucrt64/' || true
                 done | sort -u)
    done
}
copy_deps

cp LICENSE "$APPDIR/LICENSE.txt"
cp README.md "$APPDIR/README.md"
cp packaging/windows/audiowave.ico "$APPDIR/"
echo "DLL-ova u paketu: $(find "$APPDIR" -name '*.dll' | wc -l), veličina: $(du -sh "$APPDIR" | cut -f1)"

step "provera: program se pokreće"
# --version ne otvara prozor; proverava da su svi DLL-ovi tu (bez MSYS2 u PATH-u).
if PATH="/c/Windows/System32:/c/Windows" "$APPDIR/audiowave.exe" --version; then
    echo "PROVERA: ok"
else
    echo "PROVERA: program se ne pokreće bez MSYS2 (nedostaje DLL?)"
fi

step "zip"
rm -f "$DIST/$NAME.zip"
(cd "$DIST" && zip -qr "$NAME.zip" "$NAME")
ls -la "$DIST/$NAME.zip"

step "instaler (Inno Setup)"
ISCC=""
for candidate in "/c/Program Files (x86)/Inno Setup 6/ISCC.exe" "/c/Program Files/Inno Setup 6/ISCC.exe" \
                 "$LOCALAPPDATA/Programs/Inno Setup 6/ISCC.exe"; do
    candidate="$(cygpath -u "$candidate" 2>/dev/null || echo "$candidate")"
    if [[ -x "$candidate" ]]; then ISCC="$candidate"; break; fi
done
if [[ -n "$ISCC" ]]; then
    # MSYS2 bi „/Q“ i „/D…“ pretvorio u Windows putanje (pa ISCC vidi više skripti): bez konverzije.
    MSYS2_ARG_CONV_EXCL='*' "$ISCC" /Q "/DAppVersion=$VERSION" "/DSourceDir=$(cygpath -w "$APPDIR")" "/DOutputDir=$(cygpath -w "$DIST")" \
        "$(cygpath -w "$ROOT/packaging/windows/audiowave.iss")"
    ls -la "$DIST"/*setup*.exe
else
    echo "Inno Setup 6 nije pronađen: preskačem instaler (zip je spreman)."
    echo "Za instaler: https://jrsoftware.org/isdl.php, pa ponovo pokreni skriptu sa --no-deps --no-tests."
fi

step "gotovo"
echo "Program:  $APPDIR/audiowave.exe"
echo "Zip:      $DIST/$NAME.zip"
echo "Log:      $LOG"
