#!/usr/bin/env bash
# 명령의 출력(표준오류 포함)을 ~/logs/<이름>.txt에 덧붙여 남긴다. 화면에도 그대로 보인다.
# 사용: ./logrun.sh day12_regress_bcmoff python3 uds_tester.py --csv ~/logs/day12_regress_bcmoff.csv
set -u
name=$1; shift
mkdir -p ~/logs
f=~/logs/${name}.txt
{
  echo "# ${name}"
  echo "# date: $(date '+%Y-%m-%d %H:%M:%S %z')  host: $(hostname)"
  echo "# cmd: $*"
  echo "# can0: $(ip -details link show can0 | grep -oE 'state [A-Z-]+|bitrate [0-9]+' | tr '\n' ' ')"
} | tee -a "$f"
"$@" 2>&1 | tee -a "$f"
rc=${PIPESTATUS[0]}
echo "# exit=${rc}" | tee -a "$f"
echo | tee -a "$f"
exit "$rc"