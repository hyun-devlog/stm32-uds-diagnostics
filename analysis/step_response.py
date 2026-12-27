"""Day 9 스텝 응답 분석
보드 로그의 'stp begin … / stp i pos out / stp end' 블록을 읽어
상승 시간(10→90 %), 오버슈트, 정착 시간(±1 % = ±10‰), 정상 상태 오차를 계산하고 겹쳐 그린다.
사용: python3 analysis/step_response.py docs/logs/day9_step.txt [docs/img/day9_step.png]
"""
import re
import sys
from pathlib import Path

import pandas as pd
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

DT_MS = 5.0          # motorTask 주기
BAND_PM = 10         # 정착 판정 ±1 % (REQ-WIN-001)
TAIL_N = 40          # 정상 상태 오차: 마지막 0.2 s 평균

RE_BEGIN = re.compile(r"stp begin kp100=(\d+) ki=(\d+) tgt=(-?\d+) from=(-?\d+) dec=(\w) n=(\d+)")
RE_ROW = re.compile(r"stp (\d+) (-?\d+) (-?\d+)\s*$")


def load(path):
    runs, cur = [], None
    for line in open(path, errors="replace"):
        line = line.strip()
        m = RE_BEGIN.search(line)
        if m:
            cur = dict(kp=int(m[1]) / 100, ki=int(m[2]), tgt=int(m[3]), frm=int(m[4]),
                       dec=m[5], rows=[])
            continue
        if cur is None:
            continue
        m = RE_ROW.search(line)
        if m:
            cur["rows"].append((int(m[1]), int(m[2]), int(m[3])))
        elif "stp end" in line:
            df = pd.DataFrame(cur.pop("rows"), columns=["i", "pos", "out"])
            df["t_ms"] = df["i"] * DT_MS
            cur["df"] = df
            runs.append(cur)
            cur = None
    return runs


def metrics(r):
    df, y0, yt = r["df"], r["frm"], r["tgt"]
    step = yt - y0
    if step == 0:
        return {}
    y = (df["pos"] - y0) / step               # 0 → 1 로 정규화
    t = df["t_ms"]

    def first(cond):
        hit = t[cond]
        return float(hit.iloc[0]) if len(hit) else float("nan")

    rise = first(y >= 0.9) - first(y >= 0.1)
    over = max(0.0, (y.max() - 1.0) * 100.0)  # 스텝 크기 대비 %
    outside = t[(df["pos"] - yt).abs() > BAND_PM]
    if len(outside) == 0:
        settle = 0.0
    elif outside.iloc[-1] >= t.iloc[-1]:
        settle = float("nan")                 # 기록 끝까지 밴드 밖 = 미정착
    else:
        settle = float(outside.iloc[-1] + DT_MS)
    ss = float((df["pos"].tail(TAIL_N) - yt).mean())
    return dict(rise_ms=rise, overshoot_pct=over, settle_ms=settle, ss_err_pm=ss,
                out_max=int(df["out"].abs().max()))


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        sys.exit(1)
    runs = load(sys.argv[1])
    if not runs:
        print("stp 블록 없음")
        sys.exit(1)
    out_png = Path(sys.argv[2] if len(sys.argv) > 2 else "docs/img/day9_step.png")

    table = []
    for n, r in enumerate(runs, 1):
        r["label"] = f"#{n} Kp={r['kp']:.2f} Ki={r['ki']} {r['frm']}→{r['tgt']}‰ {r['dec']}"
        table.append(dict(run=n, kp=r["kp"], ki=r["ki"], frm=r["frm"], tgt=r["tgt"],
                          dec=r["dec"], **metrics(r)))
    res = pd.DataFrame(table)
    pd.set_option("display.width", 160)
    print(res.to_string(index=False, float_format=lambda v: f"{v:.1f}"))

    fig, (ax1, ax2) = plt.subplots(2, 1, figsize=(9, 7), sharex=True)
    for r in runs:
        ax1.plot(r["df"]["t_ms"], r["df"]["pos"], label=r["label"], linewidth=1.5)
        ax2.plot(r["df"]["t_ms"], r["df"]["out"], linewidth=1.2)
    tgts = sorted({r["tgt"] for r in runs})
    for yt in tgts:
        ax1.axhspan(yt - BAND_PM, yt + BAND_PM, color="0.85", zorder=0)
    ax1.set_ylabel("Position (‰)")
    ax1.legend(fontsize=8)
    ax1.grid(alpha=0.3)
    ax2.set_ylabel("Duty (‰)")
    ax2.set_xlabel("Time (ms)")
    ax2.grid(alpha=0.3)
    fig.suptitle("Step response (gray band: target ±1 %)")
    fig.tight_layout()
    out_png.parent.mkdir(parents=True, exist_ok=True)
    fig.savefig(out_png, dpi=120)
    res.to_csv(out_png.with_suffix(".csv"), index=False)
    print(f"그림: {out_png}\n표: {out_png.with_suffix('.csv')}")


if __name__ == "__main__":
    main()