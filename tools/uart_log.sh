#!/usr/bin/env bash
# 보드 UART를 열고 화면 전체를 docs/logs/<이름>_board.txt에 덧붙여 남긴다.
# 사용: tools/uart_log.sh day12_regress     (끝낼 때 Ctrl+])
# RTS·DTR은 반드시 끈다: 켜면 리셋 때 BOOT0가 올라가 부트로더로 부팅 (D-113)
set -u
port=${PORT:-$(ls /dev/cu.wchusbserial* /dev/cu.usbserial* 2>/dev/null | head -1)}
[ -n "$port" ] || { echo "보드 포트를 찾지 못함 (PORT=/dev/cu.xxx 로 지정)"; exit 1; }
f=docs/logs/$1_board.txt
echo "# $1  $(date '+%Y-%m-%d %H:%M:%S %z')  port=${port}  git=$(git rev-parse --short HEAD)" >> "$f"
exec script -q -a "$f" python -m serial.tools.miniterm "$port" 115200 --rts 0 --dtr 0