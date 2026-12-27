#!/bin/bash
# Builds tests/logic_test.cpp (with the game logic as patched for GCC 6) for the host and for the SF3500 and compares the output.
# Needs qemu-mipsel-static for the MIPS run. Usage: tests/run_logic_test.sh [fixed|float]
set -e
cd "$(dirname "$0")/.."
MODE=${1:-fixed}
TC=${SF3500_TC:-$HOME/handhelds/sf3000-work/buildroot/output/host}
SYSROOT=$TC/mipsel-buildroot-linux-gnu/sysroot
W=${OUT:-build-sf3500}/logic-test-$MODE; mkdir -p "$W"
DEF=; [ "$MODE" = fixed ] && DEF=-DCELESTE_P8_FIXEDP
patch -s -o "$W/celeste_gcc6.cpp" upstream/celeste.c patches/gcc6-fixedp.patch
# The screenshake line P8camera(-2+P8rnd(5),-2+P8rnd(5)) draws two random numbers inside one argument list, whose evaluation order C++
# leaves open, so the host and MIPS compilers may swap them (a harmless x/y swap of the shake). Fix the order in the test copy only.
sed -i 's|P8camera(-2+P8rnd(5),-2+P8rnd(5));|{ auto sx_ = -2+P8rnd(5); auto sy_ = -2+P8rnd(5); P8camera(sx_,sy_); }|' "$W/celeste_gcc6.cpp"
grep -q sx_ "$W/celeste_gcc6.cpp" || { echo "test patch did not apply"; exit 1; }
g++ -std=gnu++11 -O2 -w -fno-strict-aliasing $DEF -Iupstream "$W/celeste_gcc6.cpp" tests/logic_test.cpp -o "$W/host"
$TC/bin/mips-mti-linux-gnu-g++ -mips32r2 -mtune=74kc -mhard-float --sysroot=$SYSROOT -O2 -w $DEF -Iupstream \
    "$W/celeste_gcc6.cpp" tests/logic_test.cpp -o "$W/mips" -lm
TAS=upstream/test-tas.txt
"$W/host" $TAS > "$W/host.out"
${QEMU:-qemu-mipsel-static} -L "$SYSROOT" "$W/mips" $TAS > "$W/mips.out"
tail -1 "$W/host.out"; tail -1 "$W/mips.out"
if cmp -s "$W/host.out" "$W/mips.out"; then echo "$MODE: host and MIPS agree on every checkpoint"; else echo "$MODE: DIFFERENT"; diff "$W/host.out" "$W/mips.out" | head; exit 1; fi
