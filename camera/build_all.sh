#!/bin/sh
# Builds the three modules of the UHD / 32 MHz test:
#   crop_rec.mo   from the source tree (with the preset "UHD 1:1 x5 (clock /12)")
#   mlv_lite.mo   from the source tree (real frame rate, compression timing, LiveView pause hook),
#                 with the source difference attached as .module_hgdiff if a file is given
#   uhd32.mo      from this folder (modules/uhd32), against the headers of the source tree
# Same compiler and flags as Magic Lantern's modules/Makefile.modules.
#
# usage: build_all.sh <ml_source_tree> <output_dir> [hgdiff.gz for mlv_lite]
# Needs the Arm GNU Toolchain 13.2.rel1 in $HOME/gcc-arm-none-eabi-13.2.rel1 (or ARM_TC=<bin dir>).
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
TREE=$(cd "$1" && pwd)
OUT=$(mkdir -p "$2" && cd "$2" && pwd)
HGDIFF=$3
if [ -n "$HGDIFF" ]; then
    HGDIFF="$(cd "$(dirname "$HGDIFF")" && pwd)/$(basename "$HGDIFF")"
fi
TREE_BUILD="$HERE/build_modules.sh"
TC=${ARM_TC:-$HOME/gcc-arm-none-eabi-13.2.rel1/bin}
CC="$TC/arm-none-eabi-gcc"; LD="$TC/arm-none-eabi-ld"; STRIP="$TC/arm-none-eabi-strip"

# ---- the two modules of the tree
MODULES="crop_rec" sh "$TREE_BUILD" "$TREE" "$OUT"
MODULES="mlv_lite" sh "$TREE_BUILD" "$TREE" "$OUT/with_hgdiff" $HGDIFF
mv "$OUT/with_hgdiff/mlv_lite.mo" "$OUT/mlv_lite.mo"
rm -rf "$OUT/with_hgdiff"

# ---- the test module
CFLAGS="-Os -march=armv5te -D__ARM__ \
 -nostdlib -fomit-frame-pointer -fno-strict-aliasing -I$TREE/include \
 -Wall -Wextra -Wno-unused-parameter -Wno-unused-function \
 -Werror-implicit-function-declaration -Wno-missing-field-initializers -Wno-format \
 -Wdouble-promotion -ffast-math -fsingle-precision-constant -fno-builtin-printf \
 -std=gnu99 -Winline -I$TREE/platform/all -I$TREE/platform/all/include -I$TREE/src -ggdb3"
mkdir -p "$OUT/obj"
cd "$HERE/modules/uhd32"
echo "[ CC       ]   uhd32: uhd32.c"
"$CC" $CFLAGS -I"$TREE/modules/mlv_lite" -I"$TREE/modules/silent" -DMODULE -DMODULE_NAME=uhd32 -DCONFIG_MAGICLANTERN -I. -c -o "$OUT/obj/uhd32.o" uhd32.c
echo "[ MODULE   ]   uhd32.mo"
"$LD" -r -o "$OUT/uhd32.mo" "$OUT/obj/uhd32.o"
"$STRIP" --strip-debug --strip-unneeded --discard-all --discard-locals "$OUT/uhd32.mo"
ls -l "$OUT"/*.mo
