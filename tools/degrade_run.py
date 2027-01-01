#!/usr/bin/env python3
"""degrade_run.py - 통신 열화 고장 주입과 정답 라벨 기록 (Day 13, D14, Day 19 규칙 vs ML 데이터)

Pi가 BCM 역할로 WIN_CMD(0x2A0)를 50 ms마다 보내면서, 회차마다 '누락률'을 0에서 서서히 올린다.
ECU가 통신 두절(WIN_STS LOST)을 판정하면 그 회차를 끝내고 복구한 뒤 다음 회차로 간다.
펌웨어는 바꾸지 않는다. 경고 신호(19 14, 프레임 간격 등)와 문턱은 기록을 바탕으로 PC에서 계산한다.

    python3 degrade_run.py --out ~/logs/day13_degrade              # 기본 계획 16회 (고장 12 + 대조 4)
    python3 degrade_run.py --out ~/logs/day13_test --runs 2        # 앞의 2회만 (점검용)
    python3 degrade_run.py --dry --out /tmp/dry                    # CAN 없이 가짜 ECU로 흐름 점검

출력 (접두어 --out)
  _runs.csv    회차별 조건과 정답 라벨 (열화 시작 시각, 첫 두절 시각과 그때 누락률)
  _frames.csv  50 ms 틱마다 송신 여부 (보냄 1 / 누락 0), 누락률, 회차 단계
  _sts.csv     ECU WIN_STS 수신 기록 (mode, pos, flags, req)
시각은 모두 epoch 초 (candump -L, bcm_sim 로그와 같은 기준).
"""
import argparse
import csv
import queue
import random
import socket
import struct
import sys
import threading
import time

IFACE, CMD_ID, STS_ID = "can0", 0x2A0, 0x2A1
UDS_TX, UDS_RX, PAD = 0x7E0, 0x7E8, 0xCC
PERIOD_S = 0.050
FMT = "=IB3x8s"
STS_LOST, STS_WAIT = 0x02, 0x04
TARGET_PM = 500                     # 회차 동안 창문을 500‰에 유지 (위치 오차를 함께 기록하기 위해)

# 기본 계획: (종류, 열화 구간 s, 최대 누락률). 고장 회차는 열화 속도를 바꿔 가며, 대조 회차는 낮은 누락률 유지
PLAN = ([("fault", 20, 0.6), ("fault", 30, 0.6), ("fault", 45, 0.6)] * 4
        + [("control", 40, 0.02)] * 4)
BASE_S, HOLD_S, AFTER_LOST_S, RECOVER_S = 10.0, 5.0, 1.0, 5.0


# ---------------------------------------------------------------- 실제 CAN
class CanLink:
    def __init__(self):
        self.tx = socket.socket(socket.AF_CAN, socket.SOCK_RAW, socket.CAN_RAW)
        self.tx.bind((IFACE,))
        self.rx = socket.socket(socket.AF_CAN, socket.SOCK_RAW, socket.CAN_RAW)
        self.rx.setsockopt(socket.SOL_CAN_RAW, socket.CAN_RAW_FILTER, struct.pack("=II", STS_ID, 0x7FF))
        self.rx.bind((IFACE,))
        self.rx.settimeout(0.2)
        self.q = queue.Queue()
        self.run = True
        self.tx_err = 0
        threading.Thread(target=self._rx_loop, daemon=True).start()

    def _rx_loop(self):
        while self.run:
            try:
                fr = self.rx.recv(16)
            except socket.timeout:
                continue
            can_id, dlc, d = struct.unpack(FMT, fr)
            if (can_id & 0x7FF) == STS_ID and dlc >= 6:
                self.q.put((time.time(), d[0], d[1] | (d[2] << 8), d[3], d[4]))

    def send_cmd(self, d):
        try:
            self.tx.send(struct.pack(FMT, CMD_ID, 5, d))
        except OSError:
            self.tx_err += 1

    def poll(self):
        out = []
        while True:
            try:
                out.append(self.q.get_nowait())
            except queue.Empty:
                return out

    def uds(self, hexstr):
        SOL_ISOTP = getattr(socket, "SOL_CAN_BASE", 100) + socket.CAN_ISOTP
        with socket.socket(socket.AF_CAN, socket.SOCK_DGRAM, socket.CAN_ISOTP) as s:
            s.setsockopt(SOL_ISOTP, 1, struct.pack("=IIBBBB", 0x004, 0, 0, PAD, 0, 0))
            s.bind((IFACE, UDS_RX, UDS_TX))
            s.settimeout(0.03)              # 응답이 늦어도 WIN_CMD 주기를 깨지 않게 짧게
            s.send(bytes.fromhex(hexstr))
            try:
                return s.recv(4095)
            except socket.timeout:
                return None

    def now(self):
        return time.time()

    def sleep_until(self, t):
        dt = t - time.time()
        if dt > 0:
            time.sleep(dt)


