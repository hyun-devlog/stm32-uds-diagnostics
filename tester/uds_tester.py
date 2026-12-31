#!/usr/bin/env python3
"""UDS 테스터 v0.3

시나리오(요청 → 기대 응답) 목록을 차례로 보내고, 응답을 기대값(diag-spec)과 비교해 PASS/FAIL을 낸다.
리눅스 커널 ISO-TP 소켓을 쓰므로 Raspberry Pi(리눅스)에서 실행한다.

    python3 uds_tester.py                          # 1회, 시나리오별 출력
    python3 uds_tester.py --repeat 30 --csv r.csv  # 30회 반복, 요청마다 한 줄씩 CSV 저장
"""
import argparse
import csv
import socket
import struct
import sys
import time
import errno

# ---- 버스 설정 (diag-spec 1절) ----
IFACE = "can0"
PHYS_ID = 0x7E0        # 물리 주소 요청
FUNC_ID = 0x7DF        # 기능 주소 요청
RX_ID = 0x7E8          # 응답
PAD = 0xCC             # 패딩 값 (보드 ISOTP_PAD_BYTE와 같게)
TIMEOUT_S = 1.0        # 응답이 와야 하는 요청: 기다리는 최대 시간 (P2보다 넉넉히)
NO_RSP_WAIT_S = 0.2    # 응답이 없어야 하는 요청: 이만큼 기다려도 안 오면 "없음" (P2 50 ms의 4배)
RESET_WAIT_S = 0.5     # 0x11 리셋 뒤 다음 요청까지 (보드가 다시 받을 수 있을 때까지, 측정 전 가정값)

# ---- 커널 ISO-TP 소켓 옵션 (include/uapi/linux/can/isotp.h) ----
SOL_CAN_ISOTP = getattr(socket, "SOL_CAN_BASE", 100) + socket.CAN_ISOTP
CAN_ISOTP_OPTS = 1
CAN_ISOTP_TX_PADDING = 0x004

VIN = b"LRNUDS12345678901"
SW_VER = b"SW 0.4.0"
DSC_TIMING = bytes.fromhex("00 32 01 F4")   # P2 50 ms, P2* 500 x 10 ms (REQ-DIAG-002)
NONE = None                                  # 기대값: 응답 없음


def h(s):
    return bytes.fromhex(s)


