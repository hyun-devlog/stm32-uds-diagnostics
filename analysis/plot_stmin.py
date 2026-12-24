#!/usr/bin/env python3
"""ISO-TP CF 간격 분포 (Day 6 실험 6)

candump -ta 로그에서 응답(0x7E8)의 CF와 CF 사이 간격만 모아
STmin 설정별 분포를 작은 그래프 3개로 그리고, 요약 표를 출력한다.

실행: python3 analysis/plot_stmin.py
출력: docs/img/day6_stmin_cf_gap.png, 표준 출력에 Markdown 표
"""
import math
from pathlib import Path

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import pandas as pd

ROOT = Path(__file__).resolve().parent.parent
LOGS = ROOT / "docs" / "logs"
OUT = ROOT / "docs" / "img" / "day6_stmin_cf_gap.png"

RX_ID = "7E8"
# (로그 파일, 그래프 제목, STmin ms) - TXFP=1 결과를 STmin 0의 대표로 쓴다
RUNS = [
    ("day6_stmin_00_txfp.txt", "STmin 0x00 (0 ms)", 0.0),
    ("day6_stmin_F5.txt",      "STmin 0xF5 (0.5 ms)", 0.5),
    ("day6_stmin_05.txt",      "STmin 0x05 (5 ms)", 5.0),
]

# 색: 계열 하나뿐이라 기본 팔레트 1번(파랑)만 쓰고, 글자와 기준선은 회색 계열
BAR = "#257de0"
TEXT = "#191919"
TEXT2 = "#666666"
GRID = "#e5e5e5"
BAND = "#eef4fc"   # 보드 대기 구간 (파랑의 아주 옅은 단계)

from matplotlib import font_manager
_have = {f.name for f in font_manager.fontManager.ttflist}
# 한글 글꼴: 설치된 것 중 첫 번째 (Mac은 AppleGothic)
plt.rcParams["font.family"] = next(
    (f for f in ("AppleGothic", "Apple SD Gothic Neo", "Noto Sans CJK KR", "NanumGothic") if f in _have),
    "DejaVu Sans")
plt.rcParams["axes.unicode_minus"] = False


def read_candump(path):
    """candump -ta 한 줄: (시각) can0 ID [DLC] 바이트... → DataFrame"""
    rows = []
    for line in path.read_text().splitlines():
        p = line.split()
        if len(p) < 5 or not p[0].startswith("("):
            continue
        rows.append({"t": float(p[0].strip("()")), "id": p[2], "pci": p[4]})
    return pd.DataFrame(rows)


def cf_gaps_ms(df):
    """한 응답 안의 CF와 CF 사이 간격(ms). FF가 나오면 끊는다. FC→첫 CF 간격은 제외."""
    gaps, prev = [], None
    for _, r in df[df["id"] == RX_ID].iterrows():
        kind = r["pci"][0]
        if kind == "1":            # FF: 새 응답 시작
            prev = None
        elif kind == "2":          # CF
            if prev is not None:
                gaps.append((r["t"] - prev) * 1000.0)
            prev = r["t"]
    return pd.Series(gaps, dtype=float)


def main():
    results = []
    for fname, title, stmin in RUNS:
        g = cf_gaps_ms(read_candump(LOGS / fname))
        results.append((title, stmin, g))

    # 요약 표
    print("| STmin | n | 최소 (ms) | 평균 (ms) | 최대 (ms) | STmin 미만 |")
    print("|---|---|---|---|---|---|")
    for title, stmin, g in results:
        print(f"| {title} | {len(g)} | {g.min():.3f} | {g.mean():.3f} | {g.max():.3f} | {(g < stmin).sum()} |")

    # 그래프: 설정마다 축 범위가 달라 한 축에 겹치지 않고 작은 그래프 3개로
    fig, axes = plt.subplots(1, 3, figsize=(11, 4.3))
    for ax, (title, stmin, g) in zip(axes, results):
        eff = math.ceil(stmin)                 # 보드: ms로 올림 (0xF1~0xF9 → 1 ms)
        hi = g.max() * 1.5 if stmin == 0 else eff + 2.0
        ax.hist(g, bins=30, range=(0, hi), color=BAR, edgecolor="white", linewidth=1, zorder=3)
        if stmin > 0:
            # 보드가 기다리는 구간: 올린 STmin ~ +1틱 (Day 2 보정)
            ax.axvspan(eff, eff + 1.0, color=BAND, zorder=1)
            ax.axvline(stmin, color=TEXT2, linestyle="--", linewidth=1.2, zorder=2)
            ymax = ax.get_ylim()[1]
            ax.text(stmin, ymax * 0.55, "요청 STmin ", color=TEXT2, fontsize=9, va="center", ha="right")
        ax.set_title(f"{title}\nn={len(g)}, 평균 {g.mean():.2f} ms, STmin 미만 {(g < stmin).sum()}",
                     fontsize=10, color=TEXT, loc="left")
        ax.set_xlim(0, hi)
        ax.set_xlabel("CF 간격 (ms)", fontsize=9, color=TEXT2)
        ax.grid(axis="y", color=GRID, linewidth=0.8, zorder=0)
        for sp in ("top", "right"):
            ax.spines[sp].set_visible(False)
        for sp in ("left", "bottom"):
            ax.spines[sp].set_color(GRID)
        ax.tick_params(colors=TEXT2, labelsize=8)
    axes[0].set_ylabel("개수", fontsize=9, color=TEXT2)
    fig.suptitle("CF 간격은 한 번도 STmin보다 짧지 않았고, 0이 아닌 STmin에서는 올린 STmin + 1 ms 쪽에 몰렸다\n"
                 "음영: 보드가 기다리는 구간 (STmin을 ms로 올린 값 ~ +1 ms), 점선: Tester가 FC로 요청한 STmin",
                 fontsize=11, color=TEXT, x=0.01, ha="left")
    fig.tight_layout()
    OUT.parent.mkdir(parents=True, exist_ok=True)
    fig.savefig(OUT, dpi=150)
    print(f"\n저장: {OUT.relative_to(ROOT)}")


if __name__ == "__main__":
    main()