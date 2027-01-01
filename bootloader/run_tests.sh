#!/bin/sh
# 부트로더의 PC 시험을 모두 실행한다. 하나라도 실패하면 멈춘다
set -e
cd "$(dirname "$0")/.."
APP=firmware/Core
OUT=build_test/boot
mkdir -p $OUT
run() {
  name=$1; shift
  cc -std=c11 -Wall -Wextra -I $APP/Inc "bootloader/tests/test_$name.c" "$@" -o "$OUT/$name"
  if "$OUT/$name" > "$OUT/$name.log"; then
    printf '%-10s%s\n' "$name" "$(tail -1 "$OUT/$name.log")"
  else
    cat "$OUT/$name.log"; echo "실패: $name"; exit 1
  fi
}
[ ! -f bootloader/boot_uds.c ] || run boot_uds bootloader/boot_uds.c $APP/Src/app/security.c
[ ! -f bootloader/prog.c ]     || run prog bootloader/prog.c
[ ! -f bootloader/prog_svc.c ] || run prog_svc bootloader/prog_svc.c bootloader/prog.c bootloader/boot_uds.c $APP/Src/app/security.c
echo "모두 통과"