# ---- 시나리오 (기대값은 코드가 아니라 diag-spec 4절에서) ----
# (이름, 요구사항, 주소, 요청, 기대, 일치 방식, 다음 요청 전 대기 s)
#   일치 방식: "eq" 정확히 같음, "prefix" 앞부분만 비교 (값이 바뀌는 데이터)
SCENARIO = [
    # 세션과 기본 서비스
    ("dsc_default",          "REQ-DIAG-002", PHYS_ID, h("10 01"), h("50 01") + DSC_TIMING, "eq", 0),
    ("tester_present",       "REQ-DIAG-004", PHYS_ID, h("3E 00"), h("7E 00"), "eq", 0),
    ("rdbi_vin",             "REQ-DIAG-009", PHYS_ID, h("22 F1 90"), h("62 F1 90") + VIN, "eq", 0),
    ("rdbi_pos_default",     "REQ-DIAG-011", PHYS_ID, h("22 01 01"), h("7F 22 31"), "eq", 0),
    ("sa_default",           "REQ-DIAG-022", PHYS_ID, h("27 01"), h("7F 27 7F"), "eq", 0),
    ("rc_default",           "REQ-DIAG-023", PHYS_ID, h("31 01 02 01"), h("7F 31 7F"), "eq", 0),
    ("dsc_extended",         "REQ-DIAG-002", PHYS_ID, h("10 03"), h("50 03") + DSC_TIMING, "eq", 0),
    ("rdbi_pos_extended",    "REQ-DIAG-011", PHYS_ID, h("22 01 01"), h("62 01 01"), "prefix", 0),
    ("rc_locked",            "REQ-DIAG-023", PHYS_ID, h("31 01 02 01"), h("7F 31 33"), "eq", 0),
    # 여러 DID: 응답 49 B = FF 1 + CF 7. 커널 FC의 STmin 0에서 CF 순서(TXFP) 회귀 시험
    ("rdbi_multi_cf",        "REQ-DIAG-008", PHYS_ID, h("22 F1 90 F1 95 F1 90"),
     h("62 F1 90") + VIN + h("F1 95") + SW_VER + h("F1 90") + VIN, "eq", 0),
    # 0x11 ECUReset
    ("ecu_reset",            "REQ-DIAG-018", PHYS_ID, h("11 01"), h("51 01"), "eq", RESET_WAIT_S),
    ("session_after_reset",  "REQ-DIAG-018", PHYS_ID, h("22 01 01"), h("7F 22 31"), "eq", 0),
    # 리셋 뒤 고장·확정 DTC 0건 (마스크 09, D-135). 마스크 FF는 미시험 비트(0x50)도 세므로 bcm_sim 유무에 따라 달라짐
    ("dtc_after_reset",      "REQ-DIAG-015", PHYS_ID, h("19 01 09"), h("59 01 7F 04 00 00"), "eq", 0),
    # 미시험 DTC 수: --bcm off면 U0140-87(0x50) 1건, on이면 0건 (D-110, D-135). 기대값은 main()에서 채움
    ("dtc_untested",         "REQ-DIAG-015", PHYS_ID, h("19 01 50"), "BCM_UNTESTED", "eq", 0),
    ("rdtc_snap_none",       "REQ-DIAG-024", PHYS_ID, h("19 04 96 01 1C 01"), h("59 04 96 01 1C"), "prefix", 0),
    ("rdtc_snap_bad_dtc",    "REQ-DIAG-024", PHYS_ID, h("19 04 12 34 56 01"), h("7F 19 31"), "eq", 0),
    ("ecu_reset_soft",       "REQ-DIAG-018", PHYS_ID, h("11 03"), h("7F 11 12"), "eq", 0),
    ("ecu_reset_length",     "REQ-DIAG-018", PHYS_ID, h("11 01 00"), h("7F 11 13"), "eq", 0),
    ("ecu_reset_suppressed", "REQ-DIAG-018", PHYS_ID, h("11 81"), NONE, "eq", RESET_WAIT_S),
    # 기능 주소 (0x7DF)
    ("func_tp_suppressed",   "REQ-DIAG-005", FUNC_ID, h("3E 80"), NONE, "eq", 0),
    ("func_tp",              "REQ-DIAG-004", FUNC_ID, h("3E 00"), h("7E 00"), "eq", 0),
    ("func_sid_unsupported", "REQ-DIAG-007", FUNC_ID, h("23 00"), NONE, "eq", 0),
    ("phys_sid_unsupported", "REQ-DIAG-006", PHYS_ID, h("23 00"), h("7F 23 11"), "eq", 0),
    ("func_length_error",    "REQ-DIAG-007", FUNC_ID, h("3E 80 00"), h("7F 3E 13"), "eq", 0),
    ("func_reset_soft",      "REQ-DIAG-007", FUNC_ID, h("11 03"), NONE, "eq", 0),
    ("func_reset",           "REQ-DIAG-018", FUNC_ID, h("11 01"), h("51 01"), "eq", RESET_WAIT_S),
    # DTC 삭제
    ("clear_dtc",            "REQ-DIAG-017", PHYS_ID, h("14 FF FF FF"), h("54"), "eq", 0),
]


def open_isotp(iface, tx_id, rx_id, pad, timeout):
    """tx_id로 보내고 rx_id로 받는 ISO-TP 소켓을 연다."""
    s = socket.socket(socket.AF_CAN, socket.SOCK_DGRAM, socket.CAN_ISOTP)
    # struct can_isotp_options: flags, frame_txtime, ext_address,
    #                           txpad_content, rxpad_content, rx_ext_address
    opts = struct.pack("=IIBBBB", CAN_ISOTP_TX_PADDING, 0, 0, pad, 0, 0)
    s.setsockopt(SOL_CAN_ISOTP, CAN_ISOTP_OPTS, opts)
    s.bind((iface, rx_id, tx_id))      # 주소 순서: (인터페이스, 받는 ID, 보내는 ID)
    s.settimeout(timeout)
    return s


