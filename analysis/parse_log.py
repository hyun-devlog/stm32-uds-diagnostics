"""candump -L 로그를 pandas DataFrame으로 읽는다."""
import sys
import can
import pandas as pd


def load_candump(path: str) -> pd.DataFrame:
    rows = []
    for msg in can.CanutilsLogReader(path):
        rows.append({
            "t": msg.timestamp,                          # 초 (Pi 기록 시각)
            "id": msg.arbitration_id,                    # CAN ID (정수)
            "dlc": msg.dlc,
            "data": msg.data.hex(" ").upper() if msg.data else "",
            "rtr": msg.is_remote_frame,
            "err": msg.is_error_frame,
        })
    df = pd.DataFrame(rows)
    if not df.empty:
        df["t_rel"] = df["t"] - df["t"].iloc[0]          # 첫 프레임 기준 상대 시각
    return df


if __name__ == "__main__":
    df = load_candump(sys.argv[1])
    print(f"프레임 {len(df)}개, 기간 {df['t_rel'].iloc[-1]:.3f} s")
    print(df.groupby("id").size().rename(lambda i: f"0x{i:03X}").to_string())
