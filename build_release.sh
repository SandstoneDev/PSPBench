#!/bin/sh
# Builds all four programs and packs one release archive:
#
#   dist/PSPBench-<version>.zip
#     PSP/GAME/GEBENCH/EBOOT.PBP
#     PSP/GAME/MSBENCH/EBOOT.PBP
#     PSP/GAME/MEMBENCH/EBOOT.PBP
#     PSP/GAME/GESAMPV/EBOOT.PBP
#
# Unzip it to the root of the Memory Stick; the programs then appear in the XMB under Game.
#
# Needs pspdev on PATH (psp-config must work) and the "zip" tool.
# Usage:  ./build_release.sh 1.0
set -e

VERSION="${1:-dev}"
ROOT="$(cd "$(dirname "$0")" && pwd)"
STAGE="$ROOT/dist/stage"
OUT="$ROOT/dist/PSPBench-$VERSION.zip"

rm -rf "$STAGE" "$OUT"
for BENCH in gebench msbench membench gesampv; do
	NAME="$(echo "$BENCH" | tr 'a-z' 'A-Z')"
	echo "== building $NAME"
	make -C "$ROOT/$BENCH" clean >/dev/null
	make -C "$ROOT/$BENCH"
	mkdir -p "$STAGE/PSP/GAME/$NAME"
	cp "$ROOT/$BENCH/EBOOT.PBP" "$STAGE/PSP/GAME/$NAME/EBOOT.PBP"
done

cp "$ROOT/README.md" "$ROOT/README.ru.md" "$ROOT/LICENSE" "$STAGE/"
(cd "$STAGE" && zip -r -9 "$OUT" .)
echo "== release archive: $OUT"