def request(tx_id, req, expect_none):
    """요청 하나마다 소켓을 새로 열고 닫는다. (응답 또는 None, 걸린 시간 ms, 오류 또는 None)"""
    timeout = NO_RSP_WAIT_S if expect_none else TIMEOUT_S
    with open_isotp(IFACE, tx_id, RX_ID, PAD, timeout) as s:
        t0 = time.monotonic()
        s.send(req)
        err = None
        try:
            rsp = s.recv(4095)
        except socket.timeout:
            rsp = None
        except OSError as e:           # 커널 ISO-TP가 수신 실패를 알림 (예: EILSEQ = CF 순번 오류)
            rsp, err = None, errno.errorcode.get(e.errno, str(e.errno))
        return rsp, (time.monotonic() - t0) * 1000.0, err


def matches(rsp, expect, mode):
    if expect is None:
        return rsp is None
    if rsp is None:
        return False
    return rsp == expect if mode == "eq" else rsp.startswith(expect)


def hexs(b):
    return "없음" if b is None else b.hex(" ").upper()


def run_once(run_no, verbose, rows):
    """시나리오 전체를 한 번 실행한다. (PASS 수, 걸린 시간 s)"""
    n_pass = 0
    t_start = time.monotonic()
    for name, req_id, tx_id, req, expect, mode, wait_s in SCENARIO:
        rsp, ms, err = request(tx_id, req, expect is None)
        ok = err is None and matches(rsp, expect, mode)
        n_pass += ok
        addr = "func" if tx_id == FUNC_ID else "phys"
        rows.append({
            "run": run_no, "name": name, "req_id": req_id, "addr": addr,
            "sid": f"{req[0]:02X}", "expect_none": int(expect is None), "ok": int(ok),
            "rsp_ms": "" if rsp is None else f"{ms:.3f}",
            "rsp_len": 0 if rsp is None else len(rsp),
            "rsp": "" if rsp is None else rsp.hex(" ").upper(),
            "err": err or "",
        })
        if verbose or not ok:
            shown = "-" if rsp is None else f"{ms:.1f} ms"
            print(f"{'PASS' if ok else 'FAIL'}  {name:<22} {req_id}  {addr}  {shown}")
            if not ok:
                actual = f"수신 오류 {err}" if err else hexs(rsp)
                print(f"      요청: {hexs(req)}  기대: {hexs(expect)}  실제: {actual}")
        if wait_s:
            time.sleep(wait_s)
    return n_pass, time.monotonic() - t_start


def main():
    ap = argparse.ArgumentParser(description="UDS 시나리오 테스터")
    ap.add_argument("--repeat", type=int, default=1, help="전체 시나리오 반복 횟수 (기본 1)")
    ap.add_argument("--csv", help="요청마다 한 줄씩 결과를 저장할 CSV 파일")
    ap.add_argument("--gap", type=float, default=1.0, help="반복 사이 대기 s (기본 1.0)")
    ap.add_argument("--bcm", choices=["on", "off"], required=True,
                    help="bcm_sim(WIN_CMD 송신) 실행 여부. dtc_untested의 기대 개수가 달라진다 (D-135)")
    args = ap.parse_args()

    global SCENARIO
    n_untested = 1 if args.bcm == "off" else 0
    SCENARIO = [sc[:4] + (h("59 01 7F 04 00") + bytes([n_untested]),) + sc[5:]
                if sc[4] == "BCM_UNTESTED" else sc for sc in SCENARIO]
    print(f"bcm_sim {args.bcm}: dtc_untested 기대 {n_untested}건")

    rows, totals, all_ok = [], [], True
    n = len(SCENARIO)
    for run_no in range(1, args.repeat + 1):
        n_pass, total_s = run_once(run_no, args.repeat == 1, rows)
        totals.append(total_s)
        all_ok &= (n_pass == n)
        print(f"run {run_no}/{args.repeat}: {n_pass}/{n} PASS, {total_s:.2f} s")
        if run_no < args.repeat:
            time.sleep(args.gap)

    if args.csv:
        with open(args.csv, "w", newline="") as f:
            w = csv.DictWriter(f, fieldnames=list(rows[0].keys()))
            w.writeheader()
            w.writerows(rows)
        print(f"저장: {args.csv} ({len(rows)}줄)")

    if args.repeat > 1:
        print(f"\n{args.repeat}회: 전체 시간 평균 {sum(totals) / len(totals):.2f} s, "
              f"최소 {min(totals):.2f} s, 최대 {max(totals):.2f} s, "
              f"모두 PASS {'예' if all_ok else '아니요'}")
    return 0 if all_ok else 1


if __name__ == "__main__":
    sys.exit(main())