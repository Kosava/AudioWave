#!/bin/sh
# Pravi izvornu arhivu za PKGBUILD iz radnog stabla projekta (bez build/, keševa i .git).
set -eu
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
version=$(sed -n 's/^pkgver=//p' "$here/PKGBUILD")
name="audiowave-$version"
# Arhiva se pravi van stabla koje se pakuje (inače tar javi „file changed as we read it“).
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
tar -C "$(dirname "$root")" \
    --exclude-vcs --exclude="*/build" --exclude="*/build-*" --exclude="*/.cache" \
    --exclude="packaging/arch/*.tar.gz" --exclude="packaging/arch/src" --exclude="packaging/arch/pkg" \
    --exclude="*.pkg.tar.zst" --exclude="*/dist" --exclude="*/build-windows.log" \
    --transform "s,^$(basename "$root"),$name," \
    -czf "$tmp/$name.tar.gz" "$(basename "$root")"
mv "$tmp/$name.tar.gz" "$here/$name.tar.gz"
echo "$here/$name.tar.gz"
