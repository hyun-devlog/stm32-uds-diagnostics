"""Day 8 WWDG 시험 타임라인
보드 로그의 'wdg rec miss=… hang=… detect=… lastref=… ewi=…' 줄을 읽어
태스크 정지 시점을 0으로 두고 마지막 갱신, 감지, 조기 경고(EWI) 시각을 회차별로 그린다.
사용: python3 analysis/wdg_timeline.py docs/logs/day8_wdg_board.txt [docs/img/day8_wdg_timeline.png]
"""
import re
import sys
from pathlib import Path

import pandas as pd
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

RE = re.compile(r"wdg rec miss=(\w+) hang=(\d+) detect=(\d+) lastref=(\d+) ewi=(\d+)")
MISS = {"1": "diagTask only (J)", "3": "diagTask + faultTask (H)"}


def load(path):
    rows = []
    for line in open(path, errors="replace"):
        m = RE.search(line)
        if m:
            miss, hang, det, ref, ewi = m[1], *map(int, m.groups()[1:])
            rows.append(dict(miss=miss, lastref=ref - hang, detect=det - hang, ewi=ewi - hang))
    return pd.DataFrame(rows)


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        sys.exit(1)
    df = load(sys.argv[1])
    if df.empty:
        print("wdg rec 줄 없음")
        sys.exit(1)
    out = Path(sys.argv[2] if len(sys.argv) > 2 else "docs/img/day8_wdg_timeline.png")
    df.index = range(1, len(df) + 1)
    print(df.to_string())
    print(df[["lastref", "detect", "ewi"]].agg(["min", "max"]).to_string())

    fig, ax = plt.subplots(figsize=(10, 0.45 * len(df) + 1.8))
    for i, r in df.iterrows():
        y = len(df) - i
        ax.plot([0, r.ewi], [y, y], color="0.75", linewidth=6, solid_capstyle="butt", zorder=1)
        ax.scatter(0, y, marker="x", color="black", zorder=3)
        ax.scatter(r.lastref, y, marker="|", s=200, color="tab:green", zorder=3)
        ax.scatter(r.detect, y, marker="o", color="tab:orange", zorder=3)
        ax.scatter(r.ewi, y, marker="s", color="tab:red", zorder=3)
    ax.set_yticks([len(df) - i for i in df.index])
    ax.set_yticklabels([f"#{i} {MISS.get(m, 'miss=' + m)}" for i, m in zip(df.index, df.miss)], fontsize=8)
    ax.set_xlabel("Time from task stop (ms)")
    ax.scatter([], [], marker="x", color="black", label="task stop (0)")
    ax.scatter([], [], marker="|", s=200, color="tab:green", label="last WWDG refresh")
    ax.scatter([], [], marker="o", color="tab:orange", label="supervisor detects miss")
    ax.scatter([], [], marker="s", color="tab:red", label="early wakeup (reset ~0.8 ms later)")
    ax.legend(fontsize=8, loc="upper left", bbox_to_anchor=(1.01, 1.0))
    ax.grid(axis="x", alpha=0.3)
    ax.set_title("WWDG: task stop to reset (Day 8)")
    fig.tight_layout()
    out.parent.mkdir(parents=True, exist_ok=True)
    fig.savefig(out, dpi=120)
    print(f"그림: {out}")


if __name__ == "__main__":
    main()