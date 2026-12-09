#!/bin/bash
# Builds libzstd.a for the PSP from the zstd 1.5.7 release sources (BSD licence; not vendored here).
#   ZSTD_SRC=/path/to/zstd-1.5.7 ./tools/build_zstd.sh
# Output: zstd_psp/libzstd.a + zstd_psp/include/{zstd.h,zstd_errors.h,zdict.h}
# Single-threaded, no legacy formats, no assembly; -O2 as the rest of CMPBENCH.
set -e
export PSPDEV=${PSPDEV:-$HOME/pspdev}
export PATH=$PSPDEV/bin:$PATH
cd "$(dirname "$0")/.."
: "${ZSTD_SRC:?set ZSTD_SRC to the zstd-1.5.7 source folder}"
OUT=zstd_psp
rm -rf "$OUT" && mkdir -p "$OUT/obj" "$OUT/include"
CF="-O2 -G0 -DZSTD_LEGACY_SUPPORT=0 -DZSTD_DISABLE_ASM -DZSTD_NO_TRACE -DDEBUGLEVEL=0 -I$ZSTD_SRC/lib -I$ZSTD_SRC/lib/common"
for f in "$ZSTD_SRC"/lib/common/*.c "$ZSTD_SRC"/lib/compress/*.c "$ZSTD_SRC"/lib/decompress/*.c "$ZSTD_SRC"/lib/dictBuilder/*.c; do
	b=$(basename "$f" .c)
	[ "$b" = zstdmt_compress ] && continue
	[ "$b" = threading ] && continue
	[ "$b" = pool ] && continue
	psp-gcc $CF -c "$f" -o "$OUT/obj/$b.o"
done
psp-ar rcs "$OUT/libzstd.a" "$OUT"/obj/*.o
cp "$ZSTD_SRC/lib/zstd.h" "$ZSTD_SRC/lib/zstd_errors.h" "$ZSTD_SRC/lib/zdict.h" "$OUT/include/"
rm -rf "$OUT/obj"
ls -l "$OUT/libzstd.a"