# ---------------------------------------------------------------- 가짜 ECU (흐름 점검용)
class FakeLink:
    """마지막 수신 뒤 150 ms가 지나면 LOST, 새 req를 받을 때까지 WAIT. 시간은 즉시 흐른다."""
    def __init__(self):
        self.t = 1.8e9
        self.last_rx, self.lost, self.wait, self.req = None, False, True, None
        self.mode, self.next_sts, self.tx_err = 0, self.t, 0

    def send_cmd(self, d):
        self.last_rx = self.t
        if d[3] != self.req:
            self.req, self.wait, self.lost = d[3], False, False
            self.mode = d[0]

    def poll(self):
        out = []
        if self.last_rx is not None and self.t - self.last_rx >= 0.150 and not self.lost:
            self.lost, self.wait, self.mode = True, True, 0
        while self.next_sts <= self.t:
            fl = (STS_LOST if self.lost else 0) | (STS_WAIT if self.wait else 0)
            out.append((self.next_sts, self.mode, TARGET_PM, fl, self.req or 0))
            self.next_sts += PERIOD_S
        return out

    def uds(self, hexstr):
        return b"\x54" if hexstr.startswith("14") else None

    def now(self):
        return self.t

    def sleep_until(self, t):
        self.t = max(self.t, t)


