#!/usr/bin/env bash
# Pi의 ~/logs/<접두어>_* 를 docs/logs/로 한 파일씩 복사한다.
# 사용: tools/fetch_logs.sh day12
set -eu
PI=${PI:-user@canpi.local}
for f in $(ssh "$PI" "ls ~/logs/$1_* 2>/dev/null"); do
  scp "$PI:$f" docs/logs/
done
ls -l docs/logs/"$1"_*