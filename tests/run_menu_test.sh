#!/bin/bash
# Drives the real binary's menus under qemu-mipsel with a scripted pad and the stand-in driver.
# Usage: tests/run_menu_test.sh <pad script> <gamedata folder> <savedir seed folder or ""> <frames> <dump list>   -> build-sf3500/menu/
set -e
cd "$(dirname "$0")/.."
TC=${SF3500_TC:-$HOME/handhelds/sf3000-work/buildroot/output/host}
SR=$TC/mipsel-buildroot-linux-gnu/sysroot
O=build-sf3500/menu; mkdir -p $O
# the program as built for the device, but with the scripted pad in place of the shared-memory pad
JOYKEY_SRC=tests/joykey_script.cpp OUT=$O ./build_sf3500.sh >/dev/null 2>&1 || { echo "test build failed"; exit 1; }
$TC/bin/mips-mti-linux-gnu-gcc -mips32r2 -mhard-float --sysroot=$SR -shared -fPIC -O1 -w tests/fake_driver.c -o $O/fake_driver.so -lm
rm -rf $O/save $O/frame-*.ppm; mkdir -p $O/save
[ -n "$3" ] && cp -r $3/. $O/save/
flatpak-spawn --host env FAKE_OUT=$PWD/$O FAKE_FRAMES=$4 FAKE_DUMP=$5 CCLESTE_PAD_SCRIPT=$PWD/$1 TF_DRIVER=$PWD/$O/fake_driver.so SDL_VIDEODRIVER=dummy \
    qemu-mipsel-static -L $SR $PWD/$O/ccleste.stripped.mipsel "$2" $PWD/$O/save 2>&1
