#!/bin/sh
# mkiso.sh [SETUP.EXE [OUT.ISO]]: the KernelEx 95 CD image: the setup (default out/KernelEx-4.5.2-setup.exe) as
# K95SETUP.EXE, the update program K95UPD.EXE (util/update95), iso/README.TXT and License.txt. 8.3 names, so every
# Windows and DOS reads it.
set -e
cd "$(dirname "$0")/.."
SETUP=${1:-out/KernelEx-4.5.2-setup.exe}; OUT=${2:-out/KernelEx-95.iso}
D=$(mktemp -d); trap 'rm -rf "$D"' EXIT
cp "$SETUP" "$D/K95SETUP.EXE"; sh util/update95/build.sh "$D/K95UPD.EXE"; sed 's/\r$//; s/$/\r/' iso/README.TXT > "$D/README.TXT"
sed 's/\r$//; s/$/\r/' License.txt > "$D/LICENSE.TXT"
genisoimage -quiet -iso-level 1 -J -V KERNELEX95 -o "$OUT" "$D"
