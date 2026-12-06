#!/bin/sh
# Builds all six programs and packs one release archive:
#
#   dist/PSPBench-<version>.zip
#     PSP/GAME/GEBENCH/EBOOT.PBP
#     PSP/GAME/MSBENCH/EBOOT.PBP
#     PSP/GAME/MEMBENCH/EBOOT.PBP
#     PSP/GAME/GESAMPV/EBOOT.PBP
#     PSP/GAME/MEBENCH/EBOOT.PBP
#     PSP/GAME/POWERBENCH/EBOOT.PBP
#
# Unzip it to the root of the Memory Stick; the programs then appear in the XMB under Game.
#
# MEBENCH ships WITHOUT me_on.txt on purpose: without that file it runs only its main-CPU rows.
# The user creates the empty file next to the EBOOT to let it take over the Media Engine
# (see mebench/README.md, "Safety").
#
# Needs pspdev on PATH (psp-config must work), python3 (the MEBENCH code checks), a host gcc (the POWERBENCH
# reference constants) and the "zip" tool.
# Usage:  ./build_release.sh 1.3
set -e

VERSION="${1:-dev}"
ROOT="$(cd "$(dirname "$0")" && pwd)"
STAGE="$ROOT/dist/stage"
OUT="$ROOT/dist/PSPBench-$VERSION.zip"

rm -rf "$STAGE" "$OUT"
for BENCH in gebench msbench membench gesampv mebench powerbench; do
	NAME="$(echo "$BENCH" | tr 'a-z' 'A-Z')"
	echo "== building $NAME"
	make -C "$ROOT/$BENCH" clean >/dev/null
	if [ "$BENCH" = mebench ]; then
		# As mebench/build.sh, but with the current build number (no bump), so the release is the
		# build that ran on the console. Both ME code checks must pass, or the release stops.
		N="$(cat "$ROOT/mebench/BUILD_NUM")"
		make -C "$ROOT/mebench" BUILD_NUM="$N"
		(cd "$ROOT/mebench" &&
			python3 tools/me_check.py me_work.o --root me_main --root chain_run >/dev/null &&
			python3 tools/stub_check.py MEBENCH.elf >/dev/null) ||
			{ echo "MEBENCH code check FAILED"; exit 1; }
		echo "   MEBENCH b$N: code checks PASS"
	elif [ "$BENCH" = powerbench ]; then
		# As powerbench/build.sh without the smoke build: the reference constants in powerbench.h must be
		# the ones tools/refcalc.c computes on the host, or every repeat would count as an error.
		mkdir -p "$ROOT/dist"
		gcc -O2 -ffp-contract=off -fno-math-errno -o "$ROOT/dist/powerbench_refcalc" "$ROOT/powerbench/tools/refcalc.c" -lm
		"$ROOT/dist/powerbench_refcalc" | while read -r _ CNAME CVALUE; do
			HAVE="$(sed -n "s/^#define $CNAME *\(0x[0-9A-Fa-f]*u\).*/\1/p" "$ROOT/powerbench/powerbench.h")"
			[ "$HAVE" = "$CVALUE" ] || { echo "POWERBENCH: stale $CNAME in powerbench.h ($HAVE, refcalc says $CVALUE)"; exit 1; }
		done || exit 1
		rm -f "$ROOT/dist/powerbench_refcalc"
		make -C "$ROOT/powerbench"
		echo "   POWERBENCH: host constants OK"
	else
		make -C "$ROOT/$BENCH"
	fi
	mkdir -p "$STAGE/PSP/GAME/$NAME"
	cp "$ROOT/$BENCH/EBOOT.PBP" "$STAGE/PSP/GAME/$NAME/EBOOT.PBP"
done

cp "$ROOT/README.md" "$ROOT/README.ru.md" "$ROOT/LICENSE" "$STAGE/"
(cd "$STAGE" && zip -r -9 "$OUT" .)
echo "== release archive: $OUT"
