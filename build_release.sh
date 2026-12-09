#!/bin/sh
# Builds the twelve programs and packs one release archive:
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
#     PSP/GAME/PROFV2/EBOOT.PBP
#     PSP/GAME/PROFGE/EBOOT.PBP
#     PSP/GAME/PROFK1/EBOOT.PBP
#     PSP/GAME/PROFK2A/EBOOT.PBP
#     PSP/GAME/PROFK2A/profk2a.prx        (PROFK2A's kernel module; it must sit next to its EBOOT)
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
# PROFK1 and PROFK2A run in kernel mode through ARK (see profk/README.md, "Safety"). Both come from profk/
# (make VARIANT=k1 / k2a); PROFK2A also needs profk/prx/profk2a.prx. PROFCAL, the calibration bench, is not in
# the archive; only its source is published.
#
# MEMMAP ships without MEMMAPD, its dialog diagnostics variant (make DIAG_EBOOT=1): that one is a
# diagnostic, and only its source is published.
#
# A release should ship only binaries that ran on the console. Two optional arguments take programs unchanged
# instead of building them:
#   2nd: the previous release archive. Every program it contains is taken from it, byte for byte.
#   3rd: a folder of prebuilt programs: one sub-folder per program, named as in PSP/GAME (MEBENCH/EBOOT.PBP,
#        PROFK2A/EBOOT.PBP + PROFK2A/profk2a.prx, ...), and an MD5SUMS.txt over those files (paths relative to the
#        folder, as "md5sum -c" reads them). Every checksum must match, or nothing is packed. A program in this
#        folder wins over the previous archive, and every file of its sub-folder is copied.
# A program in neither is built from source.
#
#   ./build_release.sh 1.5 dist/PSPBench-1.4.zip dist/prebuilt_1.5   (seven programs from 1.4, MEBENCH b21 and the
#                                                                       four new ones from the folder: builds nothing)
#   ./build_release.sh 1.5                                           (builds all twelve from source)
#
# To build from source it needs pspdev on PATH (psp-config must work), python3 (the MEBENCH and CMPBENCH code
# checks) and a host gcc (the POWERBENCH reference constants). Always: the "zip", "unzip" and "md5sum" tools.
set -e

VERSION="${1:-dev}"
PREV="${2:-}"
PREBUILT="${3:-}"
ROOT="$(cd "$(dirname "$0")" && pwd)"
STAGE="$ROOT/dist/stage"
OUT="$ROOT/dist/PSPBench-$VERSION.zip"
PREVDIR="$ROOT/dist/prev_release"

# NAME (its folder in PSP/GAME):source folder
PROGRAMS="GEBENCH:gebench MSBENCH:msbench MEMBENCH:membench GESAMPV:gesampv MEBENCH:mebench POWERBENCH:powerbench
MEMMAP:memmap CMPBENCH:cmpbench PROFV2:profv2 PROFGE:profge PROFK1:profk PROFK2A:profk"

rm -rf "$STAGE" "$OUT" "$PREVDIR"
if [ -n "$PREV" ]; then
	[ -f "$PREV" ] || { echo "previous release archive not found: $PREV"; exit 1; }
	mkdir -p "$PREVDIR"
	unzip -q "$PREV" 'PSP/GAME/*' -d "$PREVDIR"
fi
if [ -n "$PREBUILT" ]; then
	[ -d "$PREBUILT" ] || { echo "prebuilt folder not found: $PREBUILT"; exit 1; }
	PREBUILT="$(cd "$PREBUILT" && pwd)"
	[ -f "$PREBUILT/MD5SUMS.txt" ] || { echo "no MD5SUMS.txt in $PREBUILT"; exit 1; }
	(cd "$PREBUILT" && md5sum -c --quiet MD5SUMS.txt) || { echo "prebuilt programs: md5 MISMATCH, nothing packed"; exit 1; }
	echo "== prebuilt programs: every md5 in $(basename "$PREBUILT")/MD5SUMS.txt matches"
fi

for P in $PROGRAMS; do
	NAME="${P%%:*}"
	BENCH="${P#*:}"
	mkdir -p "$STAGE/PSP/GAME/$NAME"
	if [ -n "$PREBUILT" ] && [ -f "$PREBUILT/$NAME/EBOOT.PBP" ]; then
		cp "$PREBUILT/$NAME/"* "$STAGE/PSP/GAME/$NAME/"
		echo "== $NAME: taken unchanged from $(basename "$PREBUILT")/$NAME"
		continue
	fi
	if [ -n "$PREV" ] && [ -f "$PREVDIR/PSP/GAME/$NAME/EBOOT.PBP" ]; then
		cp "$PREVDIR/PSP/GAME/$NAME/"* "$STAGE/PSP/GAME/$NAME/"
		echo "== $NAME: taken unchanged from $(basename "$PREV")"
		continue
	fi
	echo "== building $NAME"
	if [ "$BENCH" = profk ]; then
		# As profk/build.sh, one variant per program. PROFK2A's EBOOT loads profk2a.prx from its own folder.
		if [ "$NAME" = PROFK1 ]; then V=k1; else V=k2a; fi
		make -C "$ROOT/profk" VARIANT=$V clean >/dev/null
		make -C "$ROOT/profk" VARIANT=$V
		cp "$ROOT/profk/EBOOT.PBP" "$STAGE/PSP/GAME/$NAME/EBOOT.PBP"
		make -C "$ROOT/profk" VARIANT=$V clean >/dev/null
		if [ "$NAME" = PROFK2A ]; then
			make -C "$ROOT/profk/prx" clean >/dev/null
			make -C "$ROOT/profk/prx"
			cp "$ROOT/profk/prx/profk2a.prx" "$STAGE/PSP/GAME/$NAME/profk2a.prx"
		fi
		continue
	fi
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
		# MEMMAP, PROFV2, PROFGE: as their build.sh without the smoke builds. The clean above matters:
		# build.mak's PARAM.SFO rule has no prerequisites, so a stale SFO could keep an old title or lose MEMSIZE=1.
		make -C "$ROOT/$BENCH"
	fi
	cp "$ROOT/$BENCH/EBOOT.PBP" "$STAGE/PSP/GAME/$NAME/EBOOT.PBP"
done
rm -rf "$PREVDIR"

# every program has its EBOOT, and PROFK2A cannot start without its module
for P in $PROGRAMS; do
	[ -f "$STAGE/PSP/GAME/${P%%:*}/EBOOT.PBP" ] || { echo "missing: PSP/GAME/${P%%:*}/EBOOT.PBP"; exit 1; }
done
[ -f "$STAGE/PSP/GAME/PROFK2A/profk2a.prx" ] || { echo "missing: PSP/GAME/PROFK2A/profk2a.prx"; exit 1; }

cp "$ROOT/README.md" "$ROOT/README.ru.md" "$ROOT/LICENSE" "$STAGE/"
(cd "$STAGE" && zip -r -9 "$OUT" .)
echo "== md5 of every program file:"
(cd "$STAGE" && find PSP/GAME -type f | sort | xargs md5sum)
echo "== release archive: $OUT"
