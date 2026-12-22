#!/usr/bin/env python3
"""UDS 테스터 v0.1

요청 하나를 ISO-TP로 보내고, 응답을 기대값(diag-spec)과 비교해 PASS/FAIL을 낸다.
리눅스 커널 ISO-TP 소켓을 쓰므로 Raspberry Pi(리눅스)에서 실행한다.
"""
import socket
import struct
import sys
import time

# ---- 버스 설정 (diag-spec 1절) ----
IFACE = "can0"
TX_ID = 0x7E0          # 물리 주소 요청
RX_ID = 0x7E8          # 응답
PAD = 0xCC             # 패딩 값 (보드 ISOTP_PAD_BYTE와 같게)
TIMEOUT_S = 1.0        # 응답을 기다리는 최대 시간 (v0.1: P2보다 넉넉히)

# ---- 커널 ISO-TP 소켓 옵션 (include/uapi/linux/can/isotp.h) ----
SOL_CAN_ISOTP = getattr(socket, "SOL_CAN_BASE", 100) + socket.CAN_ISOTP
CAN_ISOTP_OPTS = 1
CAN_ISOTP_TX_PADDING = 0x004


def open_isotp(iface, tx_id, rx_id, pad):
    """tx_id로 보내고 rx_id로 받는 ISO-TP 소켓을 연다."""
    s = socket.socket(socket.AF_CAN, socket.SOCK_DGRAM, socket.CAN_ISOTP)
    # struct can_isotp_options: flags, frame_txtime, ext_address,
    #                           txpad_content, rxpad_content, rx_ext_address
    opts = struct.pack("=IIBBBB", CAN_ISOTP_TX_PADDING, 0, 0, pad, 0, 0)
    s.setsockopt(SOL_CAN_ISOTP, CAN_ISOTP_OPTS, opts)
    s.bind((iface, rx_id, tx_id))      # 주소 순서: (인터페이스, 받는 ID, 보내는 ID)
    s.settimeout(TIMEOUT_S)
    return s


def request(sock, req):
    """요청을 보내고 응답을 기다린다. (응답 또는 None, 걸린 시간 ms)"""
    t0 = time.monotonic()
    sock.send(req)
    try:
        rsp = sock.recv(4095)
    except socket.timeout:
        rsp = None
    return rsp, (time.monotonic() - t0) * 1000.0


# ---- 시험 하나 (기대값은 diag-spec 6절에서) ----
TEST = {
    "name": "test_hw_rdbi_vin",
    "req_id": "REQ-DIAG-009",
    "request": bytes.fromhex("22 F1 90"),
    "expect": bytes.fromhex("62 F1 90") + b"LRNUDS12345678901",
}


def hexs(b):
    return "없음" if b is None else b.hex(" ").upper()


def main():
    with open_isotp(IFACE, TX_ID, RX_ID, PAD) as s:
        rsp, ms = request(s, TEST["request"])

    ok = rsp == TEST["expect"]
    print(f"{'PASS' if ok else 'FAIL'}  {TEST['name']}  ({TEST['req_id']})  {ms:.1f} ms")
    if not ok:
        print(f"  요청: {hexs(TEST['request'])}")
        print(f"  기대: {hexs(TEST['expect'])}")
        print(f"  실제: {hexs(rsp)}")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())