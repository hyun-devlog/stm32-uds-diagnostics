#!/usr/bin/env python3
"""pinch_lat.py - 5 ms 기록(stp 줄)에서 끼임 반응 시간과 헛감지를 센다 (Day 13, H3·H4)

입력: uart_log.sh로 남긴 보드 로그. 'v' 키로 출력한 블록
      stp begin ... / stp <i> <pos‰> <out‰> / stp end  를 모두 읽는다.
  - 역회전 r: 닫다가(out>0) 처음 out ≤ -150‰가 된 샘플.
    끝을 지나친 뒤의 -100‰(데드존 보상 되돌림)은 역회전이 아니다
  - 기준 속도: 역회전이 없는 블록(정상 닫힘)들에서 위치 20‰ 구간별 속도 중앙값.
    끝 감속 구간(700카운트)이 있어 위치마다 정상 속도가 다르므로 블록 자체 속도를 쓰지 않는다
  - h: 역회전 직전까지 이어진 '같은 위치 정상 속도의 절반 미만' 구간의 첫 샘플
  - 반응 시간 = (r - h) × 5 ms. 위치가 ‰ 단위(1‰ = 2.2카운트)라 ±5 ms 정도 오차가 있다
사용: python3 tools/pinch_lat.py docs/logs/day13_pinch_board.txt
"""
import re
import statistics
import sys

CNT_PER_PM = 2214 / 1000.0
REV_PM = -150
BIN = 20


def blocks(lines):
    cur = None
    for ln in lines:
        m = re.search(r"stp begin (.*)", ln)
        if m:
            cur = {"head": m.group(1).strip(), "pos": [], "out": []}
            continue
        if cur is None:
            continue
        if "stp end" in ln:
            yield cur
            cur = None
            continue
        m = re.search(r"stp (\d+) (-?\d+) (-?\d+)", ln)
        if m:
            cur["pos"].append(int(m.group(2)))
            cur["out"].append(int(m.group(3)))


def speed(b):
    p = b["pos"]
    return [0.0] + [(p[i] - p[i - 1]) * CNT_PER_PM for i in range(1, len(p))]


def reverse_at(b):
    seen = False
    for i, o in enumerate(b["out"]):
        if o > 0:
            seen = True
        elif o <= REV_PM and seen:
            return i
    return None


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    with open(sys.argv[1], errors="replace") as f:
        bl = list(blocks(f))
    normal = [b for b in bl if reverse_at(b) is None]
    prof = {}
    for b in normal:
        s = speed(b)
        for i in range(1, len(s)):
            if b["out"][i] > 0 and b["pos"][i] < 990:
                prof.setdefault(b["pos"][i] // BIN, []).append(s[i])
    ref = {k: statistics.median(v) for k, v in prof.items()}

    def ref_at(pm):
        k = pm // BIN
        while k not in ref and k > 0:
            k -= 1
        return ref.get(k)

    print(f"blocks={len(bl)} normal={len(normal)} pinch={len(bl) - len(normal)}")
    lats = []
    for n, b in enumerate(bl, 1):
        r = reverse_at(b)
        if r is None:
            t = next((i for i, p in enumerate(b["pos"]) if p >= 990), None)
            print(f"#{n} normal  max={max(b['pos'])}‰ final={b['pos'][-1]}‰ "
                  f"reach990={t * 5 if t is not None else '-'} ms")
            continue
        s = speed(b)
        h = r
        while h - 1 > 0 and ref_at(b["pos"][h - 1]) and s[h - 1] < ref_at(b["pos"][h - 1]) / 2:
            h -= 1
        lat = (r - h) * 5
        lats.append(lat)
        print(f"#{n} pinch   pos={b['pos'][r]}‰ ref={ref_at(b['pos'][r]) or 0:.1f} cnt/5ms "
              f"half_at={h} reverse_at={r} latency={lat} ms out {b['out'][r - 1]}→{b['out'][r]}‰ "
              f"final={b['pos'][-1]}‰")
    if lats:
        print(f"latency n={len(lats)} median={statistics.median(lats)} ms min={min(lats)} max={max(lats)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())