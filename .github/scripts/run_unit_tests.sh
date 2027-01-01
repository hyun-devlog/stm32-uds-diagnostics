#!/usr/bin/env bash
# 호스트 환경에서 전체 단위시험 실행 (로컬 macOS 및 GitHub Actions 공용)
# 사용법: bash .github/scripts/run_unit_tests.sh (저장소 루트에서 실행)
set -u
CC=${CC:-cc}
CFLAGS="-std=c11 -Wall -Wextra -I firmware/Core/Inc"
APP=firmware/Core/Src/app
mkdir -p build_test

# 시험 이름 : 함께 컴파일할 소스 파일 (각 tests/*.c 상단의 "빌드:" 주석과 동일하게 유지)
TESTS=(
  "test_isotp:$APP/isotp.c"
  "test_uds:$APP/uds.c $APP/did.c $APP/dtc.c $APP/security.c"
  "test_dtc:$APP/dtc.c"
  "test_fault:$APP/fault.c $APP/dtc.c"
  "test_motor:"
  "test_win:$APP/pid.c $APP/win.c"
  "test_wincom:$APP/wincom.c"
  "test_pinch:$APP/pinch.c"
  "test_failsafe:$APP/failsafe.c"
  "test_security:$APP/security.c"
)

fail=0
for t in "${TESTS[@]}"; do
  name=${t%%:*}; srcs=${t#*:}
  if ! $CC $CFLAGS tests/$name.c $srcs -o build_test/$name; then
    echo "::error::$name 컴파일 실패"; fail=1; continue
  fi
  out=$(./build_test/$name); rc=$?
  last=$(echo "$out" | tail -1)
  echo "$name: $last"
  if [ $rc -ne 0 ]; then
    echo "$out" | grep "FAIL" || true
    echo "::error::$name 실패"; fail=1
  fi
done
exit $fail
