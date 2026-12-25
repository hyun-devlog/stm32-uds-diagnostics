#!/usr/bin/env python3
"""응답 시간 분포 측정 (Day 7)

리셋 없이 3E 00(TesterPresent)을 무작위 간격으로 여러 번 보내, 요청이 ECU 내부 주기
(하트비트 출력 등)와 무관한 시각에 도착하게 한다. 요청마다 응답 시간을 CSV로 저장한다.

    python3 latency_probe.py --count 500 --csv day7_latency_hb_on.csv
"""
import argparse
import csv
import random
import socket
import time

from uds_tester import IFACE, PHYS_ID, RX_ID, PAD, open_isotp

REQ = bytes.fromhex("3E 00")
EXPECT = bytes.fromhex("7E 00")
SLOW_MS = 1.5     # 평소 최대(약 0.74 ms, Day 7 반복 시험)의 두 배 정도를 "늦음" 기준으로


def main():
    ap = argparse.ArgumentParser(description="무작위 간격 응답 시간 측정")
    ap.add_argument("--count", type=int, default=500, help="요청 횟수 (기본 500)")
    ap.add_argument("--min-gap", type=float, default=0.05, help="요청 간격 최소 s")
    ap.add_argument("--max-gap", type=float, default=0.30, help="요청 간격 최대 s")
    ap.add_argument("--seed", type=int, default=1, help="난수 시드 (같은 값이면 같은 간격 순서)")
    ap.add_argument("--csv", required=True, help="결과 CSV 파일")
    args = ap.parse_args()

    random.seed(args.seed)
    rows, slow, fail = [], 0, 0
    with open_isotp(IFACE, PHYS_ID, RX_ID, PAD, 1.0) as s:      # 소켓 하나를 계속 사용
        for i in range(1, args.count + 1):
            time.sleep(random.uniform(args.min_gap, args.max_gap))
            t0 = time.monotonic()
            s.send(REQ)
            try:
                rsp = s.recv(4095)
            except socket.timeout:
                rsp = None
            ms = (time.monotonic() - t0) * 1000.0
            ok = rsp == EXPECT
            fail += not ok
            slow += ok and ms > SLOW_MS
            rows.append({"i": i, "ok": int(ok), "rsp_ms": f"{ms:.3f}" if rsp else "",
                         "rsp": "" if rsp is None else rsp.hex(" ").upper()})
            if i % 100 == 0:
                print(f"{i}/{args.count}: 늦음 {slow}, 실패 {fail}")

    with open(args.csv, "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=list(rows[0].keys()))
        w.writeheader()
        w.writerows(rows)
    print(f"저장: {args.csv} ({len(rows)}줄), {SLOW_MS} ms 초과 {slow}개, 실패 {fail}개")


if __name__ == "__main__":
    main()