# ---------------------------------------------------------------- 실행
def main():
    ap = argparse.ArgumentParser(description="통신 열화 고장 주입")
    ap.add_argument("--out", required=True, help="출력 파일 접두어 (예: ~/logs/day13_degrade)")
    ap.add_argument("--runs", type=int, default=len(PLAN), help=f"앞에서부터 몇 회 (기본 {len(PLAN)})")
    ap.add_argument("--seed", type=int, default=1301, help="누락 난수 시드 (회차마다 seed+회차)")
    ap.add_argument("--dry", action="store_true", help="CAN 없이 가짜 ECU로 점검")
    args = ap.parse_args()
    out = args.out.replace("~", __import__("os").path.expanduser("~"), 1)

    link = FakeLink() if args.dry else CanLink()
    f_runs = open(out + "_runs.csv", "w", newline="")
    f_frm = open(out + "_frames.csv", "w", newline="")
    f_sts = open(out + "_sts.csv", "w", newline="")
    w_runs = csv.writer(f_runs)
    w_frm = csv.writer(f_frm)
    w_sts = csv.writer(f_sts)
    w_runs.writerow(["run", "kind", "ramp_s", "pmax", "seed", "base_start", "onset", "first_lost",
                     "lost_after_onset_s", "p_at_lost", "dropped", "sent", "longest_gap_ms", "end"])
    w_frm.writerow(["t", "run", "phase", "p", "sent", "alive"])
    w_sts.writerow(["t", "run", "mode", "pos", "flags", "req"])

    req = int(link.now()) & 0xFF
    alive = 0
    cur = {"run": 0}

    def tick(t_next, run, phase, p, rng):
        """한 주기: 누락 여부를 정하고 보내거나 건너뛴다. WIN_STS를 기록한다. LOST 여부를 돌려준다."""
        nonlocal alive
        link.sleep_until(t_next)
        sent = 1 if rng.random() >= p else 0
        if sent:
            link.send_cmd(bytes([1, TARGET_PM & 0xFF, TARGET_PM >> 8, req, alive, 0, 0, 0]))
        w_frm.writerow([f"{link.now():.6f}", run, phase, f"{p:.4f}", sent, alive])
        alive = (alive + 1) & 0x0F
        lost = False
        for (t, mode, pos, fl, rq) in link.poll():
            w_sts.writerow([f"{t:.6f}", cur["run"], mode, pos, fl, rq])
            if fl & STS_LOST:
                lost = True
        return sent, lost

    print(f"degrade_run: {args.runs}회, 출력 {out}_*.csv{' (dry)' if args.dry else ''}", flush=True)
    t_next = link.now()
    for i, (kind, ramp_s, pmax) in enumerate(PLAN[:args.runs], start=1):
        cur["run"] = i
        rng = random.Random(args.seed + i)
        req = (req + 1) & 0xFF                                 # 새 req: 두절 뒤 재구동 (D-105)
        base_start = link.now()
        # 1) 정상 구간: 누락 없음. 시작 직후 DTC를 지워 회차마다 U0140-87을 새로 본다
        t_next = link.now()
        end_base = base_start + BASE_S
        cleared = False
        while link.now() < end_base:
            t_next += PERIOD_S
            tick(t_next, i, "base", 0.0, rng)
            if not cleared and link.now() - base_start > 2.0:
                link.uds("14 FF FF FF")
                cleared = True
        # 2) 열화 구간: 누락률을 0 → pmax로 선형 증가, 이후 HOLD_S 유지
        onset = link.now()
        first_lost, p_lost, dropped, sent_n, last_sent, gap_max = None, None, 0, 0, onset, 0.0
        end = "no_lost"
        while True:
            el = link.now() - onset
            if first_lost is None and el > ramp_s + HOLD_S:
                break
            if first_lost is not None and link.now() - first_lost > AFTER_LOST_S:
                end = "lost"
                break
            p = pmax * min(1.0, el / ramp_s)
            t_next += PERIOD_S
            s, lost = tick(t_next, i, "ramp", p, rng)
            if s:
                gap_max = max(gap_max, (link.now() - last_sent) * 1000.0)
                last_sent = link.now()
                sent_n += 1
            else:
                dropped += 1
            if lost and first_lost is None:
                first_lost, p_lost = link.now(), p
        # 3) 복구: 누락 없이 새 req로 다시 시작
        req = (req + 1) & 0xFF
        end_rec = link.now() + RECOVER_S
        while link.now() < end_rec:
            t_next += PERIOD_S
            tick(t_next, i, "recover", 0.0, rng)
        w_runs.writerow([i, kind, ramp_s, pmax, args.seed + i, f"{base_start:.6f}", f"{onset:.6f}",
                         f"{first_lost:.6f}" if first_lost else "",
                         f"{first_lost - onset:.2f}" if first_lost else "",
                         f"{p_lost:.3f}" if p_lost is not None else "",
                         dropped, sent_n, f"{gap_max:.0f}", end])
        for f in (f_runs, f_frm, f_sts):
            f.flush()
        msg = (f"두절 {first_lost - onset:5.1f} s 뒤 (누락률 {p_lost:.2f})" if first_lost
               else "두절 없음")
        print(f"[{i:2d}/{args.runs}] {kind:7s} 열화 {ramp_s:2d} s → {pmax:.2f}: {msg}, "
              f"누락 {dropped}/{dropped + sent_n}, 최대 간격 {gap_max:.0f} ms", flush=True)

    if isinstance(link, CanLink):
        link.run = False
        print(f"송신 오류 {link.tx_err}회", flush=True)
    for f in (f_runs, f_frm, f_sts):
        f.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())