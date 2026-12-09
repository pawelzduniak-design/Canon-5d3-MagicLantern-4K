#!/bin/sh
# Builds mlv_lite.mo and mlv_snd.mo exactly like modules/Makefile.modules does
# (same compiler flags, ld -r, strip, .module_hgdiff section), without needing make.
#
# usage: build_modules.sh <ml_source_tree> <output_dir> [hgdiff_section_file]
#
# Requires the Arm GNU Toolchain 13.2.rel1 (same GCC 13.2.1 20231009 as the original 3.5K package).
set -e

TREE=$(cd "$1" && pwd)
OUT=$(mkdir -p "$2" && cd "$2" && pwd)
HGDIFF=$3
if [ -n "$HGDIFF" ]; then
    HGDIFF="$(cd "$(dirname "$HGDIFF")" && pwd)/$(basename "$HGDIFF")"
fi
TC=${ARM_TC:-$HOME/gcc-arm-none-eabi-13.2.rel1/bin}

CC="$TC/arm-none-eabi-gcc"
LD="$TC/arm-none-eabi-ld"
STRIP="$TC/arm-none-eabi-strip"
OBJCOPY="$TC/arm-none-eabi-objcopy"

# Makefile.setup (arm-gcc, FLAGS, CFLAGS) + Makefile.modules
CFLAGS="-Os -march=armv5te -D__ARM__ \
 -nostdlib -fomit-frame-pointer -fno-strict-aliasing -I../../include \
 -Wall -Wextra -Wno-unused-parameter -Wno-unused-function \
 -Werror-implicit-function-declaration -Wno-missing-field-initializers -Wno-format \
 -Wdouble-promotion -ffast-math -fsingle-precision-constant -fno-builtin-printf \
 -std=gnu99 -Winline -I../../platform/all -I../../platform/all/include -I../../src -ggdb3"

build_module() {
    name=$1; shift
    srcs="$*"
    mkdir -p "$OUT/obj/$name"
    objs=""
    # compile from the module directory, like make does (keeps __FILE__ strings identical)
    cd "$TREE/modules/$name"
    for src in $srcs; do
        obj="$OUT/obj/$name/$(basename "$src" .c).o"
        echo "[ CC       ]   $name: $src"
        "$CC" $CFLAGS -DMODULE -DMODULE_NAME=$name -DCONFIG_MAGICLANTERN -I. -c -o "$obj" "$src"
        objs="$objs $obj"
    done
    echo "[ MODULE   ]   $name.mo"
    "$LD" -r -o "$OUT/$name.mo" $objs
    "$STRIP" --strip-debug --strip-unneeded --discard-all --discard-locals "$OUT/$name.mo"
    if [ -n "$HGDIFF" ]; then
        "$OBJCOPY" --add-section .module_hgdiff="$HGDIFF" "$OUT/$name.mo"
    fi
}

if [ -n "$MODULES" ]; then
    # e.g. MODULES="usbctrl" to build only selected modules
    for m in $MODULES; do
        case $m in
            mlv_lite) build_module mlv_lite mlv_lite.c ../mlv_rec/mlv.c ../silent/lossless.c ;;
            *)        build_module $m $m.c ;;
        esac
    done
else
    build_module mlv_lite mlv_lite.c ../mlv_rec/mlv.c ../silent/lossless.c
    build_module mlv_snd  mlv_snd.c
    build_module usbctrl  usbctrl.c
fi
ls -l "$OUT"/*.mo
