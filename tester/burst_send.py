"""0x7E0으로 순번(앞 4바이트, 리틀 엔디언)을 담은 프레임을 보낸다.
사용: python burst_send.py <개수> <간격_ms>"""
import struct
import sys
import time

import can

n = int(sys.argv[1])
gap_ms = float(sys.argv[2])

with can.Bus(interface="socketcan", channel="can0") as bus:
    t0 = time.perf_counter()
    for i in range(n):
        msg = can.Message(arbitration_id=0x7E0, is_extended_id=False,
                          data=struct.pack("<II", i, 0))
        bus.send(msg, timeout=1.0)          # 송신 큐가 차면 최대 1초 기다림
        if gap_ms > 0:
            time.sleep(gap_ms / 1000)
    print(f"sent {n} frames in {time.perf_counter() - t0:.3f} s")
