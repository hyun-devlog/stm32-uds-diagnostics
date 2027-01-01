#!/usr/bin/env python3
"""bcm_sim.py - Pi를 BCM(게이트웨이) 역할로 둔다 (Day 10, D-102~115)

WIN_CMD(0x2A0)를 50 ms마다 보내고, 창문 ECU의 WIN_STS(0x2A1)가 바뀔 때 출력한다.
화면 출력과 입력 명령을 모두 로그 파일에 epoch 시각과 함께 남긴다 (candump -L과 같은 시각 기준).
표준 라이브러리만 쓴다 (SocketCAN raw 소켓).

실행: python3 bcm_sim.py [로그 파일]      기본: ~/bcm_YYYYmmdd_HHMMSS.log
명령 (입력 후 Enter)
  t <0~1000>  새 목표 위치 ‰ (req_id 1 증가)       예: t 500
  o           정지 명령 (mode 0, req_id 1 증가)
  s           송신 중단 (BCM이 멈춘 상황, 실험 ②)
  r           송신 재개 (req_id는 그대로: H5)
  p           마지막 WIN_STS 출력
  q           종료
"""
import os
import socket
import struct
import sys
import threading
import time

IFACE = "can0"
CMD_ID, STS_ID = 0x2A0, 0x2A1
PERIOD_S = 0.050
FMT = "=IB3x8s"                       # struct can_frame
MODE_NAME = {0: "OFF", 1: "POS", 0x80: "TEST"}

state = {"mode": 0, "tgt": 0, "req": int(time.time()) & 0xFF,   # 시작값을 매번 다르게 (D-112)
         "alive": 0, "sending": True, "t_req": None, "run": True}
lock = threading.Lock()
log_lock = threading.Lock()
last_sts = {"raw": None, "t": 0.0}
log_f = None


def now_ms():
    return time.monotonic() * 1000.0


def log(msg):
    """화면과 파일에 같이 쓴다. 파일 줄 앞에는 candump -L과 같은 (epoch) 시각"""
    print(msg, flush=True)
    if log_f:
        with log_lock:
            log_f.write(f"({time.time():.6f}) {msg}\n")
            log_f.flush()

def stop_sending():
    """x 명령의 예약 송신 중단 (D-116)"""
    with lock:
        state["sending"] = False
    log("[cmd] 송신 중단 (예약)")

def tx_loop(sock):
    nxt = time.monotonic()
    while state["run"]:
        with lock:
            if state["sending"]:
                d = bytes([state["mode"], state["tgt"] & 0xFF, state["tgt"] >> 8,
                           state["req"], state["alive"] & 0x0F, 0, 0, 0])
                state["alive"] = (state["alive"] + 1) & 0x0F
                try:
                    sock.send(struct.pack(FMT, CMD_ID, 5, d))
                except OSError as e:             # 송신 버퍼 가득 등 (케이블 분리 시)
                    log(f"[tx] {e}")
        nxt += PERIOD_S
        dt = nxt - time.monotonic()
        if dt > 0:
            time.sleep(dt)
        else:
            nxt = time.monotonic()               # 밀리면 따라잡지 않음


def rx_loop(sock):
    sock.settimeout(0.2)
    prev = None
    while state["run"]:
        try:
            fr = sock.recv(16)
        except socket.timeout:
            continue
        can_id, dlc, data = struct.unpack(FMT, fr)
        if (can_id & 0x7FF) != STS_ID or dlc < 6:
            continue
        mode, pos, fl, req = data[0], data[1] | (data[2] << 8), data[3], data[4]
        last_sts["raw"], last_sts["t"] = (mode, pos, fl, req), now_ms()
        key = (mode, fl, req)                     # 위치는 계속 바뀌므로 비교에서 뺌
        if key != prev:
            extra = ""
            with lock:
                if state["t_req"] is not None and req == state["req"]:
                    extra = f"  (명령 → 반영 {now_ms() - state['t_req']:.1f} ms, Pi 기준)"
                    state["t_req"] = None
            log(f"[sts] mode={MODE_NAME.get(mode, mode)} pos={pos} flags=0x{fl:02X}"
                f"{' LIMIT' if fl & 1 else ''}{' LOST' if fl & 2 else ''}{' WAIT' if fl & 4 else ''}{' PINCH' if fl & 8 else ''}"
                f" req={req}{extra}")
            prev = key


def main():
    global log_f
    path = sys.argv[1] if len(sys.argv) > 1 else \
        os.path.expanduser(time.strftime("~/bcm_%Y%m%d_%H%M%S.log"))
    log_f = open(path, "a", encoding="utf-8")

    tx = socket.socket(socket.AF_CAN, socket.SOCK_RAW, socket.CAN_RAW)
    tx.bind((IFACE,))
    rx = socket.socket(socket.AF_CAN, socket.SOCK_RAW, socket.CAN_RAW)
    rx.setsockopt(socket.SOL_CAN_RAW, socket.CAN_RAW_FILTER, struct.pack("=II", STS_ID, 0x7FF))
    rx.bind((IFACE,))

    threading.Thread(target=tx_loop, args=(tx,), daemon=True).start()
    threading.Thread(target=rx_loop, args=(rx,), daemon=True).start()
    log(f"bcm_sim: {IFACE}, WIN_CMD 0x{CMD_ID:03X} / {PERIOD_S*1000:.0f} ms, 시작 req={state['req']}, 로그 {path}")

    for line in sys.stdin:
        a = line.split()
        if not a:
            continue
        if log_f:                                 # 입력한 명령도 시각과 함께 남김
            with log_lock:
                log_f.write(f"({time.time():.6f}) > {line.strip()}\n")
                log_f.flush()
        c = a[0]
        with lock:
            if c == "t" and len(a) == 2 and a[1].isdigit() and int(a[1]) <= 1000:
                state.update(mode=1, tgt=int(a[1]), req=(state["req"] + 1) & 0xFF, t_req=now_ms())
                log(f"[cmd] 목표 {state['tgt']}‰ req={state['req']}")
            elif c == "o":
                state.update(mode=0, req=(state["req"] + 1) & 0xFF, t_req=now_ms())
                log(f"[cmd] 정지 req={state['req']}")
            elif c == "x" and len(a) == 3 and a[1].isdigit() and a[2].isdigit() and int(a[1]) <= 1000:
                state.update(mode=1, tgt=int(a[1]), req=(state["req"] + 1) & 0xFF, t_req=now_ms())
                log(f"[cmd] 목표 {state['tgt']}‰ req={state['req']}, {a[2]} ms 뒤 송신 중단")
                threading.Timer(int(a[2]) / 1000.0, stop_sending).start()
            elif c == "s":
                state["sending"] = False
                log("[cmd] 송신 중단")
            elif c == "r":
                state["sending"] = True
                log(f"[cmd] 송신 재개 req={state['req']} (그대로)")
            elif c == "p":
                log(f"[sts] {last_sts['raw']} ({now_ms() - last_sts['t']:.0f} ms 전)")
            elif c == "q":
                break
            else:
                log("명령: t <0~1000> | o | s | r | p | q")
    state["run"] = False
    log_f.close()


if __name__ == "__main__":
    main()