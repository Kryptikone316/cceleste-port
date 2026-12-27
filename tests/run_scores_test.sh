#!/bin/bash
# Runs tests/scores_test.cpp (src/scores.cpp against the game's real drawing code) on the host and under qemu-mipsel.
set -e
cd "$(dirname "$0")/.."
TC=${SF3500_TC:-$HOME/handhelds/sf3000-work/buildroot/output/host}
SYSROOT=$TC/mipsel-buildroot-linux-gnu/sysroot
W=${OUT:-build-sf3500}/scores-test; mkdir -p "$W/run"
patch -s -o "$W/celeste_gcc6.cpp" upstream/celeste.c patches/gcc6-fixedp.patch
FL="-O1 -w -DCELESTE_P8_FIXEDP -DCELESTE_SOURCE=\"celeste_gcc6.cpp\" -I$W -Iupstream"
g++ -std=gnu++11 $FL tests/scores_test.cpp src/scores.cpp -o "$W/host"
$TC/bin/mips-mti-linux-gnu-g++ -mips32r2 -mtune=74kc -mhard-float --sysroot=$SYSROOT $FL tests/scores_test.cpp src/scores.cpp -o "$W/mips" -lm
echo "--- host";  "$W/host" "$PWD/$W/run"
echo "--- mips (qemu)"; ${QEMU:-qemu-mipsel-static} -L "$SYSROOT" "$W/mips" "$PWD/$W/run"
