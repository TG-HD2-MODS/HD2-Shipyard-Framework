#!/bin/sh
# Runs every check there is outside the game, with the real ships. Usage: tests/run.sh <HellForge> <overhaul>
# <overhaul> is a clone of HD2-Super-Heavy-Weaponry-Overhaul-Mod, where the ships are. ZIG: the zig command (HellForge pins 0.17.0).
set -e
forge=$(cd "$1" && pwd)
ships=$(cd "$2/ships" && pwd)
cd "$(dirname "$0")/.."
sdk="$forge/native/mod-sdk"
out=$(mktemp -d)
mkdir "$out/save"
for s in "$ships"/*; do python3 tools/ship.py check "$s"; done
$ZIG cc -std=c11 -target x86_64-windows-gnu -shared -O2 -Wall -Werror -Wno-unused-parameter -s -I "$sdk" -o shipyard.dll src/*.c
rm -f ./*.lib ./*.pdb
echo "dll ok"
CATALOGUE="$forge/data/catalogue-default" dotnet run --project tests/hellforge_check -c Release -p:HellForge="$forge" -- . "$ships"/* > "$out/hf" || { tail -5 "$out/hf"; exit 1; }
cat "$out/hf"
gcc -g -fsanitize=address,undefined -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -Werror -Isrc -I"$sdk" '-D__declspec(x)=' tests/host_test.c src/*.c -lm -o "$out/host"
LOCALAPPDATA="$out/save" ASAN_OPTIONS=detect_leaks=0 "$out/host" "$ships/flagship" "$ships/drill-hall" "$(awk '$1=="price-medals"{print $2}' "$out/hf")" "$(awk '$1=="price-super-samples"{print $2}' "$out/hf")"
rm -r "$out"
