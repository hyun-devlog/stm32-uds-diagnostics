#!/usr/bin/env python3
"""sa_check.py - 0x27 SecurityAccess와 0x31 원점 설정 보드 검증 (Day 12, 이슈 #12)

    python3 sa_check.py --seeds 100 --csv ~/logs/day12_seeds.csv   # H5: Seed 100회, 중복 수
    python3 sa_check.py --seeds 0 --unlock --zero                   # 해제 → 31 01 02 01 (정지 상태)
    python3 sa_check.py --seeds 0 --unlock --zero --zero-count 20   # 이동 중에 반복 (bcm_sim 't 1000' 뒤 바로)

확장 세션(10 03)에서 하나의 ISO-TP 소켓으로 요청한다. Key 식은 security.c의 sec_compute_key와 같다 (D-123).
"""
import argparse
import csv
import socket
import struct
import sys
import time

IFACE, TX_ID, RX_ID, PAD = "can0", 0x7E0, 0x7E8, 0xCC
SOL_CAN_ISOTP = getattr(socket, "SOL_CAN_BASE", 100) + socket.CAN_ISOTP
CAN_ISOTP_OPTS, CAN_ISOTP_TX_PADDING = 1, 0x004
SEC_SECRET, SEC_OFFSET = 0x5A3C96E1, 0x13572468


def compute_key(seed):
    """security.c sec_compute_key와 같은 식: ROTL7(seed ^ SECRET) + OFFSET"""
    x = (seed ^ SEC_SECRET) & 0xFFFFFFFF
    x = ((x << 7) | (x >> 25)) & 0xFFFFFFFF
    return (x + SEC_OFFSET) & 0xFFFFFFFF


def open_isotp(timeout=1.0):
    s = socket.socket(socket.AF_CAN, socket.SOCK_DGRAM, socket.CAN_ISOTP)
    s.setsockopt(SOL_CAN_ISOTP, CAN_ISOTP_OPTS, struct.pack("=IIBBBB", CAN_ISOTP_TX_PADDING, 0, 0, PAD, 0, 0))
    s.bind((IFACE, RX_ID, TX_ID))
    s.settimeout(timeout)
    return s


def req(s, hexstr, show=True):
    """요청 하나. (응답 bytes 또는 None, ms)"""
    b = bytes.fromhex(hexstr)
    t0 = time.monotonic()
    s.send(b)
    try:
        r = s.recv(4095)
    except socket.timeout:
        r = None
    ms = (time.monotonic() - t0) * 1000.0
    if show:
        print(f"  {b.hex(' ').upper():<14} → {'없음' if r is None else r.hex(' ').upper()}  ({ms:.1f} ms)")
    return r, ms


def seed_of(r):
    return int.from_bytes(r[2:6], "big") if r and len(r) == 6 and r[:2] == b"\x67\x01" else None


def collect_seeds(s, n, csv_path):
    print(f"[H5] 27 01 x {n}")
    rows, seeds, nrc = [], [], {}
    while len(seeds) < n:
        r, ms = req(s, "27 01", show=False)
        sd = seed_of(r)
        if sd is None:
            code = "timeout" if r is None else (f"NRC {r[2]:02X}" if r[0] == 0x7F else r.hex(" "))
            nrc[code] = nrc.get(code, 0) + 1
            if r is not None and r[0] == 0x7F and r[2] == 0x37:      # 부팅 직후 지연 (D-120): 기다렸다 다시
                time.sleep(1.0)
                continue
            if sum(nrc.values()) > n:                                # 계속 실패하면 멈춤
                break
            continue
        seeds.append(sd)
        rows.append({"i": len(seeds), "seed": f"{sd:08X}", "ms": f"{ms:.3f}"})
        if len(seeds) % 10 == 0:
            req(s, "3E 80", show=False)                              # S3 유지
    uniq = len(set(seeds))
    ones = sum(bin(x).count("1") for x in seeds)
    print(f"  받은 Seed {len(seeds)}개, 서로 다른 값 {uniq}개, 중복 {len(seeds) - uniq}개")
    if seeds:
        print(f"  1인 비트 비율 {ones / (32 * len(seeds)):.3f} (이론값 0.5), 0x00000000 {seeds.count(0)}개")
        print(f"  처음 5개: {' '.join(f'{x:08X}' for x in seeds[:5])}")
    if nrc:
        print(f"  Seed가 아닌 응답: {nrc}")
    if csv_path:
        with open(csv_path, "w", newline="") as f:
            w = csv.DictWriter(f, fieldnames=["i", "seed", "ms"])
            w.writeheader()
            w.writerows(rows)
        print(f"  저장: {csv_path}")


def unlock(s):
    print("[해제] 27 01 → Key → 27 02")
    for _ in range(15):
        r, _ = req(s, "27 01")
        if r and r[0] == 0x7F and r[2] == 0x37:          # 부팅 직후 지연 (D-120)
            time.sleep(1.0)
            continue
        if r and r[0] == 0x7F and r[2] == 0x22:          # RNG Seed 오류로 거절 (D-133): 회복됐으니 다시
            time.sleep(0.02)
            continue
        break
    sd = seed_of(r)
    if sd is None:
        print("  Seed를 받지 못함")
        return False
    key = compute_key(sd)
    print(f"  Seed {sd:08X} → Key {key:08X}")
    r, _ = req(s, f"27 02 {key:08X}")
    ok = r == b"\x67\x02"
    r2, _ = req(s, "27 01")
    print(f"  해제 {'성공' if ok else '실패'}, 해제 뒤 Seed {'0 (정상)' if r2 == bytes.fromhex('67 01 00 00 00 00') else '0 아님'}")
    return ok


def zero(s, count, every):
    print(f"[원점] 31 01 02 01 x {count} (간격 {every} s)")
    req(s, "22 01 01")
    res = {}
    for i in range(count):
        r, _ = req(s, "31 01 02 01")
        k = "없음" if r is None else ("71" if r[0] == 0x71 else f"7F {r[2]:02X}" if r[0] == 0x7F else r.hex(" "))
        res[k] = res.get(k, 0) + 1
        req(s, "22 01 01")
        if i + 1 < count:
            req(s, "3E 80", show=False)
            time.sleep(every)
    print(f"  결과: {res}")


def main():
    ap = argparse.ArgumentParser(description="0x27·0x31 보드 검증")
    ap.add_argument("--seeds", type=int, default=100, help="Seed 수집 횟수 (0이면 건너뜀)")
    ap.add_argument("--csv", help="Seed를 저장할 CSV")
    ap.add_argument("--unlock", action="store_true", help="Key를 계산해 보안 해제")
    ap.add_argument("--zero", action="store_true", help="해제 뒤 31 01 02 01 (원점 설정)")
    ap.add_argument("--zero-count", type=int, default=1)
    ap.add_argument("--zero-every", type=float, default=0.1)
    args = ap.parse_args()

    assert compute_key(0x11223344) == 0xA2A9F70D, "Key 식이 security.c와 다름"
    with open_isotp() as s:
        print("[세션] 10 03")
        r, _ = req(s, "10 03")
        if not r or r[0] != 0x50:
            print("확장 세션 진입 실패")
            return 1
        if args.seeds:
            collect_seeds(s, args.seeds, args.csv)
        if args.unlock and not unlock(s):
            return 1
        if args.zero:
            zero(s, args.zero_count, args.zero_every)
    return 0


if __name__ == "__main__":
    sys.exit(main())