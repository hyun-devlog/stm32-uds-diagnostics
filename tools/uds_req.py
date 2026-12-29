#!/usr/bin/env python3
"""uds_req.py - 진단 요청 하나를 보내고 응답을 출력한다 (Day 10 실험 ③)

    python3 uds_req.py 19 02 08                 # 물리 주소 0x7E0 → 응답 0x7E8
    python3 uds_req.py -o ~/day10_dtc.log 19 02 08   # 결과를 epoch 시각과 함께 파일에도 남김

uds_tester.py와 같은 커널 ISO-TP 소켓 설정(패딩 0xCC)을 쓴다. 0x59 02 응답은 DTC 목록으로 풀어서 보여 준다.
"""
import argparse
import socket
import struct
import time

IFACE, TX_ID, RX_ID, PAD = "can0", 0x7E0, 0x7E8, 0xCC
SOL_CAN_ISOTP = getattr(socket, "SOL_CAN_BASE", 100) + socket.CAN_ISOTP
CAN_ISOTP_OPTS, CAN_ISOTP_TX_PADDING = 1, 0x004
ST_BITS = ["TF", "TFTOC", "PDTC", "CDTC", "TNCSLC", "TFSLC", "TNCTOC", "WIR"]


def dtc_name(code):
    """3바이트 DTC → 'U0140-87' 형식 (상위 2비트: P/C/B/U)"""
    hi = code >> 16
    return "PCBU"[hi >> 6] + f"{(hi >> 4) & 3}{hi & 0xF:X}{(code >> 8) & 0xFF:02X}-{code & 0xFF:02X}"


def decode(rsp):
    if len(rsp) >= 6 and rsp[0] == 0x59 and rsp[1] == 0x04:        # 19 04 Freeze Frame (Day 11)
        code = int.from_bytes(rsp[2:5], "big")
        out = [f"  {dtc_name(code)} status 0x{rsp[5]:02X}"]
        i = 6
        while i + 4 + 11 <= len(rsp):
            rec, did, d = rsp[i], int.from_bytes(rsp[i + 2:i + 4], "big"), rsp[i + 4:i + 15]
            if did == 0x0120:
                pos = int.from_bytes(d[0:2], "big", signed=True)
                duty = int.from_bytes(d[2:4], "big", signed=True)
                dc = int.from_bytes(d[4:6], "big", signed=True)
                t = int.from_bytes(d[7:11], "big")
                out.append(f"  기록 0x{rec:02X}: 위치 {pos}‰ 듀티 {duty}‰ 5ms 변화 {dc} 플래그 0x{d[6]:02X} 시각 {t} ms")
            i += 15
        if len(out) == 1:
            out.append("  (저장된 기록 없음)")
        return "\n".join(out)
    
    if len(rsp) >= 3 and rsp[0] == 0x59 and rsp[1] == 0x02:
        out = [f"  availability mask 0x{rsp[2]:02X}"]
        for i in range(3, len(rsp) - 3, 4):
            code = int.from_bytes(rsp[i:i + 3], "big")
            st = rsp[i + 3]
            bits = " ".join(n for b, n in enumerate(ST_BITS) if st & (1 << b))
            out.append(f"  {dtc_name(code)} (0x{code:06X}) status 0x{st:02X} [{bits}]")
        if len(out) == 1:
            out.append("  (조건에 맞는 DTC 없음)")
        return "\n".join(out)
    if len(rsp) >= 3 and rsp[0] == 0x7F:
        return f"  부정 응답: SID 0x{rsp[1]:02X}, NRC 0x{rsp[2]:02X}"
    return ""


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("-o", help="결과를 덧붙여 쓸 로그 파일")
    ap.add_argument("req", nargs="+", help="요청 바이트 (16진수, 예: 19 02 08)")
    a = ap.parse_args()
    req = bytes.fromhex("".join(a.req))

    s = socket.socket(socket.AF_CAN, socket.SOCK_DGRAM, socket.CAN_ISOTP)
    s.setsockopt(SOL_CAN_ISOTP, CAN_ISOTP_OPTS,
                 struct.pack("=IIBBBB", CAN_ISOTP_TX_PADDING, 0, 0, PAD, 0, 0))
    s.bind((IFACE, RX_ID, TX_ID))
    s.settimeout(1.0)
    t0 = time.monotonic()
    s.send(req)
    try:
        rsp = s.recv(4095)
        line = f"> {req.hex(' ').upper()}\n< {rsp.hex(' ').upper()}  ({(time.monotonic() - t0) * 1000:.1f} ms)"
        dec = decode(rsp)
        if dec:
            line += "\n" + dec
    except socket.timeout:
        line = f"> {req.hex(' ').upper()}\n< (응답 없음, 1 s)"
    s.close()
    print(line)
    if a.o:
        with open(a.o, "a", encoding="utf-8") as f:
            f.write(f"({time.time():.6f})\n{line}\n")


if __name__ == "__main__":
    main()