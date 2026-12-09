#!/bin/sh
# Builds all eight programs and packs one release archive:
#
#   dist/PSPBench-<version>.zip
#     PSP/GAME/GEBENCH/EBOOT.PBP
#     PSP/GAME/MSBENCH/EBOOT.PBP
#     PSP/GAME/MEMBENCH/EBOOT.PBP
#     PSP/GAME/GESAMPV/EBOOT.PBP
#     PSP/GAME/MEBENCH/EBOOT.PBP
#     PSP/GAME/POWERBENCH/EBOOT.PBP
#     PSP/GAME/MEMMAP/EBOOT.PBP
#     PSP/GAME/CMPBENCH/EBOOT.PBP
#
# Unzip it to the root of the Memory Stick; the programs then appear in the XMB under Game.
#
# MEBENCH ships WITHOUT me_on.txt on purpose: without that file it runs only its main-CPU rows.
# The user creates the empty file next to the EBOOT to let it take over the Media Engine
# (see mebench/README.md, "Safety").
#
# CMPBENCH ships WITHOUT me_on.txt and sys_on.txt for the same reason: without them it runs in user mode only (see
# cmpbench/README.md, "Safety"). It needs zstd built for the PSP: cmpbench/zstd_psp/libzstd.a, or ZSTD_SRC set to the
# zstd 1.5.7 release sources (this script then builds it with cmpbench/tools/build_zstd.sh).
#
# MEMMAP ships without MEMMAPD, its dialog diagnostics variant (make DIAG_EBOOT=1): that one is a
# diagnostic, and only its source is published.
#
# A release should ship only binaries that ran on the console. Give the previous release archive as the
# second argument to take every program it contains from it, unchanged, and build only the programs it
# does not contain:
#
#   ./build_release.sh 1.4 dist/PSPBench-1.3.zip     (builds MEMMAP, takes the other six from 1.3)
#   ./build_release.sh 1.4                           (builds all eight from source)
#
# Needs pspdev on PATH (psp-config must work), python3 (the MEBENCH code checks), a host gcc (the POWERBENCH
# reference constants), and the "zip" and "unzip" tools.
set -e

VERSION="${1:-dev}"
PREV="${2:-}"
ROOT="$(cd "$(dirname "$0")" && pwd)"
STAGE="$ROOT/dist/stage"
OUT="$ROOT/dist/PSPBench-$VERSION.zip"
PREVDIR="$ROOT/dist/prev_release"

rm -rf "$STAGE" "$OUT" "$PREVDIR"
if [ -n "$PREV" ]; then
	[ -f "$PREV" ] || { echo "previous release archive not found: $PREV"; exit 1; }
	mkdir -p "$PREVDIR"
	unzip -q "$PREV" 'PSP/GAME/*' -d "$PREVDIR"
fi

for BENCH in gebench msbench membench gesampv mebench powerbench memmap cmpbench; do
	NAME="$(echo "$BENCH" | tr 'a-z' 'A-Z')"
	mkdir -p "$STAGE/PSP/GAME/$NAME"
	if [ -n "$PREV" ] && [ -f "$PREVDIR/PSP/GAME/$NAME/EBOOT.PBP" ]; then
		cp "$PREVDIR/PSP/GAME/$NAME/EBOOT.PBP" "$STAGE/PSP/GAME/$NAME/EBOOT.PBP"
		echo "== $NAME: taken unchanged from $(basename "$PREV")"
		continue
	fi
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
	elif [ "$BENCH" = cmpbench ]; then
		# As cmpbench/build.sh without the smoke build: zstd first, then both ME code checks must pass.
		if [ ! -f "$ROOT/cmpbench/zstd_psp/libzstd.a" ]; then
			[ -n "${ZSTD_SRC:-}" ] || { echo "CMPBENCH: set ZSTD_SRC to the zstd 1.5.7 sources (or build cmpbench/zstd_psp first)"; exit 1; }
			ZSTD_SRC="$ZSTD_SRC" bash "$ROOT/cmpbench/tools/build_zstd.sh" >/dev/null
		fi
		make -C "$ROOT/cmpbench"
		N="$(sed -n 's/^#define BUILD_NUM \([0-9]*\).*/\1/p' "$ROOT/cmpbench/cmpbench.h")"
		(cd "$ROOT/cmpbench" &&
			python3 tools/me_check.py me_work.o --root me_main --full-word-stores dec_aligned >/dev/null &&
			python3 tools/stub_check.py CMPBENCH.elf >/dev/null) ||
			{ echo "CMPBENCH code check FAILED"; exit 1; }
		echo "   CMPBENCH b$N: code checks PASS"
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
		# MEMMAP: as memmap/build.sh without MEMMAPD and the smoke builds. The clean above matters:
		# build.mak's PARAM.SFO rule has no prerequisites, so a stale SFO could lose MEMSIZE=1.
		make -C "$ROOT/$BENCH"
	fi
	cp "$ROOT/$BENCH/EBOOT.PBP" "$STAGE/PSP/GAME/$NAME/EBOOT.PBP"
done
rm -rf "$PREVDIR"

cp "$ROOT/README.md" "$ROOT/README.ru.md" "$ROOT/LICENSE" "$STAGE/"
(cd "$STAGE" && zip -r -9 "$OUT" .)
echo "== EBOOT md5:"
(cd "$STAGE" && md5sum PSP/GAME/*/EBOOT.PBP)
echo "== release archive: $OUT"
