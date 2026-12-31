#!/bin/sh
# sh bootloader/build.sh rng | boot | prog
set -e
cd "$(dirname "$0")/.."
case "$1" in
  rng)  O="-DRNG_ONLY=ON" ;;
  boot) O="" ;;
  prog) O="-DBOOT_PROG=ON" ;;
  *)    echo "사용법: sh bootloader/build.sh rng|boot|prog"; exit 1 ;;
esac
B=build/boot-$1
cmake -S bootloader -B $B -G Ninja -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_TOOLCHAIN_FILE="$PWD/bootloader/gcc-boot.cmake" $O
cmake --build $B
ls -l $B/bootloader.elf