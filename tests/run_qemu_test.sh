#!/bin/bash
# Runs the real SF3500 binary under qemu-mipsel with a stand-in driver, on a game folder, for N frames, and saves frames.
# Usage: tests/run_qemu_test.sh <gamedata folder> [frames]   (the folder and build dir must be visible to the host running qemu)
set -e
cd "$(dirname "$0")/.."
TC=${SF3500_TC:-$HOME/handhelds/sf3000-work/buildroot/output/host}
SR=$TC/mipsel-buildroot-linux-gnu/sysroot
OUT=${OUT:-build-sf3500}/qemu; mkdir -p "$OUT"
$TC/bin/mips-mti-linux-gnu-gcc -mips32r2 -mhard-float --sysroot=$SR -shared -fPIC -O1 -w tests/fake_driver.c -o "$OUT/fake_driver.so" -lm
BIN=$PWD/${OUT%/qemu}/ccleste.stripped.mipsel
flatpak-spawn --host env FAKE_OUT=$PWD/$OUT FAKE_FRAMES=${2:-600} TF_DRIVER=$PWD/$OUT/fake_driver.so SDL_VIDEODRIVER=dummy \
    qemu-mipsel-static -L $SR $BIN "$1" 2>&1
