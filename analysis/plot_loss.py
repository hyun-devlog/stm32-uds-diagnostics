"""Day 1 수신 손실률 비교 그래프 (링 버퍼 없음 vs 64칸 링 버퍼)."""
import matplotlib
matplotlib.use("Agg")  # 화면 없는 Pi에서 파일로만 저장
import matplotlib.pyplot as plt

# miniterm 1초 요약에서 옮긴 값 (보낸 개수, 잃은 개수)
conditions = ("1000 x 0 ms", "1000 x 1 ms", "1000 x 5 ms", "32 x 0 ms")
sent = (1000, 1000, 1000, 32)
lost = {
    "No ring (last value only)": (754, 3, 0, 23),   # lost (순번 공백)
    "Ring buffer, 64 slots": (688, 0, 0, 0),        # drop (꼬리 손실 포함)
}
rate = {k: tuple(round(100 * l / s, 1) for l, s in zip(v, sent))
        for k, v in lost.items()}

fig, ax = plt.subplots(figsize=(7, 4), layout="constrained")
res = ax.grouped_bar(rate, tick_labels=conditions, group_spacing=1,
                     colors=["#f47230", "#257de0"])
for container in res.bar_containers:
    ax.bar_label(container, fmt="%.1f%%", padding=3, fontsize=9)

ax.set_ylabel("Frames lost (%)")
ax.set_xlabel("Frames sent x gap (consumer work 1 ms/frame)")
ax.set_ylim(0, 100)
ax.spines[["top", "right"]].set_visible(False)
ax.grid(axis="y", color="#e5e5e5", linewidth=0.8)
ax.set_axisbelow(True)
ax.legend(loc="upper right", frameon=False)

fig.savefig("day1_loss.png", dpi=150)
print("saved day1_loss.png")
