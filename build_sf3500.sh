#!/bin/bash
# Cross build for the Datafrog SF3500 (MIPS32r2, little endian, hard float): ./build_sf3500.sh -> build-sf3500/ccleste.mipsel
#   FIXEDP=0 ./build_sf3500.sh   builds the floating point version of the game logic instead (only for comparing; default is fixed point)
set -e
cd "$(dirname "$0")"
TC=${SF3500_TC:-$HOME/handhelds/sf3000-work/buildroot/output/host}
CXX=$TC/bin/mips-mti-linux-gnu-g++
SYSROOT=${SF3500_SYSROOT:-$TC/mipsel-buildroot-linux-gnu/sysroot}
OUT=${OUT:-build-sf3500}; mkdir -p "$OUT"
ARCH="-mips32r2 -mtune=74kc -mhard-float --sysroot=$SYSROOT"
FLAGS="$ARCH -O2 -Wall -fno-exceptions -fno-rtti -I$SYSROOT/usr/include/SDL -Isrc -Iupstream"
[ "${FIXEDP:-1}" = 1 ] && FLAGS="$FLAGS -DCELESTE_P8_FIXEDP"
JOYKEY=${JOYKEY_SRC:-src/sf3500/joykey.cpp}   # tests/run_menu_test.sh builds with a scripted pad instead
SRC="src/frontend.cpp src/gamefs.cpp src/scores.cpp src/settings.cpp src/sf3500/hwdisp.cpp src/sf3500/hwaudio.cpp $JOYKEY src/sf3500/sf3500_mixer.cpp src/sf3500/stb_vorbis_impl.cpp"
# celeste.c is plain C, but the fixed point build needs it compiled as C++ (it still needs no libstdc++). The Codescape GCC 6.3
# C++ front end cannot do three of its designated initializers, so a copy of the file with patches/gcc6-fixedp.patch applied
# (the same assignments written out) is built; upstream/celeste.c itself stays exactly as published.
patch -s -o "$OUT/celeste_gcc6.cpp" upstream/celeste.c patches/gcc6-fixedp.patch
$CXX $FLAGS -Iupstream "$OUT/celeste_gcc6.cpp" $SRC -o "$OUT/ccleste.mipsel" -lSDL -lpthread -ldl -lm
$TC/bin/mips-mti-linux-gnu-strip -o "$OUT/ccleste.stripped.mipsel" "$OUT/ccleste.mipsel"
ls -l "$OUT"/ccleste*.mipsel
