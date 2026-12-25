#!/usr/bin/env python3
"""하트비트 켬/끔 응답 시간 비교 그림 (Day 7)

candump 로그(버스 기준)에서 7E0 요청 → 7E8 응답 시간을 계산해 두 그림을 그린다.
  왼쪽: 빌드별 응답 시간 분포 (점 하나 = 요청 하나, 로그 축)
  오른쪽: 하트비트 켬에서 요청이 매 초 몇 ms 지점에 도착했는지와 응답 시간

    python3 analysis/plot_latency.py docs/logs/day7_latency_hb_on_pi.txt \
        docs/logs/day7_latency_hb_off_pi.txt -o docs/img/day7_latency_hb.png
"""
import argparse
import random

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib import font_manager

SLOW_MS = 1.5
C_ON, C_OFF, INK, MUTED, GRID = "#C2410C", "#2563EB", "#1F2937", "#6B7280", "#E5E7EB"


def pick_korean_font():
    names = {f.name for f in font_manager.fontManager.ttflist}
    for n in ("AppleGothic", "Apple SD Gothic Neo", "NanumGothic", "Noto Sans CJK KR", "Malgun Gothic"):
        if n in names:
            plt.rcParams["font.family"] = n
            break
    plt.rcParams["axes.unicode_minus"] = False


def latencies(path):
    """(요청 시각 s, 응답 시간 ms) 목록. 요청 바로 뒤 2프레임 안의 7E8을 응답으로 본다."""
    rows = []
    for line in open(path):
        p = line.split()
        if len(p) >= 5:
            rows.append((float(p[0].strip("()")), p[2]))
    out = []
    for i, (t, cid) in enumerate(rows):
        if cid == "7E0":
            for t2, cid2 in rows[i + 1:i + 3]:
                if cid2 == "7E8":
                    out.append((t, (t2 - t) * 1000.0))
                    break
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("on_log")
    ap.add_argument("off_log")
    ap.add_argument("-o", "--out", required=True)
    a = ap.parse_args()

    on, off = latencies(a.on_log), latencies(a.off_log)
    pick_korean_font()
    random.seed(0)
    fig, (ax1, ax2) = plt.subplots(1, 2, figsize=(11, 4.2), gridspec_kw={"width_ratios": [1.1, 1]})

    # 왼쪽: 분포
    for y, data, c, label in ((1, on, C_ON, "하트비트 켬"), (0, off, C_OFF, "하트비트 끔")):
        ms = [m for _, m in data]
        ys = [y + random.uniform(-0.18, 0.18) for _ in ms]
        ax1.scatter(ms, ys, s=10, color=c, alpha=0.5, linewidths=0)
        slow = sum(m > SLOW_MS for m in ms)
        ax1.text(18, y, f"{len(ms)}개 중 {SLOW_MS} ms 초과 {slow}개\n최대 {max(ms):.2f} ms",
                 va="center", ha="left", fontsize=9, color=INK)
    ax1.axvline(SLOW_MS, color=MUTED, ls="--", lw=1)
    ax1.set_xscale("log")
    ax1.set_xlim(0.3, 80)
    ax1.set_xticks([0.5, 1, 2, 5, 10], ["0.5", "1", "2", "5", "10"])
    ax1.minorticks_off()
    ax1.set_yticks([0, 1], ["하트비트 끔", "하트비트 켬"])
    ax1.set_ylim(-0.6, 1.6)
    ax1.set_xlabel("응답 시간 (ms, 로그 축, 버스 기준)")
    ax1.set_title("3E 00 500회, 0.05~0.3 s 무작위 간격", fontsize=10, color=INK)

    # 오른쪽: 늦은 응답의 도착 위상
    slow_pts = [((t % 1) * 1000.0, m) for t, m in on if m > SLOW_MS]
    xs = [p for p, _ in slow_pts]
    ax2.scatter(xs, [m for _, m in slow_pts], s=36, color=C_ON, zorder=3,
                edgecolors="white", linewidths=1.5)
    end = sum(p + m for p, m in slow_pts) / len(slow_pts)
    lx = [min(xs) - 3, end]
    ax2.plot(lx, [end - x for x in lx], color=MUTED, lw=1, ls="--")
    ax2.text(end - 0.3, 11.5, f"응답 = 약 {end:.1f} ms 지점\n(하트비트 출력 끝)", ha="right",
             va="top", fontsize=9, color=INK)
    ax2.set_xlabel("요청 도착 시각 (Pi 시계, 매 초의 ms)")
    ax2.set_ylabel("응답 시간 (ms)")
    ax2.set_xlim(min(xs) - 4, end + 2)
    ax2.set_ylim(0, 12.5)
    ax2.set_title(f"하트비트 켬: {SLOW_MS} ms 초과 {len(slow_pts)}개의 도착 시각", fontsize=10, color=INK)

    for ax in (ax1, ax2):
        ax.grid(True, color=GRID, lw=0.8)
        ax.set_axisbelow(True)
        for s in ("top", "right"):
            ax.spines[s].set_visible(False)
        ax.tick_params(colors=MUTED)
    fig.tight_layout()
    fig.savefig(a.out, dpi=150)
    print(f"저장: {a.out}  켬 {len(on)}개 / 끔 {len(off)}개, 출력 끝 지점 {end:.1f} ms")


if __name__ == "__main__":
    main()